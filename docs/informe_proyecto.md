<!-- raw -->
<style>
.cover table.team { width: 94%; }
.cover table.team td:last-child, .cover table.team th:last-child { text-align: left; }
nav.toc > ol { column-count: 2; column-gap: 1.2cm; }
nav.toc li { break-inside: avoid; }
</style>
<section class="cover">
<div class="inst">UNIVERSIDAD NACIONAL DE INGENIERÍA<br>Facultad de Ingeniería Industrial y de Sistemas<br>Escuela Profesional de Ingeniería de Software</div>
<div>
<div class="subtitle">SW407 · Sistemas Operativos</div>
<div class="title">INFORME DEL PROYECTO</div>
<div class="subtitle"><strong>SO-Sim: Simulador educativo de un sistema operativo</strong><br>Implementación: <strong>YacheOS</strong> · Equipo <strong>Yandex Cherry</strong></div>
</div>
<table class="team">
<tr><th>Integrantes (apellidos y nombres)</th><th class="c">Código</th><th>Rol en el equipo</th></tr>
<tr><td>Monje Maron, Alan Josue</td><td class="c">20252150A</td><td>Líder técnico y orquestador web</td></tr>
<tr><td>Puertas Flores, Daniel Efrén</td><td class="c">20254064E</td><td>Ingeniero de CPU y memoria (Core)</td></tr>
<tr><td>Santiago Ayala, Luís Angel</td><td class="c">20250106E</td><td>Ingeniero de concurrencia y sincronización</td></tr>
<tr><td>Beltrán Mendoza, Jean Paul Tomas</td><td class="c">20250156B</td><td>Ingeniero de QA, oráculo teórico y analítica</td></tr>
</table>
<div class="subtitle">Docente: Mg. Ing. José Carlos, García La Riva<br>Sección: V · Ciclo: 2026-II</div>
<div class="subtitle">Lima, 14 de diciembre de 2026</div>
</section>
<div class="pagebreak"></div>
<!-- /raw -->

## Índice

<!-- toc -->

<!-- pagebreak -->

## Resumen

Este informe presenta **YacheOS**, el simulador educativo de sistema operativo desarrollado por el equipo Yandex Cherry para el proyecto *SO-Sim* del curso SW407. YacheOS se usa desde el navegador: ofrece un escritorio con ventanas, una terminal propia, un administrador de tareas, un bloc de notas y paneles de sincronización y memoria. Detrás de cada ventana hay un **motor ejecutable** —en C para planificación de CPU, memoria y sistema de archivos; en Go para orquestación y concurrencia; en Python para reemplazo de páginas y cifrado— y cada resultado se contrasta con un **oráculo teórico** independiente escrito en Python.

El simulador reproduce exactamente los valores de las prácticas del curso: tiempos de espera promedio de 5.75 (FCFS), 5.25 (SJF), 9.25 (Round Robin, q = 4) y 7.75 (prioridad); la traducción de la dirección virtual 10000 a la física 30480; la detección de violación de segmento; y la anomalía de Belady (FIFO pasa de 9 a 10 fallos al aumentar de 3 a 4 marcos). La calidad se respalda con 184 pruebas en Python, 53 pruebas y subpruebas en Go, 4 suites de pruebas en C, 4 pruebas de estrés y un pipeline de integración continua en GitHub Actions que ejecuta también `valgrind` y el detector de carreras de Go.

Los módulos M1 (procesos), M2 (sincronización) y M3 (memoria) están completos e integrados en la interfaz web. M4 (E/S y archivos) cuenta con un sistema de archivos virtual con inodos, terminal y editor. M5 y M6 tienen entregados el cifrado, la comparación de virtualización y el contrato de mensajes entre nodos; las partes no integradas se declaran explícitamente en la sección 12.

**Palabras clave:** sistema operativo, simulación, planificación de CPU, sincronización, paginación, sistema de archivos, oráculo de pruebas.

## 1. Introducción

### 1.1 Contexto y problema

Los conceptos de sistemas operativos —planificación, exclusión mutua, interbloqueo, paginación, sistemas de archivos— se enseñan normalmente con ejercicios en papel o modificando un núcleo real. Los ejercicios en papel no permiten observar el comportamiento dinámico (cómo cambia la cola de listos en cada tick, cuándo se bloquea un hilo), y trabajar con un núcleo real exige máquinas virtuales pesadas, compilar entornos Linux y depurar fallos de bajo nivel que desvían la atención del concepto.

### 1.2 Propuesta

YacheOS es un **laboratorio virtual interactivo** para la enseñanza de Sistemas Operativos en la FIIS-UNI. El estudiante abre una página web local y puede:

