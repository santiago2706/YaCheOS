<!-- raw -->
<section class="cover">
<div class="inst">UNIVERSIDAD NACIONAL DE INGENIERÍA<br>Facultad de Ingeniería Industrial y de Sistemas<br>Escuela Profesional de Ingeniería de Software</div>
<div>
<div class="subtitle">SW407 · Sistemas Operativos</div>
<div class="title">YacheOS</div>
<div class="subtitle">Simulador web de sistema operativo<br><strong>Dossier técnico final y guía de demostración</strong></div>
</div>
<table class="team">
<tr><th>Integrantes (apellidos y nombres)</th><th class="c">Código</th></tr>
<tr><td>Puertas Flores, Daniel Efrén</td><td class="c">20254064E</td></tr>
<tr><td>Beltrán Mendoza, Jean Paul Tomas</td><td class="c">20250156B</td></tr>
<tr><td>Santiago Ayala, Luís Angel</td><td class="c">20250106E</td></tr>
<tr><td>Monje Maron, Alan Josue</td><td class="c">20252150A</td></tr>
</table>
<div class="subtitle">Docente: Mg. Ing. José Carlos, García La Riva<br>Sección: V · Ciclo: 2026-II</div>
<div class="subtitle">Lima, diciembre de 2026</div>
</section>
<div class="pagebreak"></div>
<!-- /raw -->

## Índice

<!-- toc -->

<!-- pagebreak -->

## 1. Introducción

YacheOS es un simulador educativo de sistema operativo que se usa desde el navegador. El escritorio, la terminal y las ventanas son interfaces para explorar seis módulos del curso: procesos y planificación (M1), sincronización (M2), memoria (M3), E/S y archivos (M4), seguridad (M5) y sistemas distribuidos (M6). Cada resultado que la interfaz muestra proviene de un motor ejecutable —C para CPU, memoria y VFS; Go para orquestación y concurrencia; Python para reemplazo de páginas, cifrado y auditoría— y se contrasta con un **oráculo teórico** independiente escrito en Python.

Este dossier consolida la fundamentación teórica de cada módulo, las tablas comparativas obtenidas con las entradas del curso, el estado verificable de cada tarea del plan de sprints y un guion paso a paso para la sustentación de 10 a 15 minutos.

**Objetivos.**

1. Reproducir exactamente los resultados numéricos de las prácticas del curso (espera promedio, traducción de direcciones, fallos de página).
2. Mostrar los mecanismos de SO como estados, trazas y métricas verificables, no como resultados escritos en la interfaz.
3. Comparar algoritmos sobre entradas idénticas y explicar sus diferencias con la teoría de Silberschatz y Tanenbaum.
4. Respaldar cada afirmación con pruebas automatizadas reproducibles.

**Criterio de evidencia.** En todo el documento, “verificado” significa que existe una prueba automatizada en el repositorio que compara el motor con el oráculo o con el valor teórico. Lo que aún no está integrado se declara como pendiente en la sección 10.

## 2. Arquitectura

### 2.1 Principios

- **Simulación determinista en memoria.** YacheOS no modifica el kernel, la memoria física ni los dispositivos del equipo anfitrión. Los PCB, marcos, inodos y dispositivos son estructuras de datos.
- **Contratos JSON desacoplados.** Los motores reciben parámetros por argumentos, archivos o stdin y responden JSON (`cpu_timeline.json`, mapas de memoria, trazas de reemplazo). Ningún integrante depende de la interfaz para validar su algoritmo.
- **Estado en Go.** El servidor conserva la simulación y la imagen del VFS durante la sesión; los motores C se ejecutan como subprocesos sin estado.
- **La terminal web solo interpreta comandos del simulador**; nunca ejecuta una shell del anfitrión.
- **Trazas reproducibles.** CPU y memoria usan reglas de desempate fijas (llegada y luego PID). En Go, las pruebas comprueban invariantes y usan coordinación explícita cuando necesitan reproducir un interbloqueo.

### 2.2 Componentes

```text
Navegador: escritorio, terminal, Task Manager, MMU, Reemplazo, Bloc de Notas
    |  HTTP/JSON (/api/v1/...)
Servidor Go (cmd/server): estado de simulación, VFS de sesión, mutex de acceso
    |-- src/core_c     scheduler, memory_cli, memory_translate, vfs_cli,
    |                  page_replacement (C11, subprocesos sin estado)
    |-- src/sync_go    semáforos, productor-consumidor, filósofos, RAG,
    |                  VFS concurrente (goroutines)
    '-- tests_python   page_replacement.py, crypto_demo.py (JSON por stdin)
tests_python/  oráculos y auditorías: CPU, E/S, memoria, reemplazo,
               asignación de archivos, VFS y mensajes entre nodos
```

