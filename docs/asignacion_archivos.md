# M4 · Asignación contigua, enlazada e indexada (validación S3.5)

**Tarea:** S3.5 (implementación C: Integrante 2; validación: Integrante 4)
**Oráculo:** [`tests_python/file_allocation.py`](../tests_python/file_allocation.py) · **Pruebas:** [`tests_python/test_file_allocation.py`](../tests_python/test_file_allocation.py)

## 1. Estado

El VFS C de S3.2 (`src/core_c/vfs.c`) usa un único esquema tipo UNIX: inodo con 12 punteros directos y un bloque indirecto simple (asignación **indexada**). La política seleccionable contigua/enlazada/indexada de S3.5 **aún no existe en C**. Para no bloquear la validación, el Integrante 4 entrega un oráculo ejecutable que:

- guarda bytes reales en un disco virtual de bloques y permite crear, leer y borrar el mismo archivo con los tres métodos;
- almacena los metadatos donde los guarda cada método (entrada de directorio, puntero al final de cada bloque o bloque índice), de modo que la lectura recorre la estructura real;
- mide bloques usados, fragmentación interna y externa, bytes de metadatos y lecturas para acceso secuencial y directo.

Cuando el Integrante 2 implemente S3.5 en C, sus resultados se deben comparar con `compare()` sobre el mismo escenario (mismo número de bloques, tamaño de bloque y puntero).

Además, el VFS C actual se audita como caja negra en [`tests_python/test_vfs_cli.py`](../tests_python/test_vfs_cli.py): ida y vuelta de un archivo de 64 KB byte a byte (64 bloques de datos + 1 indirecto), liberación total de bloques tras `rm` y tras reescrituras, rechazo de archivos > 64 KB sin efectos secundarios, disco lleno recuperable y rutas inválidas.

## 2. Escenario reproducible

Disco de 16 bloques de 64 B, punteros de 2 B (`0xFFFF` = fin de cadena):

```text
crear A(120 B)  crear B(180 B)  crear C(120 B)  crear D(180 B)  crear E(60 B)
borrar B        borrar D        crear F(360 B)
```

```powershell
python tests_python/file_allocation.py --blocks 16 --block-size 64 --ptr-size 2
```

| Paso | Contigua | Enlazada | Indexada (bloque índice primero) |
|---|---|---|---|
| A | 0–1 | 0→1 | [0] 1, 2 |
| B | 2–4 | 2→3→4 | [3] 4, 5, 6 |
| C | 5–6 | 5→6 | [7] 8, 9 |
| D | 7–9 | 7→8→9 | [10] 11, 12, 13 |
| E | 10 | 10 | [14] 15 |
| borrar B, D | libera 2–4 y 7–9 | libera 2–4 y 7–9 | libera 3–6 y 10–13 |
| F (6 bloques) | **falla: `NO_CONTIGUOUS_SPACE`** | 2→3→4→7→8→9 | [3] 4, 5, 6, 10, 11, 12 |

Con la asignación contigua quedan **11 bloques libres**, pero el mayor hueco consecutivo es de 5: F necesita 6. Es fragmentación externa (1 − 5/11 = 0.545). Los otros dos métodos aprovechan los huecos dispersos.

## 3. Comparación

| Criterio | Contigua | Enlazada | Indexada |
|---|---|---|---|
| Metadatos | (inicio, longitud) en el directorio: 0 B en bloques | 2 B de puntero por bloque (F: 12 B) | 1 bloque índice por archivo (64 B, aunque el archivo ocupe 1 bloque) |
| Bloques usados al final | 5 (F no se pudo crear) | 11 | 15 |
| Fragmentación externa | Sí: 0.545 al final del escenario | No | No |
| Fragmentación interna (F) | — | 12 B (bloques útiles de 62 B) | 24 B |
| Lecturas para leer F completo | 6 (si cupiera) | 6 | 7 (índice + 6) |
| Lecturas para el último byte de F | 1 (inicio + desplazamiento) | 6 (recorre la cadena) | 2 (índice + dato) |
| Crecimiento del archivo | Difícil: puede requerir mover el archivo | Fácil: enlazar un bloque libre | Fácil hasta llenar el índice (aquí 32 punteros) |
| Robustez | Alta | Un puntero corrupto pierde el resto del archivo (el oráculo detecta ciclos: `CORRUPT`) | El índice es punto único de fallo |
| Uso real | CD-ROM/ISO, extents en ext4/NTFS | FAT (punteros en una tabla aparte) | Inodos UNIX (directos + indirectos), como el VFS de YacheOS |

**Conclusiones.** La contigua ofrece el mejor acceso directo y secuencial, pero desperdicia espacio por fragmentación externa y complica el crecimiento. La enlazada elimina la fragmentación externa a costa de un acceso directo O(n) y de bytes de puntero dentro de cada bloque. La indexada combina acceso directo en dos lecturas sin fragmentación externa, pagando un bloque de metadatos por archivo; por eso los sistemas UNIX la usan con varios niveles de indirección, que es exactamente el diseño del VFS C de S3.2.

## 4. Invariantes comprobados

- Crear → leer → borrar el mismo archivo con los tres métodos devuelve los bytes exactos y recupera todos los bloques (incluido el índice); los bloques liberados quedan en cero.
- 400 operaciones aleatorias por método sin fugas: bloques usados = Σ bloques necesarios de los archivos vivos, y todos los archivos se leen intactos tras cada operación.
- La indexada rechaza archivos que no caben en su bloque índice (`FILE_TOO_BIG`); nombres duplicados (`EXISTS`) y configuraciones inválidas se rechazan.

Referencias: Silberschatz, Galvin y Gagne, *Operating System Concepts*, 10.ª ed., cap. 14 (Implementación de sistemas de archivos, §14.4 Métodos de asignación); Tanenbaum y Bos, *Modern Operating Systems*, 4.ª ed., §4.3.2.
