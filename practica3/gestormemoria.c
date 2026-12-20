/*
 * gestormemoria.c - Practica 3: gestion de memoria
 * Simula la memoria con particiones dinamicas.
 * Algoritmos: peor hueco y mejor hueco (se eligen en el menu).
 *
 * Compilar: gcc -Wall -Wextra gestormemoria.c -o gestormemoria
 * Ejecutar: ./gestormemoria SO.txt
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MEMORIA_TOTAL 2000
#define UNIDAD        100
#define MAX_PROCESOS  100
#define MAX_NOMBRE    20
#define FIN_TIEMPO    1000000   /* "infinito": no quedan mas eventos */

#define PEOR_HUECO  1
#define MEJOR_HUECO 2

/* Estados de un proceso */
#define PENDIENTE  0   /* todavia no ha llegado */
#define EN_COLA    1   /* ha llegado y espera sitio */
#define EN_MEMORIA 2
#define TERMINADO  3

/* Datos de un proceso */
typedef struct {
    char nombre[MAX_NOMBRE];
    int llegada;    /* instante en que llega */
    int tam;        /* memoria que ocupa (ya redondeada) */
    int duracion;   /* tiempo de ejecucion */
    int fin;        /* instante en que sale de memoria */
    int estado;
} Proceso;

/* Un trozo de memoria: ocupado por un proceso o libre (hueco) */
typedef struct Particion {
    int inicio;               /* direccion donde empieza */
    int tam;                  /* tamano */
    int proceso;              /* numero del proceso, o -1 si es hueco */
    struct Particion *sig;    /* siguiente trozo */
} Particion;

/* Cola circular con los procesos que esperan sitio */
typedef struct {
    int datos[MAX_PROCESOS];
    int primero;   /* posicion del primero de la cola */
    int cuantos;   /* procesos que hay en la cola */
} Cola;

Proceso procesos[MAX_PROCESOS];
int num_procesos = 0;

/* ---------- Cola ---------- */

void meter_en_cola(Cola *c, int p)
{
    c->datos[(c->primero + c->cuantos) % MAX_PROCESOS] = p;
    c->cuantos++;
}

int sacar_de_cola(Cola *c)
{
    int p = c->datos[c->primero];
    c->primero = (c->primero + 1) % MAX_PROCESOS;
    c->cuantos--;
    return p;
}

/* ---------- Lectura del archivo ---------- */

/* Sube la memoria al multiplo de 100 siguiente: 195 -> 200 */
int redondear(int memoria)
{
    return (memoria + UNIDAD - 1) / UNIDAD * UNIDAD;
}

/* Lee los procesos del archivo. Devuelve 0 si todo va bien */
int leer_archivo(char *nombre_archivo)
{
    FILE *f = fopen(nombre_archivo, "r");
    char linea[200];

    if (f == NULL) {
        perror(nombre_archivo);
        return -1;
    }

    while (fgets(linea, sizeof(linea), f) != NULL && num_procesos < MAX_PROCESOS) {
        Proceso *p = &procesos[num_procesos];
        int memoria;

        /* Si la linea no tiene los 4 datos, se salta */
        if (sscanf(linea, "%19s %d %d %d", p->nombre, &p->llegada,
                   &memoria, &p->duracion) != 4)
            continue;

        p->tam = redondear(memoria);

        /* Si pide mas que toda la memoria, no cabra nunca */
        if (p->tam > MEMORIA_TOTAL) {
            printf("%s pide %d y no cabe en memoria: se ignora\n",
                   p->nombre, p->tam);
            continue;
        }
        num_procesos++;
    }

    fclose(f);
    return 0;
}

/* ---------- Memoria ---------- */

/* Al principio toda la memoria es un unico hueco */
Particion *crear_memoria(void)
{
    Particion *m = malloc(sizeof(Particion));
    m->inicio = 0;
    m->tam = MEMORIA_TOTAL;
    m->proceso = -1;
    m->sig = NULL;
    return m;
}