### 2.3 Tecnologías y justificación

| Lenguaje | Uso | Justificación |
|---|---|---|
| C11 (`-Wall -Wextra -Werror`) | Planificador, memoria, VFS, reemplazo, `fork/exec` | Control explícito de estructuras (PCB, colas, mapa de bits), cercanía al material del curso |
| Go 1.2x | Servidor HTTP, orquestación, sincronización | Goroutines y canales para modelar concurrencia real; detector de carreras (`-race`) |
| Python 3 | Oráculos, QA, Gantt, benchmark, cifrado | Implementaciones independientes y legibles para auditar los motores; `cryptography` para M5 |
| HTML5/CSS/JS sin framework | Interfaz | Interfaz ligera; toda la lógica está en los motores |

## 3. M1 · Procesos, hilos y planificación de CPU

### 3.1 Fundamentación

Un proceso es un programa en ejecución representado por su **PCB** (PID, estado, contadores, prioridad, memoria). Los estados son `NEW → READY → RUNNING → (BLOCKED) → TERMINATED`. El planificador de corto plazo elige qué proceso `READY` pasa a `RUNNING`. Para un proceso con una sola ráfaga:

- **retorno** = finalización − llegada
- **espera** = retorno − ráfaga de CPU (− tiempo en E/S, si lo hay)
- **respuesta** = primer despacho − llegada

| Algoritmo | Criterio | Apropiativo | Riesgo |
|---|---|---|---|
| FCFS | Orden de llegada | No | Efecto convoy |
| SJF | Ráfaga más corta | No | Inanición de procesos largos; requiere conocer la ráfaga |
| Round Robin | Turno con quantum `q` | Sí | `q` pequeño: muchos cambios de contexto; `q` grande: degenera en FCFS |
| Prioridad | Menor número = mayor prioridad | Ambas variantes | Inanición, mitigada con envejecimiento (*aging*) |

### 3.2 Caso base (Semana 4) y resultados

Procesos: P1 (llegada 0, ráfaga 5, prioridad 3), P2 (1, 3, 4), P3 (2, 8, 1), P4 (3, 6, 2); quantum 4. Las cifras siguientes son la salida del motor C y coinciden con el oráculo `ground_truth_semana4.py` y con los valores de la práctica.

| Algoritmo | Gantt | Espera media | Retorno medio | Respuesta media |
|---|---|---:|---:|---:|
| FCFS | P1[0–5] P2[5–8] P3[8–16] P4[16–22] | **5.75** | 11.25 | 5.75 |
| SJF no apropiativo | P1[0–5] P2[5–8] P4[8–14] P3[14–22] | **5.25** | 10.75 | 5.25 |
| RR (q = 4) | P1 P2 P3 P4 P1 P3 P4 | **9.25** | 14.75 | **4.00** |
| Prioridad no apropiativa | P1[0–5] P3[5–13] P4[13–19] P2[19–22] | **7.75** | 13.25 | 7.75 |

SJF minimiza la espera promedio (es óptimo para ese criterio entre los no apropiativos); RR minimiza la respuesta a costa de la espera; la prioridad atiende primero a P3 y retrasa a P2 hasta el final.

![Gantt FCFS generado desde la traza C](gantt/gantt_fcfs.svg)

![Gantt Round Robin (q = 4) generado desde la traza C](gantt/gantt_rr.svg)

Los diagramas de SJF y prioridad están en `docs/gantt/`. Los genera `generate_gantt.py` desde las trazas C guardadas; una prueba falla si el SVG o la traza quedan desactualizados respecto del ejecutable.

### 3.3 Auditoría de caja negra

`test_scheduler.py` compila el planificador C y compara, campo por campo, trece casos con el oráculo: el caso base en seis políticas (incluida prioridad apropiativa y con envejecimiento), llegadas simultáneas, CPU ociosa inicial, llegadas en el límite del quantum, desalojo por prioridad, llegadas desordenadas en RR, reanudación tras envejecimiento y una traza RR de 600 segmentos. Además rechaza PID duplicados, cero o negativos y prioridad cero sin producir salida parcial. Un desfase de un solo tick hace fallar la prueba e indica el primer campo distinto.

