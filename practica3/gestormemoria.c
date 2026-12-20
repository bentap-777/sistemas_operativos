/*
 * gestormemoria.c - Practica 3 (Gestion de memoria)
 * Simulacion de la gestion de memoria con particiones dinamicas.
 * Algoritmos de asignacion: peor hueco y mejor hueco (se eligen en un menu).
 *
 * Entrada: archivo con una linea por proceso:
 *     <Proceso> <Instante_llegada> <Memoria_requerida> <Tiempo_de_ejecucion>
 * Salida:
 *     particiones.txt  -> estado de la memoria en cada entrada o salida
 *                         de procesos (formato del enunciado)
 *     particiones.html -> el mismo resultado en forma grafica
 *     pantalla         -> eventos y mapa de memoria en color
 *
 * Compilar: gcc -Wall -Wextra gestormemoria.c -o gestormemoria
 * Ejecutar: ./gestormemoria archivo_entrada
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <unistd.h>

#define MEMORIA_TOTAL 2000          /* memoria total disponible */
#define UNIDAD        100           /* unidad minima de asignacion */
#define MAX_PROCESOS  256
#define MAX_NOMBRE    32
#define MAX_LINEA     256
#define ARCHIVO_TXT   "particiones.txt"
#define ARCHIVO_HTML  "particiones.html"

#define PEOR_HUECO  1
#define MEJOR_HUECO 2

/* Estados por los que pasa un proceso durante la simulacion */
typedef enum { PENDIENTE, EN_COLA, EN_MEMORIA, TERMINADO, DESCARTADO } Estado;

typedef struct {
    char nombre[MAX_NOMBRE];
    int llegada;        /* instante de llegada */
    int pedida;         /* memoria requerida segun el archivo */
    int tam;            /* memoria asignada (redondeada a UNIDAD) */
    int duracion;       /* tiempo de ejecucion */
    int carga;          /* instante en que entra en memoria (-1 si no) */
    int fin;            /* instante en que sale de memoria (-1 si no) */
    int direccion;      /* direccion de inicio asignada (-1 si no) */
    Estado estado;
} Proceso;

/* Lista enlazada de particiones, ordenada por direccion de inicio.
 * proceso = indice en el vector de procesos, o -1 si es un hueco. */
typedef struct Particion {
    int inicio;
    int tam;
    int proceso;
    struct Particion *sig;
} Particion;

/* Cola FIFO circular de procesos que esperan memoria */
typedef struct {
    int datos[MAX_PROCESOS];
    int frente;
    int cuenta;
} Cola;

/* Ficheros de salida y opcion de color, globales para no pasarlos a todo */
static FILE *f_txt  = NULL;
static FILE *f_html = NULL;
static int usar_color = 0;

/* ------------------------------------------------------------------ */
/* Cola FIFO                                                           */
/* ------------------------------------------------------------------ */
static void cola_iniciar(Cola *c) { c->frente = 0; c->cuenta = 0; }
static int  cola_vacia(const Cola *c) { return c->cuenta == 0; }
static int  cola_frente(const Cola *c) { return c->datos[c->frente]; }

static void cola_meter(Cola *c, int p)
{
    c->datos[(c->frente + c->cuenta) % MAX_PROCESOS] = p;
    c->cuenta++;
}

static int cola_sacar(Cola *c)
{
    int p = c->datos[c->frente];
    c->frente = (c->frente + 1) % MAX_PROCESOS;
    c->cuenta--;
    return p;
}

/* ------------------------------------------------------------------ */
/* Lectura del archivo de entrada                                      */
/* ------------------------------------------------------------------ */

/* Redondea hacia arriba al multiplo de UNIDAD: 195 -> 200, 235 -> 300 */
static int redondear(int memoria)
{
    return ((memoria + UNIDAD - 1) / UNIDAD) * UNIDAD;
}

/* Lee los procesos del archivo. Ignora lineas vacias y avisa de las
 * lineas incorrectas. Devuelve el numero de procesos o -1 si hay error. */