- ver un diagrama de Gantt y las métricas de cuatro algoritmos de planificación sobre la misma carga;
- provocar un interbloqueo entre cinco filósofos, ver la alerta del grafo de asignación de recursos y prevenirlo;
- traducir direcciones virtuales, provocar una violación de segmento y comparar algoritmos de reemplazo;
- crear directorios y archivos en un disco virtual desde una terminal y un editor de texto.

Todo ocurre dentro de procesos de usuario: YacheOS **no modifica** el núcleo, la memoria ni los dispositivos del equipo anfitrión.

### 1.3 Criterio de evidencia

En este informe, “verificado” significa que existe una prueba automatizada en el repositorio que compara el motor con un oráculo o con el valor teórico. Lo que no está integrado se declara como pendiente.

## 2. Objetivos

### 2.1 Objetivo general

Desarrollar un simulador web de sistema operativo que permita observar, comparar y verificar los mecanismos de los seis módulos del sílabo de SW407 mediante motores ejecutables y resultados reproducibles.

### 2.2 Objetivos específicos

1. **M1.** Implementar FCFS, SJF, Round Robin y prioridad sobre bloques de control de proceso (PCB), con ráfagas de E/S, y reproducir las métricas de la práctica de la semana 4.
2. **M2.** Modelar semáforos, productor-consumidor y la cena de los filósofos con concurrencia real (goroutines), incluyendo la detección y prevención de interbloqueos.
3. **M3.** Implementar asignación contigua, paginación, segmentación y reemplazo de páginas (FIFO, LRU y Óptimo), y demostrar la anomalía de Belady.
4. **M4.** Implementar un sistema de archivos virtual con inodos y mapa de bits, operable desde una terminal y un editor, y comparar métodos de asignación de bloques.
5. **M5.** Demostrar cifrado simétrico y asimétrico, y comparar máquinas virtuales con contenedores.
6. **M6.** Definir y validar el paso de mensajes entre dos nodos con manejo de fallos por *timeout*.
7. **Calidad.** Respaldar cada resultado con un oráculo independiente y pruebas automatizadas ejecutadas en integración continua.

## 3. Alcance y limitaciones

| Incluido | Fuera de alcance |
|---|---|
| Simulación determinista de PCB, colas, marcos, inodos y dispositivos como estructuras de datos | Modificar el kernel o el hardware del anfitrión |
| Terminal propia con comandos del simulador | Ejecutar una shell del anfitrión desde la web |
| Procesos reales con `fork/exec/waitpid` como demostración aislada (Linux/WSL) | Planificar procesos reales del anfitrión |
| Concurrencia real con goroutines en Go | Concurrencia a nivel de núcleo |
| Uso local en `localhost` para una sesión | Despliegue multiusuario en internet |

## 4. Organización y metodología

### 4.1 Equipo y responsabilidades

| N.° | Integrante | Rol | Responsabilidad principal en el repositorio |
|---:|---|---|---|
| 1 | Monje Maron, Alan Josue | Líder técnico y orquestador web | Servidor HTTP en Go, escritorio web, terminal, endpoints, Task Manager, comandos de archivos en la terminal |
| 2 | Puertas Flores, Daniel Efrén | CPU y memoria (Core en C) | Planificadores, `fork/exec`, asignación de memoria, paginación, segmentación, reemplazo en C, VFS con inodos, ráfagas de E/S, pruebas de estrés |
| 3 | Santiago Ayala, Luís Angel | Concurrencia y sincronización | Semáforo contador, productor-consumidor, filósofos, detector de interbloqueos, editor concurrente del VFS |
| 4 | Beltrán Mendoza, Jean Paul Tomas | QA, oráculo teórico y analítica | Oráculos en Python, auditorías de caja negra, diagramas de Gantt, benchmark del quantum, asignación de archivos, cifrado, validador de mensajes, informe y dossier |

### 4.2 Metodología de trabajo

El proyecto se desarrolló en **sprints** alineados con las entregas oficiales del curso. Cada tarea del plan (`plan_de_sprints_yacheos_6_modulos.md`) tiene un responsable, una definición de terminado y una evidencia verificable.

- **Control de versiones.** Repositorio GitHub `santiago2706/YaCheOS`. Cada tarea se trabaja en una rama propia (`feat/...`) con commits atómicos y se integra mediante *pull request* revisado. A la fecha, la rama principal suma 101 commits y 20 *pull requests* fusionados.
- **Integración continua.** GitHub Actions compila los motores C con `-Wall -Wextra -Werror`, ejecuta las pruebas C, `valgrind --leak-check=full`, las pruebas Python, `go test -race` y la verificación de sintaxis de los archivos JavaScript en cada *pull request*.
- **Gestión y comunicación.** Tareas en Notion; coordinación por WhatsApp y Google Meet.
- **Contratos JSON.** Cada motor recibe parámetros por argumentos, archivo o entrada estándar y responde JSON, de modo que cada integrante puede validar su módulo sin depender de la interfaz.