### 3.4 Procesos reales e hilos

- **`fork/exec/waitpid`** (`process_demo.c`, Linux/WSL): crea un hijo real, ejecuta otro programa y lo recolecta para evitar un zombi. Reporta PID, PPID y estado de salida. Estos PIDs son del anfitrión y se distinguen de los PIDs simulados del Task Manager.
- **Hilos** (`thread_demo.py`, `GET /api/v1/thread/demo`): dos hilos comparten el espacio de direcciones del proceso y su resultado se combina tras `join`.

### 3.5 Ráfagas de E/S, interrupciones y benchmark del quantum

Con S4.1 un proceso alterna ráfagas de CPU y E/S. Al pedir E/S pasa a `BLOCKED` y cede la CPU; una interrupción de fin de E/S lo devuelve a `READY`. El planificador no deja la CPU ociosa mientras haya procesos listos.

El benchmark S4.4 ejecuta el motor C con tres cargas deterministas (10 procesos, semilla 2026) y diez quantums. Antes de usar cada corrida, la compara tick a tick con un oráculo independiente de RR con E/S (`rr_with_io`): las 30 corridas coinciden en traza, eventos `IO_BLOCK`/`IO_INTERRUPT` y métricas.

![Tiempo de respuesta promedio frente al quantum](benchmarks/respuesta_vs_quantum.svg)

![Throughput medido y estimado con costo de cambio c = 0.5 (punteado)](benchmarks/throughput_vs_quantum.svg)

| Perfil | q = 1: respuesta / despachos | q = 4: respuesta / despachos | q = 16: respuesta / despachos | CPU % |
|---|---:|---:|---:|---:|
| io_intensivo | 1.8 / 112 | 4.5 / 51 | 4.5 / 51 | 82–84 |
| mixto | 2.9 / 170 | 11.6 / 57 | 16.6 / 36 | 95–98 |
| cpu_intensivo | 3.6 / 157 | 15.8 / 45 | 42.8 / 14 | 100 |

**Conclusiones.** (1) La respuesta crece con el quantum (×12 en `cpu_intensivo`). (2) Sin costo de cambio, el throughput casi no varía (≤ 3 %): RR conserva el trabajo. (3) Con un costo de 0.5 ticks por despacho, `q = 1` pierde 16–30 % de throughput frente a `q = 16`. (4) Cuando `q` supera la ráfaga máxima de CPU (4 ticks en `io_intensivo`), RR equivale a FCFS. (5) Con E/S frecuente la CPU queda ociosa (82–84 %) y ningún quantum lo corrige. Para cargas con E/S conviene un quantum algo mayor que la ráfaga típica. Detalle en `docs/benchmark_es.md`.

## 4. M2 · Sincronización

### 4.1 Fundamentación

Una **condición de carrera** ocurre cuando el resultado depende del orden de acceso concurrente a datos compartidos. La **sección crítica** debe cumplir exclusión mutua, progreso y espera acotada. Un **semáforo** contador ofrece `P/wait` (decrementa o bloquea) y `V/signal` (incrementa y despierta); un mutex es un semáforo binario. Un **interbloqueo** requiere simultáneamente exclusión mutua, retención y espera, no apropiación y espera circular (condiciones de Coffman); basta romper una para prevenirlo.

### 4.2 Implementación y verificación

| Componente | Diseño | Verificación automatizada |
|---|---|---|
| Semáforo contador (`semaphore.go`) | Estado atómico y canal para bloquear; `WaitNotify` registra el bloqueo antes de dormir | Exclusión mutua bajo carga y detector de carreras |
| Productor-consumidor (`prod_cons.go`) | Buffer de 5; semáforos `mutex = 1`, `vacíos = 5`, `llenos = 0`; 2 productores × 10 y 2 consumidores × 10 | 20 producidos = 20 consumidos, sin pérdidas, duplicados, *overflow* ni *underflow*; cancelación libera goroutines bloqueadas |
| Filósofos (`philosophers.go`) | 5 filósofos y 5 tenedores; modo `deadlock` (todos toman el izquierdo, sincronizados con barrera) y modo `preventiva` (orden asimétrico) | El modo preventivo progresa en 10 000 ciclos; el modo deadlock se reproduce y se reinicia |
| Detector (`deadlock_detector.go`) | Grafo de asignación de recursos (RAG): proceso → recurso solicitado → proceso que lo retiene | Detecta el ciclo y reporta exactamente los PIDs involucrados |
| Análisis de concurrencia (`concurrency_analysis.go`) | Resume bloqueos, reanudaciones, cancelaciones, ocupación máxima y esperas pendientes; se publica en `/api/v1/sync/status` | Pruebas de estrés con cancelación: ninguna goroutine queda bloqueada tras reiniciar |
| VFS concurrente (`vfs_concurrency.go`) | Lectores en paralelo; escrituras excluyen lecturas; reemplazo atómico del archivo | Un lector ve el archivo completo anterior o el nuevo, nunca uno parcial |