static int leer_procesos(const char *archivo, Proceso procesos[])
{
    FILE *f = fopen(archivo, "r");
    char linea[MAX_LINEA];
    int n = 0, num_linea = 0;

    if (f == NULL) {
        perror(archivo);
        return -1;
    }

    while (fgets(linea, sizeof(linea), f) != NULL) {
        char nombre[MAX_NOMBRE];
        int llegada, memoria, duracion;
        num_linea++;

        /* sscanf trata igual espacios, tabuladores y el \r de Windows */
        int campos = sscanf(linea, "%31s %d %d %d",
                            nombre, &llegada, &memoria, &duracion);
        if (campos <= 0)
            continue;                       /* linea vacia */
        if (campos != 4 || llegada < 0 || memoria <= 0 || duracion <= 0) {
            fprintf(stderr, "Aviso: linea %d incorrecta, se ignora\n",
                    num_linea);
            continue;
        }
        if (n == MAX_PROCESOS) {
            fprintf(stderr, "Aviso: maximo de %d procesos alcanzado\n",
                    MAX_PROCESOS);
            break;
        }

        Proceso *p = &procesos[n++];
        strcpy(p->nombre, nombre);
        p->llegada = llegada;
        p->pedida = memoria;
        p->tam = redondear(memoria);
        p->duracion = duracion;
    }

    fclose(f);
    return n;
}

/* Deja los procesos como recien leidos, para poder simular varias veces */
static void reiniciar_procesos(Proceso procesos[], int n)
{
    for (int i = 0; i < n; i++) {
        procesos[i].carga = -1;
        procesos[i].fin = -1;
        procesos[i].direccion = -1;
        procesos[i].estado = PENDIENTE;
    }
}

/* ------------------------------------------------------------------ */
/* Gestion de las particiones                                          */
/* ------------------------------------------------------------------ */

/* Crea la memoria inicial: un unico hueco con toda la memoria */
static Particion *crear_memoria(void)
{
    Particion *m = malloc(sizeof(Particion));
    if (m == NULL) {
        perror("malloc");
        exit(1);
    }
    m->inicio = 0;
    m->tam = MEMORIA_TOTAL;
    m->proceso = -1;
    m->sig = NULL;
    return m;
}

static void liberar_memoria(Particion *m)
{
    while (m != NULL) {
        Particion *sig = m->sig;
        free(m);
        m = sig;
    }
}

/* Busca un hueco donde quepa tam segun el algoritmo:
 *   peor hueco  -> el hueco MAS GRANDE de todos los que sirven
 *   mejor hueco -> el hueco MAS PEQUENO de todos los que sirven
 * Con huecos del mismo tamano se queda el de direccion mas baja, porque
 * la lista esta ordenada y solo se cambia si el nuevo es estrictamente
 * mejor. Devuelve NULL si no cabe en ningun hueco. */
static Particion *buscar_hueco(Particion *m, int tam, int algoritmo)
{
    Particion *elegido = NULL;

    for (Particion *p = m; p != NULL; p = p->sig) {
        if (p->proceso != -1 || p->tam < tam)
            continue;
        if (elegido == NULL ||
            (algoritmo == PEOR_HUECO  && p->tam > elegido->tam) ||
            (algoritmo == MEJOR_HUECO && p->tam < elegido->tam))
            elegido = p;
    }
    return elegido;
}

/* Asigna al proceso el principio del hueco. Si sobra memoria, la parte
 * sobrante se convierte en un hueco nuevo justo a continuacion. */
static void asignar(Particion *hueco, int proceso, int tam)
{
    if (hueco->tam > tam) {
        Particion *resto = malloc(sizeof(Particion));
        if (resto == NULL) {
            perror("malloc");
            exit(1);
        }
        resto->inicio = hueco->inicio + tam;
        resto->tam = hueco->tam - tam;
        resto->proceso = -1;
        resto->sig = hueco->sig;
        hueco->sig = resto;
        hueco->tam = tam;
    }
    hueco->proceso = proceso;
}