### 4.3 Cronograma

| Entrega oficial | Módulos | Responsables | Fecha interna planificada | Estado |
|---|---|---|---|---|
| Semana 4 · Práctica N.° 1 | M1 Procesos, hilos y planificación | I2 (motor CPU), I4 (oráculo QA), I1 (integración web) | 21/10/2026 | Entregado |
| Semana 7 · Trab. Domic. N.° 1 | M2 Sincronización y M3 Memoria | I3 (sincronización Go), I2 (memoria C), I4 (reemplazo) | 21/10/2026 | Entregado |
| Semana 10 · Práctica N.° 2 | M4 E/S y sistemas de archivos | I2 (inodos, E/S, interrupciones), I3 (editor) | 18/11/2026 | Entregado (VFS, terminal, editor) |
| Semana 15 · Trab. Domic. N.° 2 | M5, M6, integración y sustentación | Todo el equipo | 09/12/2026 | Integración final el 14/12/2026 |

## 5. Arquitectura del sistema

### 5.1 Principios de diseño

- **Simulación determinista en memoria.** Los PCB, marcos, inodos y dispositivos son estructuras de datos; las reglas de desempate son fijas (llegada y luego PID), por lo que una misma entrada produce siempre la misma traza.
- **Motores sin estado y servidor con estado.** El servidor Go conserva la simulación y la imagen del disco virtual durante la sesión; los motores C se ejecutan como subprocesos que reciben una entrada y devuelven JSON.
- **La interfaz no calcula.** Toda cifra que muestra la web proviene de un motor; la interfaz solo dibuja.
- **Seguridad del anfitrión.** La terminal web interpreta únicamente comandos del simulador.

### 5.2 Componentes

```text
Navegador: escritorio, terminal, Task Manager, Bloc de Notas,
           Sincronización, MMU y reemplazo
    |  HTTP/JSON (/api/v1/...)
Servidor Go (cmd/server): estado de la simulación, VFS de la sesión,
                          control de acceso concurrente
    |-- src/core_c    planificador, memoria, traducción, VFS,
    |                 reemplazo (C11, subprocesos sin estado)
    |-- src/sync_go   semáforos, productor-consumidor, filósofos,
    |                 grafo de recursos, VFS concurrente
    '-- tests_python  reemplazo y cifrado (JSON por stdin)
tests_python/  oráculos y auditorías de todos los motores
```

### 5.3 Tecnologías y justificación

| Lenguaje | Uso | Justificación |
|---|---|---|
| C11 | Planificador, memoria, VFS, reemplazo, `fork/exec` | Control explícito de estructuras (PCB, colas, mapa de bits) y cercanía al material del curso |
| Go | Servidor HTTP, orquestación, sincronización | Goroutines y canales para concurrencia real; detector de carreras `-race` |
| Python 3 | Oráculos, pruebas, Gantt, benchmark, cifrado | Implementaciones independientes y legibles para auditar los motores; librería `cryptography` |
| HTML/CSS/JS sin framework | Interfaz | Interfaz ligera que se abre sin instalación adicional |

### 5.4 Interfaz de programación (API)

| Endpoint | Función |
|---|---|
| `/api/v1/simulation` | Estado de la simulación de procesos (PCB, reloj, memoria) |
| `/api/v1/cpu/schedule` | Ejecuta el planificador C con el algoritmo pedido |
| `/api/v1/process/demo`, `/api/v1/thread/demo` | Demostraciones de `fork/exec` y de hilos |
| `/api/v1/memory/map`, `/translate`, `/replace` | Mapa de memoria, traducción de direcciones y reemplazo de páginas |
| `/api/v1/sync/status`, `/api/v1/sync/step` | Estado y avance de filósofos y productor-consumidor |
| `/api/v1/vfs/ls`, `mkdir`, `cd`, `cwd`, `cat`, `write`, `rm` | Operaciones del sistema de archivos virtual |
| `/api/v1/vfs/editor/open`, `/save` | Abrir y guardar archivos desde el Bloc de Notas |

### 5.5 Vista general de la aplicación

![Escritorio de YacheOS: terminal con ps y traducción MMU, y Task Manager ejecutando Round Robin](capturas/01_escritorio.png)