**Prevención en filósofos.** En el modo preventivo, un filósofo toma los tenedores en orden inverso; así se rompe la espera circular. El modo de bloqueo intencional se identifica en la interfaz con la alerta RAG y puede cancelarse o reiniciarse desde la web.

## 5. M3 · Gestión de memoria

### 5.1 Asignación contigua y fragmentación

First Fit elige el primer hueco suficiente; Best Fit, el más pequeño que alcance. Ambos necesitan un hueco **contiguo**: sumar la memoria libre no basta. En el caso de prueba quedan 6 unidades libres en huecos de 2 y una solicitud de 3 se rechaza con `external_fragmentation: true`. La compactación o la paginación resuelven este problema.

### 5.2 Paginación

Con páginas de 4096 B y la tabla P0→M5, P1→M2, P2→M7, P3→M0:

```text
dirección virtual 10000 -> página = 10000 // 4096 = 2, desplazamiento = 10000 % 4096 = 1808
página 2 -> marco 7     -> dirección física = 7 × 4096 + 1808 = 30480
```

Los dos ejecutables C (`memory_cli`, `memory_translate`) y el oráculo producen 30480. La paginación elimina la fragmentación externa; deja fragmentación interna en la última página.

### 5.3 Segmentación

| Segmento | Base | Límite | Rango válido |
|---|---:|---:|---|
| 0 · Código | 1000 | 400 | 1000–1399 |
| 1 · Datos | 5200 | 800 | 5200–5999 |
| 2 · Pila | 9000 | 300 | 9000–9299 |

`(1, 300) → 5500`; `(1, 900)` y `(1, 800)` producen *trap* de violación de segmento porque el desplazamiento debe ser menor que el límite.

### 5.4 Reemplazo de páginas: FIFO, LRU y Óptimo

FIFO expulsa la página más antigua; LRU, la usada hace más tiempo; Óptimo, la que se usará más tarde (requiere conocer el futuro, por eso es solo referencia teórica). Patrón `1,2,3,4,1,2,5,1,2,3,4,5`:

| Marcos | FIFO fallos | LRU fallos | Óptimo fallos |
|---:|---:|---:|---:|
| 3 | 9 | 10 | 7 |
| 4 | **10** | 8 | 6 |

FIFO pasa de 9 a 10 fallos al **aumentar** los marcos: **anomalía de Belady**. LRU y Óptimo son algoritmos de pila y no la presentan. Óptimo nunca supera a los otros dos sobre la misma entrada.

El reemplazo existe en Python (usado por el endpoint `/api/v1/memory/replace`) y en C (S3.1). La auditoría `test_page_replacement_c.py` compara ambos en 150 patrones aleatorios más el caso de Belady: las trazas (marcos, aciertos, víctima por referencia) son idénticas.

## 6. M4 · E/S y sistemas de archivos

### 6.1 VFS con inodos y mapa de bits

El VFS C (S3.2) usa un disco virtual de 256 bloques de 1 KB, 64 inodos y un mapa de bits explícito. Cada inodo tiene 12 punteros directos y un bloque indirecto simple (52 punteros útiles), de modo que un archivo de 64 KB ocupa 64 bloques de datos + 1 indirecto. La terminal web ofrece `ls -l`, `mkdir`, `cd`, `cat`, `rm` y `write`, y el Bloc de Notas guarda en la misma imagen: un archivo guardado en el editor se lee con `cat`.

La auditoría de caja negra `test_vfs_cli.py` comprueba: ida y vuelta byte a byte de 64 KB; que `rm` y las reescrituras devuelven todos los bloques (contador y mapa de bits coinciden); que un archivo de 64 KB + 1 B se rechaza sin efectos secundarios; que el disco lleno se informa con `NO_SPACE` y se recupera; y que rutas inválidas no alteran el disco.

### 6.2 Métodos de asignación (S3.5)