/* Une los huecos que han quedado contiguos */
static void fusionar_huecos(Particion *m)
{
    Particion *p = m;
    while (p != NULL && p->sig != NULL) {
        if (p->proceso == -1 && p->sig->proceso == -1) {
            Particion *borrar = p->sig;
            p->tam += borrar->tam;
            p->sig = borrar->sig;
            free(borrar);
        } else {
            p = p->sig;
        }
    }
}

/* Libera la particion del proceso y fusiona los huecos vecinos */
static void liberar(Particion *m, int proceso)
{
    for (Particion *p = m; p != NULL; p = p->sig) {
        if (p->proceso == proceso) {
            p->proceso = -1;
            break;
        }
    }
    fusionar_huecos(m);
}

/* ------------------------------------------------------------------ */
/* Salidas: texto, pantalla y HTML                                     */
/* ------------------------------------------------------------------ */

/* Linea con el formato del enunciado:
 * 1 [0 P1 300] [300 P2 200] [500 hueco 1500] */
static void escribir_txt(int t, const Particion *m, const Proceso pr[])
{
    fprintf(f_txt, "%d", t);
    for (const Particion *p = m; p != NULL; p = p->sig)
        fprintf(f_txt, " [%d %s %d]", p->inicio,
                p->proceso == -1 ? "hueco" : pr[p->proceso].nombre, p->tam);
    fprintf(f_txt, "\n");
}

/* Mapa de memoria en la terminal: 20 casillas de 100 (una por unidad) */
static void dibujar_terminal(int t, const Particion *m, const Proceso pr[])
{
    static const int colores[] = { 41, 42, 43, 44, 45, 46, 101, 102, 103,
                                   104, 105, 106 };
    const int ancho = 4;                    /* caracteres por casilla */

    printf("  %5d |", t);
    for (const Particion *p = m; p != NULL; p = p->sig) {
        int casillas = p->tam / UNIDAD * ancho;
        char etiqueta[MAX_NOMBRE];
        snprintf(etiqueta, sizeof(etiqueta), "%s",
                 p->proceso == -1 ? "" : pr[p->proceso].nombre);
        int largo = (int)strlen(etiqueta);
        if (largo > casillas)
            largo = casillas;
        int izq = (casillas - largo) / 2;

        if (usar_color) {
            if (p->proceso == -1)
                printf("\033[2m");
            else
                printf("\033[30;%dm", colores[p->proceso % 12]);
        }
        for (int i = 0; i < casillas; i++) {
            if (i >= izq && i < izq + largo)
                putchar(etiqueta[i - izq]);
            else
                putchar(p->proceso == -1 ? '.' : (usar_color ? ' ' : '#'));
        }
        if (usar_color)
            printf("\033[0m");
    }
    printf("|\n");
}

/* Escribe en HTML el nombre con los caracteres especiales escapados */
static void html_texto(const char *s)
{
    for (; *s; s++) {
        if (*s == '<') fputs("&lt;", f_html);
        else if (*s == '>') fputs("&gt;", f_html);
        else if (*s == '&') fputs("&amp;", f_html);
        else fputc(*s, f_html);
    }
}

static const char *color_html(int proceso)
{
    static const char *paleta[] = {
        "#4e79a7", "#f28e2b", "#59a14f", "#e15759", "#76b7b2", "#edc948",
        "#b07aa1", "#ff9da7", "#9c755f", "#86bcb6", "#d37295", "#a0cbe8",
        "#8cd17d", "#f1ce63", "#79706e", "#d4a6c8", "#ffbe7d", "#499894"
    };
    return paleta[proceso % 18];
}