/* Libera todos los nodos de la lista */
void borrar_memoria(Particion *m)
{
    while (m != NULL) {
        Particion *sig = m->sig;
        free(m);
        m = sig;
    }
}

/* Busca el hueco donde meter el proceso.
 * Peor hueco: el hueco mas grande donde quepa.
 * Mejor hueco: el hueco mas pequeno donde quepa.
 * Si no cabe en ninguno devuelve NULL. */
Particion *buscar_hueco(Particion *m, int tam, int algoritmo)
{
    Particion *elegido = NULL;
    Particion *p;

    for (p = m; p != NULL; p = p->sig) {
        /* Solo sirven los huecos donde cabe */
        if (p->proceso != -1 || p->tam < tam)
            continue;

        if (elegido == NULL)
            elegido = p;
        else if (algoritmo == PEOR_HUECO && p->tam > elegido->tam)
            elegido = p;
        else if (algoritmo == MEJOR_HUECO && p->tam < elegido->tam)
            elegido = p;
    }
    return elegido;
}

/* Mete el proceso al principio del hueco.
 * Lo que sobra se queda como un hueco nuevo detras. */
void asignar(Particion *hueco, int proceso, int tam)
{
    if (hueco->tam > tam) {
        Particion *resto = malloc(sizeof(Particion));
        resto->inicio = hueco->inicio + tam;
        resto->tam = hueco->tam - tam;
        resto->proceso = -1;
        resto->sig = hueco->sig;
        hueco->sig = resto;
        hueco->tam = tam;
    }
    hueco->proceso = proceso;
}

/* Junta los huecos que han quedado seguidos */
void juntar_huecos(Particion *m)
{
    Particion *p = m;

    while (p != NULL && p->sig != NULL) {
        if (p->proceso == -1 && p->sig->proceso == -1) {
            Particion *borrar = p->sig;
            p->tam = p->tam + borrar->tam;
            p->sig = borrar->sig;
            free(borrar);
        } else {
            p = p->sig;
        }
    }
}

/* Saca el proceso de memoria: su trozo pasa a ser hueco */
void liberar(Particion *m, int proceso)
{
    Particion *p;

    for (p = m; p != NULL; p = p->sig)
        if (p->proceso == proceso)
            p->proceso = -1;

    juntar_huecos(m);
}

/* ---------- Mostrar el resultado ---------- */

/* Escribe una linea en particiones.txt:
 * 1 [0 P1 300] [300 P2 200] [500 hueco 1500] */
void escribir_linea(FILE *f, int t, Particion *m)
{
    Particion *p;

    fprintf(f, "%d", t);
    for (p = m; p != NULL; p = p->sig) {
        if (p->proceso == -1)
            fprintf(f, " [%d hueco %d]", p->inicio, p->tam);
        else
            fprintf(f, " [%d %s %d]", p->inicio,
                    procesos[p->proceso].nombre, p->tam);
    }
    fprintf(f, "\n");
}

/* Dibuja la memoria en pantalla.
 * Cada casilla son 100 de memoria y mide 4 caracteres.
 * La barra | marca donde empieza cada trozo. Los huecos salen con puntos. */
void dibujar_memoria(int t, Particion *m)
{
    Particion *p;
    int i;

    printf("%5d ", t);
    for (p = m; p != NULL; p = p->sig) {
        for (i = 0; i < p->tam / UNIDAD; i++) {
            if (i == 0)
                printf("|");
            else
                printf(" ");

            if (p->proceso == -1)
                printf("...");
            else
                printf("%-3.3s", procesos[p->proceso].nombre);
        }
    }
    printf("|\n");
}

/* ---------- Simulacion ---------- */