El oráculo `file_allocation.py` escribe bytes reales en un disco de bloques con los tres métodos. Escenario: 16 bloques de 64 B; crear A(120 B), B(180), C(120), D(180), E(60); borrar B y D; crear F(360 B).

| Criterio | Contigua | Enlazada | Indexada |
|---|---|---|---|
| Crear F (6 bloques) | **Falla**: 11 libres, hueco máximo 5 | 2→3→4→7→8→9 | índice 3; datos 4, 5, 6, 10, 11, 12 |
| Fragmentación externa | 0.545 | 0 | 0 |
| Metadatos | (inicio, longitud) | 2 B por bloque | 1 bloque índice por archivo |
| Lecturas: archivo completo / último byte | 6 / 1 | 6 / 6 | 7 / 2 |

La contigua da el mejor acceso pero sufre fragmentación externa; la enlazada la elimina pero el acceso directo es O(n); la indexada ofrece acceso directo en dos lecturas a costa de un bloque de metadatos, que es el diseño del VFS de YacheOS.

### 6.3 Modalidades de E/S

| Modalidad | Intervención de CPU | Ventaja | Costo |
|---|---|---|---|
| Sondeo (*polling*) | La CPU consulta el estado del dispositivo en un bucle | Simple, baja latencia si el dispositivo es rápido | Desperdicia ciclos en espera activa |
| Interrupciones | El dispositivo avisa al terminar; la CPU ejecuta otro proceso mientras tanto | Libera la CPU (modelado en S4.1: `BLOCKED` → interrupción → `READY`) | Costo por interrupción y cambio de contexto |
| DMA | El controlador copia el bloque completo a memoria; la CPU interviene al inicio y al final | Ideal para transferencias grandes | Requiere controlador; compite por el bus |

El **buffering** desacopla las velocidades de productor y consumidor; el **spooling** serializa trabajos completos hacia un dispositivo no compartible, como una impresora, para que sus líneas no se mezclen. La simulación comparativa de sondeo/interrupciones/DMA (S4.5) y el spooler (S4.2) están pendientes de integración (sección 10).

## 7. M5 · Seguridad y virtualización

### 7.1 Protección y control de acceso

Los inodos del VFS ya almacenan propietario (`root` por defecto) y permisos octales (`0755` en directorios, `0644` en archivos). El modelo UNIX `rwx` se evalúa en tres clases (propietario, grupo, otros): `644` permite leer a todos y escribir solo al propietario. La autenticación debe verificar contraseñas con un **hash lento y salado** (bcrypt, scrypt o Argon2), nunca en texto plano, y comprobar la identidad en cada operación. Los comandos `su`/`chmod`, la sesión de usuarios y la verificación de permisos en terminal y editor (S4.3 y S4.6) están pendientes de integración.

### 7.2 Cifrado simétrico y asimétrico (S4.7)

| Aspecto | AES-256-GCM (simétrico) | RSA-2048 OAEP-SHA256 (asimétrico) |
|---|---|---|
| Clave | Una clave compartida de 256 bits (aleatoria o derivada con Scrypt) | Pública cifra, privada descifra |
| Límite | 64 KB (archivo del VFS) | 190 bytes = 256 − 2·32 − 2 |
| Integridad | La etiqueta GCM detecta clave incorrecta, un bit alterado o cambio de ruta (AAD) | Clave privada ajena produce error |
| Resultado con el archivo de prueba (60 B) | 76 B + nonce de 12 B; descifrado exacto | 256 B; descifrado exacto |

La demostración (`crypto_demo.py demo`) comprueba que el cifrado difiere del original, que se recuperan exactamente los bytes, que una clave incorrecta y un bit alterado fallan, que dos cifrados del mismo archivo difieren (nonce y OAEP aleatorios) y que RSA rechaza un archivo de 191 B. Los archivos grandes se cifran en la práctica con un esquema **híbrido** (RSA protege una clave AES). El contrato JSON por stdin está listo para que el servidor Go cifre archivos del VFS. Detalle en `docs/seguridad_cifrado.md`.

### 7.3 Virtualización (S4.8)

| Criterio | Máquina virtual | Contenedor |
|---|---|---|
| Virtualiza | Hardware: cada VM tiene su propio kernel | Vista del SO: comparte el kernel del anfitrión |
| Aislamiento | Fuerte (frontera: hipervisor) | Menor (namespaces, cgroups, seccomp) |
| Recursos y arranque | GB y segundos/minutos | MB y milisegundos/segundos |
| Ejemplos | KVM, Hyper-V, VirtualBox | Docker, Podman, LXC |