## 6. M1 · Procesos, hilos y planificación de CPU

### 6.1 Fundamentación

Un proceso es un programa en ejecución representado por su **PCB** (PID, estado, contadores, prioridad, memoria). Sus estados son `NEW → READY → RUNNING → (BLOCKED) → TERMINATED`. El planificador de corto plazo decide qué proceso `READY` pasa a `RUNNING`. Para cada proceso:

- **retorno** = finalización − llegada;
- **espera** = retorno − ráfaga de CPU (− tiempo en E/S, si lo hay);
- **respuesta** = primer despacho − llegada.

| Algoritmo | Criterio | Apropiativo | Riesgo |
|---|---|---|---|
| FCFS | Orden de llegada | No | Efecto convoy |
| SJF | Ráfaga más corta | No | Inanición de procesos largos; requiere conocer la ráfaga |
| Round Robin | Turno con quantum `q` | Sí | `q` pequeño: muchos cambios de contexto; `q` grande: degenera en FCFS |
| Prioridad | Menor número = mayor prioridad | Ambas variantes | Inanición, mitigada con envejecimiento (*aging*) |

### 6.2 Caso base de la semana 4

Procesos: P1 (llegada 0, ráfaga 5, prioridad 3), P2 (1, 3, 4), P3 (2, 8, 1), P4 (3, 6, 2); quantum 4. Las cifras son la salida del motor C y coinciden con el oráculo `ground_truth_semana4.py` y con la práctica.

| Algoritmo | Orden de ejecución | Espera media | Retorno medio | Respuesta media |
|---|---|---:|---:|---:|
| FCFS | P1[0–5] P2[5–8] P3[8–16] P4[16–22] | **5.75** | 11.25 | 5.75 |
| SJF no apropiativo | P1[0–5] P2[5–8] P4[8–14] P3[14–22] | **5.25** | 10.75 | 5.25 |
| RR (q = 4) | P1 P2 P3 P4 P1 P3 P4 | **9.25** | 14.75 | **4.00** |
| Prioridad no apropiativa | P1[0–5] P3[5–13] P4[13–19] P2[19–22] | **7.75** | 13.25 | 7.75 |

**Análisis.** SJF minimiza la espera promedio, ya que es óptimo para ese criterio entre los no apropiativos. RR obtiene la mejor respuesta (todos empiezan pronto) a costa de la mayor espera total, porque los procesos largos se interrumpen. La prioridad atiende primero a P3 y retrasa a P2 hasta el final.

![Task Manager durante Round Robin (q = 4): P3 en ejecución, P2 terminado y mapa de memoria contigua](capturas/03b_taskmanager_rr_en_curso.png)

![Diagrama de Gantt de Round Robin (q = 4) generado desde la traza del motor C](gantt/gantt_rr.svg)

### 6.3 Procesos reales e hilos

- **`fork/exec/waitpid`** (`process_demo.c`, Linux/WSL): crea un proceso hijo real, ejecuta otro programa y lo recolecta para evitar un proceso zombi; informa PID, PPID y estado de salida.
- **Hilos** (`GET /api/v1/thread/demo`): dos hilos comparten el espacio de direcciones del proceso y su resultado se combina tras `join`.

### 6.4 Ráfagas de E/S y efecto del quantum

Un proceso puede alternar ráfagas de CPU y de E/S. Al solicitar E/S pasa a `BLOCKED` y cede la CPU; una interrupción de fin de E/S lo devuelve a `READY`. Para medir el efecto del quantum se ejecutó el motor C con tres cargas deterministas de 10 procesos y diez quantums distintos. Antes de usar cada corrida, se comparó tick a tick con un oráculo independiente: las 30 corridas coinciden.

![Tiempo de respuesta promedio frente al quantum para tres perfiles de carga](benchmarks/respuesta_vs_quantum.svg)

| Perfil | q = 1: respuesta / despachos | q = 4: respuesta / despachos | q = 16: respuesta / despachos | Uso de CPU |
|---|---:|---:|---:|---:|
| E/S intensiva | 1.8 / 112 | 4.5 / 51 | 4.5 / 51 | 82–84 % |
| Mixto | 2.9 / 170 | 11.6 / 57 | 16.6 / 36 | 95–98 % |
| CPU intensiva | 3.6 / 157 | 15.8 / 45 | 42.8 / 14 | 100 % |

**Conclusiones del experimento.** La respuesta crece con el quantum (hasta 12 veces en la carga de CPU). Sin costo de cambio de contexto el throughput casi no varía; con un costo de 0.5 ticks por despacho, `q = 1` pierde entre 16 y 30 % de throughput frente a `q = 16`. Cuando `q` supera la ráfaga máxima, RR equivale a FCFS. Por tanto, conviene un quantum algo mayor que la ráfaga típica de CPU.