static void html_inicio(const char *archivo, int algoritmo)
{
    fprintf(f_html,
        "<!DOCTYPE html>\n<html lang=\"es\">\n<head>\n<meta charset=\"utf-8\">\n"
        "<title>Gestor de memoria - %s</title>\n<style>\n"
        "body{font-family:Helvetica,Arial,sans-serif;margin:24px;color:#222}\n"
        "h1{color:#1f3864;font-size:22px;margin:0 0 4px}\n"
        "p.sub{color:#555;margin:0 0 18px}\n"
        "table{border-collapse:collapse;font-size:13px}\n"
        "th{background:#1f3864;color:#fff;padding:5px 9px;text-align:left}\n"
        "td{padding:3px 9px;border-bottom:1px solid #ddd;vertical-align:middle}\n"
        "td.t{font-weight:bold;text-align:right}\n"
        "td.ev{color:#444;font-size:12px;max-width:260px}\n"
        ".mapa{display:flex;width:800px;height:34px;border:1px solid #333}\n"
        ".b{box-sizing:border-box;border-right:1px solid #333;color:#fff;"
        "font-size:11px;line-height:1.15;text-align:center;overflow:hidden;"
        "padding-top:3px;text-shadow:0 0 2px rgba(0,0,0,.75)}\n"
        ".b:last-child{border-right:none}\n"
        ".h{background:repeating-linear-gradient(45deg,#eee,#eee 4px,#ddd 4px,#ddd 8px);"
        "color:#555;text-shadow:none}\n"
        ".eje{display:flex;width:800px;font-size:10px;color:#666}\n"
        ".eje span{flex:1}\n"
        "h2{color:#1f3864;font-size:17px;margin:28px 0 8px}\n"
        ".sw{display:inline-block;width:12px;height:12px;vertical-align:middle;"
        "margin-right:5px;border:1px solid #333}\n"
        "</style>\n</head>\n<body>\n"
        "<h1>Gestor de memoria con particiones din&aacute;micas</h1>\n"
        "<p class=\"sub\">Algoritmo: <b>%s</b> &middot; Archivo: ",
        algoritmo == PEOR_HUECO ? "peor hueco" : "mejor hueco",
        algoritmo == PEOR_HUECO ? "Peor hueco" : "Mejor hueco");
    html_texto(archivo);
    fprintf(f_html,
        " &middot; Memoria total: %d &middot; Unidad de asignaci&oacute;n: %d</p>\n"
        "<table>\n<tr><th>Instante</th><th>Estado de la memoria "
        "(direcci&oacute;n de inicio, proceso y tama&ntilde;o)</th>"
        "<th>Eventos</th><th>Cola de espera</th></tr>\n"
        "<tr><td></td><td><div class=\"eje\">",
        MEMORIA_TOTAL, UNIDAD);
    for (int d = 0; d < MEMORIA_TOTAL; d += 2 * UNIDAD)
        fprintf(f_html, "<span>%d</span>", d);
    fprintf(f_html, "</div></td><td></td><td></td></tr>\n");
}

static void html_fila(int t, const Particion *m, const Proceso pr[],
                      const char *eventos, const Cola *cola)
{
    fprintf(f_html, "<tr><td class=\"t\">%d</td><td><div class=\"mapa\">", t);
    for (const Particion *p = m; p != NULL; p = p->sig) {
        double ancho = 100.0 * p->tam / MEMORIA_TOTAL;
        if (p->proceso == -1) {
            fprintf(f_html, "<div class=\"b h\" style=\"width:%.2f%%\" "
                    "title=\"hueco: %d - %d\">%d<br>hueco %d</div>",
                    ancho, p->inicio, p->inicio + p->tam - 1,
                    p->inicio, p->tam);
        } else {
            fprintf(f_html, "<div class=\"b\" style=\"width:%.2f%%;"
                    "background:%s\" title=\"", ancho, color_html(p->proceso));
            html_texto(pr[p->proceso].nombre);
            fprintf(f_html, ": %d - %d\">%d<br><b>", p->inicio,
                    p->inicio + p->tam - 1, p->inicio);
            html_texto(pr[p->proceso].nombre);
            fprintf(f_html, "</b> %d</div>", p->tam);
        }
    }
    fprintf(f_html, "</div></td><td class=\"ev\">");
    html_texto(eventos);
    fprintf(f_html, "</td><td class=\"ev\">");
    if (cola_vacia(cola))
        fprintf(f_html, "&mdash;");
    for (int i = 0; i < cola->cuenta; i++) {
        int p = cola->datos[(cola->frente + i) % MAX_PROCESOS];
        html_texto(pr[p].nombre);
        fprintf(f_html, " (%d) ", pr[p].tam);
    }
    fprintf(f_html, "</td></tr>\n");
}