YacheOS no es una VM ni un contenedor: es un conjunto de procesos de usuario del anfitrión que simulan mecanismos de SO. En WSL2 el servidor corre dentro de una VM ligera de Hyper-V, un ejemplo real de virtualización. Detalle y diagrama en `docs/virtualizacion.md`.

## 8. M6 · Sistemas distribuidos

Un sistema distribuido coordina procesos sin memoria compartida mediante **paso de mensajes**. Sin reloj global ni detección perfecta de fallos, un nodo no puede distinguir entre un par lento y uno caído; por eso toda espera necesita un **timeout**. El caso base (`data/distributed_case.json`) define dos nodos en localhost (A:9101, B:9102), una solicitud A→B (`m-001`), una respuesta B→A (`m-002`, `in_reply_to = m-001`) y un caso de fallo: con B detenido, A debe informar `TIMEOUT` en ≤ 2 s sin bloquear el servidor.

El validador `distributed_trace.py` (S5.0, rol de validación) verifica que cada recepción corresponda a un envío previo sin alteraciones, que los identificadores sean únicos, que la respuesta corresponda a una solicitud recibida, que la secuencia sea creciente y que el caso de fallo registre `TIMEOUT` sin entrega. Sus 16 pruebas fijan el contrato. Los nodos Go (`cmd/node`) aún no están en la rama principal.

## 9. Calidad, pruebas y reproducibilidad

### 9.1 Estrategia

Cada motor tiene un **oráculo independiente** en Python. Las pruebas de caja negra compilan el C con `-Wall -Wextra -Werror`, lo ejecutan como lo haría el servidor y comparan cada número. Los artefactos documentados (trazas, Gantt, benchmark) se regeneran en las pruebas: si el motor cambia y el documento no, la prueba falla.

| Suite | Qué cubre | Resultado |
|---|---|---:|
| `make -C src/core_c test` | Cola, asignador, VFS (64 KB, 0 fugas), E/S en el planificador, reemplazo | 4 ejecutables OK |
| `make -C src/core_c stress` | 50 procesos × 6 algoritmos, memoria al 99.6 %, 1000 traducciones, 10 000 operaciones de cola | 4/4 OK, 0 errores |
| `pytest tests_python` | Oráculos CPU/E/S/memoria/reemplazo/asignación, caja negra C, Gantt, benchmark, cifrado, mensajes | 184 pruebas OK |
| `go test ./...` | Endpoints, Task Manager, VFS/terminal/editor, sincronización, concurrencia | 53 pruebas y subpruebas OK (1 se omite en Windows) |
| CI (GitHub Actions) | Todo lo anterior en Ubuntu, más `valgrind --leak-check=full` y `go test -race` | En cada *pull request* |

### 9.2 Hallazgos de QA corregidos durante el proyecto

- Cola de RR: las llegadas hasta el final del quantum se encolan antes de reinsertar al desalojado.
- Envejecimiento: la espera parcial se reinicia al ejecutar.
- Rechazo de PID duplicados, cero o negativos en C; trazas largas sin truncamiento (600 segmentos).
- Colores de Gantt sin repetición para más de 6 procesos.
- Sincronización: cancelación con contexto de las operaciones bloqueadas del buffer (sin goroutines colgadas al reiniciar); adquisición asimétrica completa en filósofos.

### 9.3 Cómo reproducir

```powershell
make -C src/core_c; make -C src/core_c test        # en Windows sin make: mingw32-make
python -m pip install -r tests_python/requirements.txt
python -m pytest -q tests_python
go test -count=1 ./...
python tests_python/io_benchmark.py                 # regenera docs/benchmarks
python tests_python/crypto_demo.py demo
python tests_python/file_allocation.py
go run ./cmd/server                                 # http://localhost:8080
```

## 10. Estado de cumplimiento por tarea