## 7. M2 · Sincronización y concurrencia

### 7.1 Fundamentación

Una **condición de carrera** ocurre cuando el resultado depende del orden en que hilos concurrentes acceden a datos compartidos. La **sección crítica** debe garantizar exclusión mutua, progreso y espera acotada. Un **semáforo** contador ofrece `P/wait` (decrementa o bloquea) y `V/signal` (incrementa y despierta). Un **interbloqueo** exige simultáneamente exclusión mutua, retención y espera, no apropiación y espera circular (condiciones de Coffman): basta romper una para prevenirlo.

### 7.2 Implementación y verificación

| Componente | Diseño | Verificación automatizada |
|---|---|---|
| Semáforo contador | Mutex, contador de permisos y aviso por canal; las esperas se pueden cancelar con contexto y el contador se restaura | Exclusión mutua bajo carga; cancelación sin pérdida de permisos |
| Productor-consumidor | Buffer de 5; semáforos `mutex = 1`, `vacíos = 5`, `llenos = 0` | 20 producidos = 20 consumidos, sin pérdidas, duplicados, desbordes ni subdesbordes |
| Filósofos comensales | 5 filósofos y 5 tenedores; modo con interbloqueo (todos toman el izquierdo) y modo preventivo (orden asimétrico) | El modo preventivo progresa en 10 000 ciclos; el interbloqueo se reproduce y se reinicia |
| Detector de interbloqueos | Grafo de asignación de recursos: proceso → recurso solicitado → proceso que lo retiene | Detecta el ciclo y reporta exactamente los participantes |
| Análisis de concurrencia | Resume bloqueos, reanudaciones, cancelaciones, ocupación máxima y esperas pendientes | Pruebas de estrés: ninguna goroutine queda bloqueada tras reiniciar |
| Editor concurrente del VFS | Lectores en paralelo; una escritura excluye lecturas; reemplazo atómico | Un lector ve el archivo anterior o el nuevo completo, nunca uno parcial |

![Cena de los filósofos en modo de interbloqueo: los cinco esperan un tenedor y se muestra la alerta del grafo de recursos](capturas/04_filosofos_deadlock.png)

**Prevención.** En el modo preventivo un filósofo toma los tenedores en orden inverso al resto, lo que rompe la espera circular y garantiza progreso.

![Productor-consumidor: semáforos mutex = 1, vacíos = 3, llenos = 2 y registro de eventos del backend Go](capturas/05_productor_consumidor.png)

En la prueba de la interfaz se intentaron 7 producciones sobre un buffer de 5: las dos operaciones sobrantes se bloquearon y se cancelaron limpiamente (evento `CANCELLED`), y los semáforos volvieron a su estado inicial al vaciar el buffer.

## 8. M3 · Gestión de memoria

### 8.1 Asignación contigua y fragmentación

First Fit elige el primer hueco suficiente y Best Fit el más pequeño que alcance. Ambos requieren un hueco **contiguo**: en el caso de prueba quedan 6 unidades libres repartidas en huecos de 2, y una solicitud de 3 se rechaza por fragmentación externa. La compactación o la paginación resuelven el problema.

### 8.2 Paginación

Con páginas de 4096 B y la tabla P0→M5, P1→M2, P2→M7, P3→M0:

```text
dirección virtual 10000 -> página = 10000 div 4096 = 2,
                           desplazamiento = 10000 mod 4096 = 1808
página 2 -> marco 7     -> dirección física = 7 × 4096 + 1808 = 30480
```

### 8.3 Segmentación

| Segmento | Base | Límite | Rango válido |
|---|---:|---:|---|
| 0 · Código | 1000 | 400 | 1000–1399 |
| 1 · Datos | 5200 | 800 | 5200–5999 |
| 2 · Pila | 9000 | 300 | 9000–9299 |

`(1, 300) → 5500`; `(1, 900)` produce una excepción de violación de segmento porque el desplazamiento debe ser menor que el límite.

### 8.4 Reemplazo de páginas

FIFO expulsa la página más antigua; LRU, la usada hace más tiempo; Óptimo, la que se usará más tarde (requiere conocer el futuro y sirve como referencia teórica). Para el patrón `1,2,3,4,1,2,5,1,2,3,4,5`:

| Marcos | FIFO | LRU | Óptimo |
|---:|---:|---:|---:|
| 3 | 9 | 10 | 7 |
| 4 | **10** | 8 | 6 |