static void html_fin(const Proceso pr[], int n)
{
    fprintf(f_html, "</table>\n<h2>Resumen de los procesos</h2>\n<table>\n"
        "<tr><th>Proceso</th><th>Llegada</th><th>Memoria pedida</th>"
        "<th>Memoria asignada</th><th>Direcci&oacute;n</th><th>Entra</th>"
        "<th>Sale</th><th>Espera</th></tr>\n");
    for (int i = 0; i < n; i++) {
        fprintf(f_html, "<tr><td><span class=\"sw\" style=\"background:%s\">"
                "</span>", color_html(i));
        html_texto(pr[i].nombre);
        if (pr[i].estado == DESCARTADO)
            fprintf(f_html, "</td><td>%d</td><td>%d</td><td>%d</td>"
                    "<td colspan=\"4\">descartado: no cabe en memoria</td></tr>\n",
                    pr[i].llegada, pr[i].pedida, pr[i].tam);
        else
            fprintf(f_html, "</td><td>%d</td><td>%d</td><td>%d</td><td>%d</td>"
                    "<td>%d</td><td>%d</td><td>%d</td></tr>\n",
                    pr[i].llegada, pr[i].pedida, pr[i].tam, pr[i].direccion,
                    pr[i].carga, pr[i].fin, pr[i].carga - pr[i].llegada);
    }
    fprintf(f_html, "</table>\n</body>\n</html>\n");
}

/* Anade un texto a la lista de eventos del instante actual */
static void anotar(char *eventos, size_t max, const char *texto)
{
    if (eventos[0] != '\0')
        strncat(eventos, " | ", max - strlen(eventos) - 1);
    strncat(eventos, texto, max - strlen(eventos) - 1);
}

/* ------------------------------------------------------------------ */
/* Simulacion                                                          */
/* ------------------------------------------------------------------ */

/* Siguiente instante en el que ocurre algo: una llegada o una salida */
static int siguiente_instante(const Proceso pr[], int n, int t)
{
    int sig = INT_MAX;
    for (int i = 0; i < n; i++) {
        if (pr[i].estado == PENDIENTE && pr[i].llegada > t &&
            pr[i].llegada < sig)
            sig = pr[i].llegada;
        if (pr[i].estado == EN_MEMORIA && pr[i].fin < sig)
            sig = pr[i].fin;
    }
    return sig;
}