| Tarea | Responsable | Estado | Evidencia |
|---|---|---|---|
| T1.1–T1.6 servidor, escritorio, terminal, endpoints, Task Manager | I1 | Completo | `cmd/server`, `web/`, `docs/sprint*_integrante1.md` |
| T2.x CPU, `fork/exec`, memoria contigua, paginación, segmentación | I2 | Completo | `src/core_c`, trazas en `docs/traces` |
| T3.x semáforos, productor-consumidor, filósofos, RAG | I3 | Completo | `src/sync_go` |
| T4.1–T4.4, S3.1 oráculo, caja negra, Gantt, informe Beta, reemplazo | I4 | Completo | `tests_python`, `docs/informe_tecnico_beta.md` |
| S3.1 reemplazo en C | I2 | Completo; auditado contra Python | `test_page_replacement_c.py` |
| S3.2 VFS inodos y bloques | I2 | Completo; auditado como caja negra | `test_vfs_cli.py` |
| S3.3 comandos VFS en terminal · S3.4 Bloc de Notas | I1 · I3 | Completo | `docs/sprint3_integrante1.md`, `docs/sprint1_vfs_editor.md` |
| S3.5 asignación contigua/enlazada/indexada | I2 (C) · I4 (validación) | Oráculo y comparación listos; **falta la política seleccionable en C** | `file_allocation.py`, `docs/asignacion_archivos.md` |
| S4.1 ráfagas de E/S e interrupciones | I2 | Completo; auditado con oráculo | `test_io_benchmark.py` |
| S4.2 spooler de impresión | I3 | **Pendiente** | — |
| S4.3 usuarios y permisos `rwx` | I1 | **Pendiente** (inodos ya guardan dueño y modo) | — |
| S4.4 benchmark con E/S | I4 | Completo | `docs/benchmark_es.md`, `docs/benchmarks/` |
| S4.5 sondeo, interrupciones, DMA y buffering | I3 | **Pendiente** | — |
| S4.6 autenticación | I1 (pruebas I4) | **Pendiente** | — |
| S4.7 cifrado simétrico y asimétrico | I4 (integración I1) | Completo en Python; **falta endpoint Go** | `crypto_demo.py`, `docs/seguridad_cifrado.md` |
| S4.8 virtualización | I3 · I4 | Completo | `docs/virtualizacion.md` |
| S5.0 dos nodos y paso de mensajes | I3 (validación I4) | Validador listo; **faltan los nodos Go** | `distributed_trace.py`, `data/distributed_case.json` |
| S5.1 pantalla de arranque | I1 | **Pendiente** | — |
| S5.2 pruebas de estrés | I2 · I3 | Completo (C) | `src/core_c/stress_test.c` |
| S5.3 dossier y guía | I4 | Completo (este documento) | `docs/dossier_final.pdf` |
| S5.4 ensayo de sustentación | Equipo | Guion listo (sección 11) | — |


## 11. Guía de demostración para el jurado (12 minutos)

**Preparación (antes de entrar):** compilar los motores C, ejecutar `go run ./cmd/server`, abrir `http://localhost:8080`, tener una terminal con `python -m pytest -q tests_python` ya ejecutado y la salida visible. En Linux/WSL para `fork/exec`.

| Min. | Quién | Acción en pantalla | Qué decir / qué observar |
|---:|---|---|---|
| 0:00 | I1 | Escritorio, ventanas y terminal (`help`) | Arquitectura C/Go/Python; la terminal no ejecuta comandos del anfitrión |
| 1:00 | I2 | Task Manager → FCFS, SJF, RR (q = 4), Prioridad | Gantt y promedios: 5.75, 5.25, 9.25 (respuesta 4.0), 7.75; desempate por llegada y PID |
| 2:30 | I2 | Avanzar ticks y terminar P2 | El planificador C recalcula; el asignador libera 64 KB |
| 3:15 | I2 | Demostración `fork/exec` (Linux) y de hilos | PID/PPID reales frente a PIDs simulados; `waitpid` evita zombis |
| 4:00 | I3 | Sincronización → productor-consumidor | 20 producidos = 20 consumidos; semáforos `mutex/vacíos/llenos` |
| 5:00 | I3 | Filósofos: modo deadlock → alerta RAG → reiniciar → modo preventivo | Espera circular detectada con los PIDs del ciclo; orden asimétrico la rompe |
| 6:15 | I2 | MMU: traducir 10000; segmento (1, 300) y (1, 900) | 30480; 5500; *trap* por límite |
| 7:00 | I4 | Reemplazo: patrón de Belady con 3 y 4 marcos | FIFO 9 → 10 fallos; Óptimo como cota inferior; traza por referencia |
| 8:00 | I1 | Terminal: `mkdir docs`, `cd docs`, `write nota.txt hola`, `ls -l`; abrir en Bloc de Notas y guardar; `cat` | El VFS C persiste en la sesión; editor y terminal comparten la imagen |
| 9:00 | I4 | Mostrar `docs/benchmarks/respuesta_vs_quantum.svg` y la tabla de asignación | Compromiso del quantum con E/S; fragmentación externa de la contigua |
| 10:00 | I4 | `python tests_python/crypto_demo.py demo` | Bytes idénticos, clave incorrecta rechazada, límite de 190 B de RSA |
| 11:00 | I4 | Salida de `pytest` y del CI | Cada número mostrado está verificado contra un oráculo |
| 11:30 | Todos | Cierre y preguntas | Estado honesto de pendientes (sección 10) |