FIFO pasa de 9 a 10 fallos al **aumentar** los marcos: **anomalía de Belady**. LRU y Óptimo son algoritmos de pila y no la presentan. El reemplazo existe en Python y en C; una auditoría compara ambas versiones en 150 patrones aleatorios con trazas idénticas.

![Panel MMU: traducción 10000 → 30480, excepción de segmento (1, 900) y comparación de reemplazo con 3 marcos](capturas/06_mmu_reemplazo.png)

## 9. M4 · E/S y sistemas de archivos

### 9.1 Sistema de archivos virtual

El VFS en C usa un disco virtual de 256 bloques de 1 KB, 64 inodos y un mapa de bits explícito. Cada inodo guarda propietario, permisos, tamaño, 12 punteros directos y un bloque indirecto simple; un archivo de 64 KB ocupa 64 bloques de datos más 1 indirecto. La terminal ofrece `ls -l`, `mkdir`, `cd`, `pwd`, `cat`, `write` y `rm`, y el Bloc de Notas guarda en la misma imagen de disco.

![Terminal de YacheOS: creación de un directorio y un archivo en el VFS, listado con permisos e inodo, y lectura con cat](capturas/02_terminal_vfs.png)

![Bloc de Notas: archivo guardado en el VFS y reabierto desde el disco virtual](capturas/07_editor.png)

La auditoría de caja negra comprueba la ida y vuelta byte a byte de un archivo de 64 KB, que borrar y reescribir devuelven todos los bloques, que un archivo de 64 KB + 1 B se rechaza sin efectos secundarios, que el disco lleno se informa y se recupera, y que las rutas inválidas no alteran el disco.

### 9.2 Métodos de asignación de bloques

Se implementó un modelo que escribe bytes reales en un disco de 16 bloques de 64 B con los tres métodos clásicos. Escenario: crear A(120 B), B(180), C(120), D(180), E(60); borrar B y D; crear F(360 B).

| Criterio | Contigua | Enlazada | Indexada |
|---|---|---|---|
| Crear F (6 bloques) | **Falla**: 11 libres, hueco máximo 5 | 2→3→4→7→8→9 | índice 3; datos 4, 5, 6, 10, 11, 12 |
| Fragmentación externa | 0.545 | 0 | 0 |
| Metadatos | (inicio, longitud) | 2 B por bloque | 1 bloque índice por archivo |
| Lecturas: archivo completo / último byte | 6 / 1 | 6 / 6 | 7 / 2 |

La contigua ofrece el mejor acceso pero sufre fragmentación externa; la enlazada la elimina pero el acceso directo es secuencial; la indexada combina acceso directo con un bloque de metadatos, que es el diseño adoptado por el VFS de YacheOS.

### 9.3 Modalidades de E/S

| Modalidad | Intervención de CPU | Ventaja | Costo |
|---|---|---|---|
| Sondeo (*polling*) | La CPU consulta el dispositivo en un bucle | Simple | Desperdicia ciclos en espera activa |
| Interrupciones | El dispositivo avisa al terminar | Libera la CPU (modelado en el planificador) | Costo por interrupción y cambio de contexto |
| DMA | El controlador copia el bloque completo a memoria | Ideal para transferencias grandes | Requiere controlador; compite por el bus |

El *buffering* desacopla las velocidades de productor y consumidor; el *spooling* serializa trabajos completos hacia un dispositivo no compartible, como una impresora.

## 10. M5 · Seguridad y virtualización

### 10.1 Protección

Los inodos almacenan propietario y permisos octales (`0755` en directorios, `0644` en archivos), visibles con `ls -l`. El modelo UNIX `rwx` evalúa tres clases (propietario, grupo, otros). Las contraseñas deben verificarse con un hash lento y salado (bcrypt, scrypt o Argon2), nunca en texto plano.

### 10.2 Cifrado simétrico y asimétrico

| Aspecto | AES-256-GCM (simétrico) | RSA-2048 OAEP-SHA256 (asimétrico) |
|---|---|---|
| Clave | Una clave compartida de 256 bits (aleatoria o derivada con Scrypt) | La pública cifra y la privada descifra |
| Límite de mensaje | 64 KB (tamaño máximo de archivo del VFS) | 190 bytes = 256 − 2·32 − 2 |
| Integridad | La etiqueta GCM detecta clave incorrecta, un bit alterado o cambio de ruta | Una clave privada ajena produce error |
| Archivo de prueba (60 B) | 76 B + nonce de 12 B; descifrado exacto | 256 B; descifrado exacto |

La demostración comprueba que el texto cifrado difiere del original, que se recuperan exactamente los bytes, que una clave incorrecta o un bit alterado fallan, y que RSA rechaza un archivo de 191 B. Para archivos grandes se usa un esquema **híbrido**: RSA protege una clave AES.