static void simular(Proceso pr[], int n, int algoritmo, const char *archivo)
{
    Particion *memoria = crear_memoria();
    Cola cola;
    int acabados = 0;
    int t = INT_MAX;
    char eventos[4096], texto[128];

    cola_iniciar(&cola);
    reiniciar_procesos(pr, n);

    f_txt = fopen(ARCHIVO_TXT, "w");
    f_html = fopen(ARCHIVO_HTML, "w");
    if (f_txt == NULL || f_html == NULL) {
        perror("No se pueden crear los archivos de salida");
        exit(1);
    }
    html_inicio(archivo, algoritmo);

    printf("\nSimulacion con %s\n",
           algoritmo == PEOR_HUECO ? "PEOR HUECO" : "MEJOR HUECO");
    printf("  Cada casilla del mapa son %d unidades de memoria (0 - %d)\n\n",
           UNIDAD, MEMORIA_TOTAL);

    for (int i = 0; i < n; i++)             /* primer instante */
        if (pr[i].llegada < t)
            t = pr[i].llegada;

    while (acabados < n && t != INT_MAX) {
        int cambio = 0;
        eventos[0] = '\0';

        /* 1. Salidas: primero se libera la memoria de los que terminan */
        for (int i = 0; i < n; i++) {
            if (pr[i].estado == EN_MEMORIA && pr[i].fin == t) {
                liberar(memoria, i);
                pr[i].estado = TERMINADO;
                acabados++;
                cambio = 1;
                snprintf(texto, sizeof(texto), "sale %s", pr[i].nombre);
                anotar(eventos, sizeof(eventos), texto);
            }
        }

        /* 2. Llegadas: entran en la cola en el orden del archivo */
        for (int i = 0; i < n; i++) {
            if (pr[i].estado == PENDIENTE && pr[i].llegada == t) {
                if (pr[i].tam > MEMORIA_TOTAL) {
                    pr[i].estado = DESCARTADO;
                    acabados++;
                    snprintf(texto, sizeof(texto),
                             "%s descartado (pide %d)", pr[i].nombre, pr[i].tam);
                    anotar(eventos, sizeof(eventos), texto);
                } else {
                    pr[i].estado = EN_COLA;
                    cola_meter(&cola, i);
                }
            }
        }

        /* 3. Carga: se atiende la cola por orden mientras haya hueco */
        while (!cola_vacia(&cola)) {
            int p = cola_frente(&cola);
            Particion *hueco = buscar_hueco(memoria, pr[p].tam, algoritmo);
            if (hueco == NULL)
                break;                      /* el primero espera: FIFO */
            cola_sacar(&cola);
            pr[p].direccion = hueco->inicio;
            asignar(hueco, p, pr[p].tam);
            pr[p].estado = EN_MEMORIA;
            pr[p].carga = t;
            pr[p].fin = t + pr[p].duracion;
            cambio = 1;
            snprintf(texto, sizeof(texto), "entra %s en %d (%d)",
                     pr[p].nombre, pr[p].direccion, pr[p].tam);
            anotar(eventos, sizeof(eventos), texto);
        }
        if (!cola_vacia(&cola)) {
            snprintf(texto, sizeof(texto), "espera %s",
                     pr[cola_frente(&cola)].nombre);
            anotar(eventos, sizeof(eventos), texto);
        }

        /* 4. Si ha entrado o salido algun proceso, se guarda el estado */
        if (cambio) {
            escribir_txt(t, memoria, pr);
            html_fila(t, memoria, pr, eventos, &cola);
            dibujar_terminal(t, memoria, pr);
            printf("          %s\n", eventos);
        } else if (eventos[0] != '\0') {
            printf("  %5d   %s\n", t, eventos);
        }

        t = siguiente_instante(pr, n, t);
    }

    html_fin(pr, n);
    fclose(f_txt);
    fclose(f_html);
    liberar_memoria(memoria);

    printf("\nResultado guardado en %s y %s\n", ARCHIVO_TXT, ARCHIVO_HTML);
}

/* ------------------------------------------------------------------ */
/* Programa principal: menu                                            */
/* ------------------------------------------------------------------ */
int main(int argc, char *argv[])
{
    static Proceso procesos[MAX_PROCESOS];
    char archivo[MAX_LINEA];
    int n, opcion;

    if (argc == 2) {
        snprintf(archivo, sizeof(archivo), "%s", argv[1]);
    } else {
        printf("Archivo de entrada: ");
        if (scanf("%255s", archivo) != 1)
            return 1;
    }

    n = leer_procesos(archivo, procesos);
    if (n <= 0) {
        fprintf(stderr, "No hay procesos que simular en %s\n", archivo);
        return 1;
    }
    usar_color = isatty(STDOUT_FILENO);

    do {
        printf("\n===== GESTOR DE MEMORIA (particiones dinamicas) =====\n");
        printf("Archivo: %s (%d procesos)  Memoria: %d  Unidad: %d\n",
               archivo, n, MEMORIA_TOTAL, UNIDAD);
        printf("  1. Peor hueco\n");
        printf("  2. Mejor hueco\n");
        printf("  3. Salir\n");
        printf("Opcion: ");
        fflush(stdout);

        if (scanf("%d", &opcion) != 1) {
            int c;
            while ((c = getchar()) != '\n' && c != EOF)
                ;                           /* descarta lo que no es numero */
            if (c == EOF)
                break;
            opcion = 0;
        }

        if (opcion == PEOR_HUECO || opcion == MEJOR_HUECO)
            simular(procesos, n, opcion, archivo);
        else if (opcion != 3)
            printf("Opcion no valida\n");
    } while (opcion != 3);

    return 0;
}
