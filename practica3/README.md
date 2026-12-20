# Práctica 3: Gestión de memoria

Esta práctica simula la gestión de la memoria física con **particiones
dinámicas**. El programa `gestormemoria` lee una lista de procesos, los va
cargando en memoria según llegan y los saca cuando terminan, usando uno de los
dos algoritmos de asignación que se eligen en un menú: **peor hueco** o
**mejor hueco**. El contexto y el enunciado completos están en
`SO-2026-2027-Práctica3.pdf`.

## Estructura

| Archivo | Contenido | Explicación |
|---|---|---|
| `gestormemoria.c` | Código fuente | Contiene los dos algoritmos, el menú y la generación de los resultados. |
| `SO.txt` | Archivo de entrada | Archivo de prueba del profesor: 18 procesos en dos tandas. |
| `particiones.txt` | Resultado en texto | Estado de la memoria en cada entrada o salida de procesos, con el formato del enunciado. |
| `particiones.html` | Resultado gráfico | El mismo resultado dibujado: una barra de memoria por instante. Se abre en el navegador. |
| `esperado_peor.txt`, `esperado_mejor.txt` | Solución esperada | Lo que tiene que dar el programa con cada algoritmo, calculado a mano. |
| `Solucion_a_mano_Practica3.xlsx` | Solución a mano | Mapa de la memoria en cada instante para los dos algoritmos y comparación del instante 170. |

`particiones.txt` y `particiones.html` se sobrescriben en cada ejecución. Los
que hay en el repositorio son los de peor hueco.

## Formato de entrada y salida

Cada línea del archivo de entrada describe un proceso:

```
<Proceso> <Instante_llegada> <Memoria_requerida> <Tiempo_de_ejecución>
```

Cada línea de `particiones.txt` es un instante y, entre corchetes, cada
partición con su dirección de inicio, el proceso que la ocupa (o `hueco`) y su
tamaño:

```
20 [0 OS 200] [200 P1 300] [500 hueco 1500]
```

## Funcionamiento

- La memoria total es de 2000 y la unidad mínima de asignación es 100, así que
  la memoria pedida se redondea hacia arriba (195 pasa a 200).
- La memoria es una lista enlazada de particiones ordenada por dirección. Al
  principio hay un único hueco de 2000.
- **Peor hueco** coloca el proceso en el hueco más grande donde quepa;
  **mejor hueco**, en el más pequeño. Con huecos iguales se elige el de
  dirección más baja.
- El proceso ocupa el principio del hueco y lo que sobra queda como un hueco
  nuevo. Al salir un proceso, su partición se une con los huecos vecinos.
- En cada instante primero salen los procesos que terminan y después entran
  los que llegan.
- Si un proceso no cabe, espera en una cola FIFO hasta que se libere memoria.
  Si pide más de 2000, se descarta.
- Además de los archivos, el programa dibuja en la terminal, con colores, el
  mapa de la memoria en cada instante.

Con `SO.txt` los dos algoritmos coinciden hasta el instante 160. En el 170
salen PE1 y PE2 a la vez y quedan dos huecos, de 800 y de 300: P4 (300) va al
de 800 con peor hueco y al de 300 con mejor hueco.

## Compilar y ejecutar

Desde esta carpeta:

```sh
gcc -Wall -Wextra gestormemoria.c -o gestormemoria
./gestormemoria SO.txt
```

El menú ofrece `1` peor hueco, `2` mejor hueco y `3` salir. Si no se indica el
archivo, el programa lo pide por teclado.

## Comprobación

La salida del programa se compara con la solución calculada a mano:

```sh
printf '1\n3\n' | ./gestormemoria SO.txt > /dev/null
diff particiones.txt esperado_peor.txt && echo "PEOR HUECO: IDENTICO"
printf '2\n3\n' | ./gestormemoria SO.txt > /dev/null
diff particiones.txt esperado_mejor.txt && echo "MEJOR HUECO: IDENTICO"
```

## Requisitos

- Linux o Unix y un compilador C como `gcc`.
- Un navegador para abrir `particiones.html`, y Excel o LibreOffice para la
  solución a mano.

## Entrega y evaluación

El enunciado pide demostrar la ejecución, responder a las preguntas del
profesor sobre el código y entregar una memoria que explique cómo se ha
resuelto, junto con los códigos fuente de los dos algoritmos. La
representación gráfica del resultado se valora especialmente (2 puntos).

## Aclaraciones
- He usado Claude para redactar los README de esta práctica.