### 10.3 Virtualización

| Criterio | Máquina virtual | Contenedor |
|---|---|---|
| Virtualiza | El hardware: cada VM tiene su propio kernel | La vista del SO: comparte el kernel del anfitrión |
| Aislamiento | Fuerte (frontera: hipervisor) | Menor (namespaces, cgroups) |
| Recursos y arranque | GB y segundos o minutos | MB y milisegundos o segundos |
| Ejemplos | KVM, Hyper-V, VirtualBox | Docker, Podman, LXC |

YacheOS no es una máquina virtual ni un contenedor: es un conjunto de procesos de usuario que simulan mecanismos de un SO. Al ejecutarse en WSL2, el servidor corre dentro de una máquina virtual ligera de Hyper-V, un ejemplo real de virtualización.

## 11. M6 · Sistemas distribuidos

Un sistema distribuido coordina procesos sin memoria compartida mediante **paso de mensajes**. Sin reloj global, un nodo no puede distinguir entre un par lento y uno caído; por eso toda espera necesita un **timeout**. El caso definido para el proyecto (`data/distributed_case.json`) usa dos nodos en `localhost` (A:9101 y B:9102): una solicitud A→B, una respuesta B→A que referencia a la solicitud, y un caso de fallo en el que, con B detenido, A debe informar `TIMEOUT` en 2 s como máximo sin bloquearse.

El validador `distributed_trace.py` verifica que cada recepción corresponda a un envío previo sin alteraciones, que los identificadores sean únicos, que la respuesta corresponda a una solicitud recibida y que el caso de fallo registre `TIMEOUT` sin entrega. Sus 16 pruebas fijan el contrato que deben cumplir los nodos.

## 12. Pruebas y aseguramiento de calidad

### 12.1 Estrategia: oráculos independientes

Cada motor tiene una implementación de referencia en Python escrita a partir de la teoría, sin copiar el código C o Go. Las pruebas de caja negra compilan el motor con `-Wall -Wextra -Werror`, lo ejecutan como lo haría el servidor y comparan cada número con el oráculo. Los artefactos del informe (trazas, diagramas de Gantt, curvas del benchmark) se regeneran en las pruebas: si el motor cambia y el documento no, la prueba falla.

| Suite | Qué cubre | Resultado |
|---|---|---:|
| Pruebas C (`make test`) | Colas, asignador, VFS (64 KB, sin fugas), E/S en el planificador, reemplazo | 4 suites OK |
| Estrés C (`make stress`) | 50 procesos × 6 algoritmos, memoria al 99.6 %, 1000 traducciones, 10 000 operaciones de cola | 4/4 OK |
| Python (`pytest`) | Oráculos de CPU, E/S, memoria, reemplazo, asignación; caja negra; Gantt; benchmark; cifrado; mensajes | 184 OK |
| Go (`go test`) | Endpoints, Task Manager, VFS, terminal, editor, sincronización, concurrencia | 53 OK (1 se omite en Windows) |
| Integración continua | Todo lo anterior en Ubuntu, más `valgrind` y `go test -race` | En cada *pull request* |

### 12.2 Defectos detectados y corregidos

- En Round Robin, los procesos que llegan durante el quantum se encolan antes de reinsertar al proceso desalojado (antes se invertía el orden).
- El envejecimiento reinicia la espera parcial al ejecutar.
- El motor C rechaza PID duplicados, cero o negativos y ráfagas mal formadas sin producir salida parcial.
- El buffer acotado cancela con contexto las operaciones bloqueadas, sin dejar goroutines colgadas al reiniciar.
- Se retiraron del repositorio binarios compilados que se habían versionado por error.

## 13. Estado de cumplimiento

| Módulo | Entregado y verificado | Pendiente de integración |
|---|---|---|
| M1 Procesos y planificación | FCFS, SJF, RR, prioridad (con y sin desalojo, con envejecimiento), ráfagas de E/S, `fork/exec`, hilos, Gantt, benchmark | — |
| M2 Sincronización | Semáforos, productor-consumidor, filósofos con prevención, detector de interbloqueos, análisis de concurrencia | — |
| M3 Memoria | Asignación contigua, paginación, segmentación, FIFO/LRU/Óptimo en C y Python | — |
| M4 E/S y archivos | VFS con inodos, terminal, editor, comparación de métodos de asignación, interrupciones en el planificador | Política de asignación seleccionable en C, spooler de impresión, simulación comparativa de sondeo/DMA |
| M5 Seguridad y virtualización | Cifrado AES-GCM y RSA-OAEP, comparación VM/contenedor, permisos en inodos | Usuarios, `chmod`/`su` y autenticación en la interfaz; endpoint de cifrado |
| M6 Distribuidos | Caso de prueba y validador del contrato de mensajes | Nodos Go que intercambian los mensajes |