**Plan de contingencia.** Si el navegador falla, mostrar las trazas JSON y los SVG de `docs/`; si `fork/exec` no está disponible en Windows, explicar el JSON guardado por CI; si un motor no compila, ejecutar `pytest` para demostrar el resto.

## 12. Preguntas probables de sustentación

1. *¿Por qué SJF minimiza la espera promedio y por qué no se usa tal cual?* Atender primero los trabajos cortos reduce la suma de esperas; requiere conocer la ráfaga, que en la práctica se estima con un promedio exponencial.
2. *¿Por qué RR tiene mejor respuesta pero peor espera en el caso base?* Reparte la CPU en turnos de 4: todos empiezan pronto, pero los largos se interrumpen y esperan más en total.
3. *¿Cómo se calcula 30480?* Página = 10000 div 4096 = 2, desplazamiento = 10000 mod 4096 = 1808, marco 7: 7·4096 + 1808.
4. *¿Qué es la anomalía de Belady?* Más marcos producen más fallos con FIFO; no ocurre en algoritmos de pila (LRU, Óptimo).
5. *¿Cómo se previene el interbloqueo de los filósofos?* Rompiendo la espera circular con un orden asimétrico de adquisición.
6. *¿Qué diferencia hay entre semáforo y mutex?* El mutex es binario y lo libera quien lo tomó; el semáforo cuenta recursos.
7. *¿Por qué la asignación contigua falla con espacio libre suficiente?* Fragmentación externa: ningún hueco consecutivo alcanza.
8. *¿Por qué RSA no cifra directamente un archivo de 1 KB?* OAEP limita el mensaje a 190 B con RSA-2048; se usa cifrado híbrido.
9. *¿YacheOS es una máquina virtual?* No; simula mecanismos de SO dentro de procesos de usuario del anfitrión.
10. *¿Qué hace un nodo cuando el otro no responde?* Espera hasta el timeout configurado e informa el error sin bloquearse.

## 13. Conclusiones

1. Los módulos M1, M2 y M3 están completos, integrados en la web y verificados contra oráculos independientes; los valores exigidos por el curso (5.75, 5.25, 9.25/4.0, 7.75; 30480; 5500 y *trap*; Belady 9 → 10) se reproducen exactamente.
2. M4 dispone de un VFS C con inodos, terminal y editor auditados; la comparación de métodos de asignación está validada con un oráculo, y faltan la política seleccionable en C, el spooler y la simulación de sondeo/DMA.
3. En M5, el cifrado simétrico/asimétrico y la comparación de virtualización están entregados; usuarios, permisos y autenticación siguen pendientes. En M6, el contrato y el validador de mensajes están listos para los nodos Go.
4. La auditoría continua detectó y corrigió errores de un tick, de desempate y de concurrencia antes de que llegaran a la demostración. La práctica de comparar cada motor con un oráculo es la principal garantía de correctitud del proyecto.

## Referencias

- Silberschatz, A., Galvin, P. B. y Gagne, G. (2018). *Operating System Concepts* (10.ª ed.). Wiley. Caps. 3–8 (procesos, hilos, planificación, sincronización, interbloqueos), 9–10 (memoria), 12–14 (E/S y archivos), 16–18 (seguridad, protección y máquinas virtuales), 19 (sistemas distribuidos).
- Tanenbaum, A. S. y Bos, H. (2023). *Modern Operating Systems* (5.ª ed.). Pearson. Caps. 2–7 y 9.
- Popek, G. J. y Goldberg, R. P. (1974). Formal requirements for virtualizable third generation architectures. *Communications of the ACM*, 17(7), 412–421.
- Python Cryptographic Authority. *cryptography* — documentación de AEAD (AES-GCM), RSA/OAEP y Scrypt.
- Plan de sprints del proyecto: `plan_de_sprints_yacheos_6_modulos.md`; informe Beta: `docs/informe_tecnico_beta.md`.