/* Siguiente instante en el que llega o sale algun proceso */
int siguiente_instante(int t)
{
    int sig = FIN_TIEMPO;
    int i;

    for (i = 0; i < num_procesos; i++) {
        if (procesos[i].estado == PENDIENTE && procesos[i].llegada > t
            && procesos[i].llegada < sig)
            sig = procesos[i].llegada;
        if (procesos[i].estado == EN_MEMORIA && procesos[i].fin < sig)
            sig = procesos[i].fin;
    }
    return sig;
}

void simular(int algoritmo)
{
    Particion *memoria = crear_memoria();
    Cola cola;
    FILE *f;
    int t, i, cambio;

    cola.primero = 0;
    cola.cuantos = 0;
    for (i = 0; i < num_procesos; i++)
        procesos[i].estado = PENDIENTE;

    f = fopen("particiones.txt", "w");
    if (f == NULL) {
        perror("particiones.txt");
        exit(1);
    }

    if (algoritmo == PEOR_HUECO)
        printf("\nSimulacion con PEOR HUECO\n");
    else
        printf("\nSimulacion con MEJOR HUECO\n");
    printf("Cada casilla son %d de memoria. Los puntos son huecos.\n\n", UNIDAD);

    /* Se empieza en el primer instante en que pasa algo */
    t = siguiente_instante(-1);

    while (t != FIN_TIEMPO) {
        cambio = 0;

        /* 1. Salen los procesos que terminan */
        for (i = 0; i < num_procesos; i++) {
            if (procesos[i].estado == EN_MEMORIA && procesos[i].fin == t) {
                liberar(memoria, i);
                procesos[i].estado = TERMINADO;
                printf("%5d: sale %s\n", t, procesos[i].nombre);
                cambio = 1;
            }
        }

        /* 2. Los que llegan se ponen en la cola */
        for (i = 0; i < num_procesos; i++) {
            if (procesos[i].estado == PENDIENTE && procesos[i].llegada == t) {
                procesos[i].estado = EN_COLA;
                meter_en_cola(&cola, i);
            }
        }

        /* 3. Entran en memoria los de la cola, por orden, mientras quepan */
        while (cola.cuantos > 0) {
            int p = cola.datos[cola.primero];
            Particion *hueco = buscar_hueco(memoria, procesos[p].tam, algoritmo);

            if (hueco == NULL) {
                printf("%5d: %s espera, no hay hueco de %d\n",
                       t, procesos[p].nombre, procesos[p].tam);
                break;
            }
            sacar_de_cola(&cola);
            printf("%5d: entra %s en %d (%d)\n", t, procesos[p].nombre,
                   hueco->inicio, procesos[p].tam);
            asignar(hueco, p, procesos[p].tam);
            procesos[p].estado = EN_MEMORIA;
            procesos[p].fin = t + procesos[p].duracion;
            cambio = 1;
        }

        /* 4. Si algo ha cambiado, se guarda y se dibuja */
        if (cambio) {
            escribir_linea(f, t, memoria);
            dibujar_memoria(t, memoria);
        }

        t = siguiente_instante(t);
    }

    fclose(f);
    borrar_memoria(memoria);
    printf("\nResultado guardado en particiones.txt\n");
}

/* ---------- Programa principal ---------- */

int main(int argc, char *argv[])
{
    int opcion = 0;

    if (argc != 2) {
        printf("Uso: %s archivo_de_procesos\n", argv[0]);
        return 1;
    }
    if (leer_archivo(argv[1]) != 0)
        return 1;

    while (opcion != 3) {
        printf("\n===== GESTOR DE MEMORIA =====\n");
        printf("Archivo: %s (%d procesos)\n", argv[1], num_procesos);
        printf("1. Peor hueco\n");
        printf("2. Mejor hueco\n");
        printf("3. Salir\n");
        printf("Opcion: ");

        if (scanf("%d", &opcion) != 1)
            break;   /* no se ha escrito un numero */

        if (opcion == 1 || opcion == 2)
            simular(opcion);
        else if (opcion != 3)
            printf("Opcion no valida\n");
    }
    return 0;
}