## 14. Conclusiones

1. Los módulos M1, M2 y M3 están completos, integrados en la web y verificados contra oráculos independientes; los valores de las prácticas (5.75, 5.25, 9.25/4.0, 7.75; 30480; 5500 y excepción de segmento; Belady 9 → 10) se reproducen exactamente.
2. El sistema de archivos virtual con inodos, la terminal y el editor funcionan sobre la misma imagen de disco y superaron una auditoría de caja negra sin fugas de bloques.
3. El experimento del quantum mostró de forma cuantitativa el compromiso entre tiempo de respuesta y costo de cambio de contexto, y que con E/S frecuente la CPU queda ociosa independientemente del quantum.
4. Comparar cada motor con un oráculo independiente fue la principal garantía de correctitud: detectó errores de un tick, de desempate y de concurrencia antes de que llegaran a la interfaz.
5. Separar motores, servidor e interfaz mediante contratos JSON permitió que los cuatro integrantes trabajaran en paralelo y validaran su módulo de forma aislada.

## 15. Recomendaciones y trabajo futuro

- Integrar en la interfaz la política seleccionable de asignación de bloques, el spooler y la comparación de sondeo, interrupciones y DMA.
- Completar el modelo de usuarios con autenticación por hash salado y la verificación de permisos `rwx` en terminal y editor.
- Exponer el cifrado mediante un endpoint Go reutilizando el contrato JSON ya probado.
- Implementar los dos nodos Go y conectarlos al validador de trazas existente.
- Añadir un modo guiado con ejercicios para que el estudiante prediga un resultado antes de ejecutarlo.

## Referencias

- Silberschatz, A., Galvin, P. B. y Gagne, G. (2018). *Operating System Concepts* (10.ª ed.). Wiley.
- Tanenbaum, A. S. y Bos, H. (2023). *Modern Operating Systems* (5.ª ed.). Pearson.
- Popek, G. J. y Goldberg, R. P. (1974). Formal requirements for virtualizable third generation architectures. *Communications of the ACM*, 17(7), 412–421.
- Python Cryptographic Authority. *cryptography*: documentación de AES-GCM, RSA-OAEP y Scrypt.
- Repositorio del proyecto: https://github.com/santiago2706/YaCheOS

## Anexo A. Manual de ejecución

**Requisitos:** Go 1.21 o superior, GCC (MinGW en Windows), Python 3.11 o superior y un navegador moderno.

```powershell
git clone https://github.com/santiago2706/YaCheOS.git
cd YaCheOS
make -C src/core_c                        # en Windows: mingw32-make -C src/core_c
go run ./cmd/server                       # abrir http://localhost:8080
```

**Verificación de calidad:**

```powershell
make -C src/core_c test
python -m pip install -r tests_python/requirements.txt
python -m pytest -q tests_python
go test -count=1 ./...
```

**Demostraciones por línea de comandos:**

```powershell
python tests_python/io_benchmark.py       # benchmark del quantum
python tests_python/file_allocation.py    # métodos de asignación
python tests_python/crypto_demo.py demo   # cifrado AES y RSA
```

## Anexo B. Comandos de la terminal de YacheOS

| Comando | Función |
|---|---|
| `help` | Lista los comandos disponibles |
| `ps` | Muestra los procesos de la simulación (PID, estado, ráfagas, memoria) |
| `run <algoritmo> [archivo] [q]` | Ejecuta el planificador C (FCFS, SJF, RR, PRIORIDAD) |
| `kill <PID>` | Termina un proceso y libera su bloque de memoria |
| `mmu <dirección> [tamaño_página]` | Traduce una dirección virtual por paginación |
| `seg <segmento> <desplazamiento>` | Traduce por segmentación y detecta violaciones de límite |
| `replace [marcos]` | Compara FIFO, LRU y Óptimo |
| `sync status`, `sync step`, `sync deadlock`, `sync preventive` | Controla la simulación de sincronización |
| `open tasks`, `open sync`, `open about` | Abre la ventana correspondiente |
| `ls [-l] [ruta]`, `mkdir`, `cd`, `pwd` | Navegación del sistema de archivos virtual |
| `cat`, `write <archivo> <texto>`, `rm` | Lectura, escritura y borrado de archivos |
| `uname -a`, `date`, `echo` | Utilidades del sistema simulado |
