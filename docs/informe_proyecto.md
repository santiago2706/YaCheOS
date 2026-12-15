<!-- raw -->
<style>
.cover .logo { height: 3.6cm; margin: 0 auto .3em; display: block; }
.cover table.team { width: 94%; }
.cover table.team td:last-child, .cover table.team th:last-child { text-align: left; }
nav.toc > ol { column-count: 2; column-gap: 1.2cm; }
nav.toc li { break-inside: avoid; }
figure img[src*="diagramas"] { width: 100%; height: auto; }
</style>
<section class="cover">
<div>
<img class="logo" src="img/logo_uni.png" alt="Logo de la Universidad Nacional de Ingeniería">
<div class="inst">UNIVERSIDAD NACIONAL DE INGENIERÍA<br>Facultad de Ingeniería Industrial y de Sistemas<br>Escuela Profesional de Ingeniería de Software</div>
</div>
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
<div class="subtitle">Docente: Mg. Ing. José Carlos, García La Riva<br>Sección: V · Ciclo: 2026-II<br>Lima, 14 de diciembre de 2026</div>
</section>
<div class="pagebreak"></div>
<!-- /raw -->

## Índice

<!-- toc -->

<!-- pagebreak -->

## Resumen

Este informe presenta **YacheOS**, el simulador de sistema operativo que el equipo Yandex Cherry construyó para el proyecto *SO-Sim* del curso SW407. La idea es sencilla: que un estudiante pueda **ver** cómo trabaja un sistema operativo por dentro, **comparar** distintas formas de resolver un mismo problema y **comprobar** que los resultados son correctos.

YacheOS se abre en el navegador y se parece a un escritorio con ventanas. Desde allí se puede ver cómo se reparten los turnos de la CPU entre procesos, cómo cinco “filósofos” quedan bloqueados esperando tenedores, cómo se traduce una dirección de memoria o cómo se guardan los archivos en un disco simulado. Detrás de cada ventana hay un programa real que hace el cálculo: en C para la CPU, la memoria y los archivos; en Go para coordinar todo y simular la concurrencia; y en Python para el reemplazo de páginas y el cifrado.

Para asegurarnos de que cada número es correcto, escribimos una segunda versión independiente de cada cálculo, a la que llamamos **oráculo**. Unas pruebas automáticas comparan ambos resultados cada vez que alguien cambia el código. Gracias a esto, el simulador reproduce exactamente los valores de las prácticas del curso, por ejemplo una espera promedio de 9.25 en Round Robin, la traducción de la dirección 10000 a la 30480 y la anomalía de Belady.

Los módulos de procesos (M1), sincronización (M2), memoria (M3) y sistemas distribuidos (M6) están completos. Los de archivos (M4) y seguridad (M5) tienen su base terminada y comprobada, y lo que falta integrar se indica con claridad en la sección 13. Las palabras técnicas que aparecen se explican la primera vez que se usan y también en el glosario del Anexo A.

## 1. Introducción

### 1.1 El problema que quisimos resolver

Un sistema operativo es el programa que administra la computadora: decide qué programa usa la CPU en cada momento, reparte la memoria, guarda los archivos y evita que los programas se estorben entre sí. Es difícil de estudiar porque casi todo lo que hace es invisible.

En clase estos temas se practican sobre papel: se dibuja una línea de tiempo, se calcula un promedio y se compara con la respuesta del profesor. El papel muestra el resultado final, pero no el proceso, es decir, cómo cambia la fila de programas en espera o qué ocurre en la memoria en cada instante. Y si un estudiante quiere ver un caso real, tiene que instalar máquinas virtuales y herramientas que le quitan tiempo y lo alejan del concepto que quería entender.

### 1.2 Nuestra propuesta

YacheOS es un **laboratorio virtual** para el curso. Basta abrir una página en el navegador para:

- ver el orden en que se atienden los procesos con cuatro algoritmos distintos y comparar cuánto espera cada uno;
- provocar un bloqueo mutuo entre cinco filósofos, ver cómo el sistema lo detecta y luego evitarlo;
- traducir direcciones de memoria, provocar un acceso prohibido y comparar formas de reemplazar páginas;
- crear carpetas y archivos desde una terminal y un editor de texto.

Todo ocurre dentro del simulador. YacheOS no toca el sistema operativo real de la computadora, así que se puede experimentar sin riesgo.

### 1.3 Cómo está organizado este informe

Las secciones 2 a 4 explican qué buscamos y cómo nos organizamos. La sección 5 muestra cómo está construido el simulador. Las secciones 6 a 11 recorren los seis módulos del curso, cada uno con una explicación breve de la teoría, lo que construimos y una imagen de la aplicación. La sección 12 explica cómo comprobamos que todo funciona, y las secciones 13 a 15 resumen el estado final, las conclusiones y lo que haríamos después.

## 2. Objetivos

### 2.1 Objetivo general

Construir un simulador web de sistema operativo que permita observar, comparar y comprobar los temas de los seis módulos de SW407, con resultados que se puedan repetir y verificar.

### 2.2 Objetivos específicos

1. **Procesos (M1).** Simular cuatro formas de repartir la CPU (FCFS, SJF, Round Robin y prioridad) y obtener los mismos promedios que la práctica de la semana 4.
2. **Sincronización (M2).** Mostrar cómo varios procesos comparten recursos sin estorbarse, y cómo se produce y se evita un bloqueo mutuo.
3. **Memoria (M3).** Mostrar cómo se reparte y se traduce la memoria, y comparar formas de reemplazar páginas, incluida la anomalía de Belady.
4. **Archivos (M4).** Construir un disco simulado con carpetas y archivos, que se pueda usar desde una terminal y desde un editor.
5. **Seguridad (M5).** Demostrar cómo se protege un archivo con cifrado y explicar la diferencia entre una máquina virtual y un contenedor.
6. **Sistemas distribuidos (M6).** Definir cómo se comunican dos computadoras por mensajes y qué hacer cuando una no responde.
7. **Calidad.** Comprobar cada resultado con un cálculo independiente y con pruebas automáticas.

## 3. Alcance

| Lo que YacheOS hace | Lo que YacheOS no hace |
|---|---|
| Simula procesos, memoria, archivos y dispositivos dentro del programa | No modifica el sistema operativo real ni el hardware |
| Ofrece una terminal propia con comandos del simulador | No ejecuta comandos de la computadora real |
| Muestra un ejemplo aislado de procesos reales en Linux | No controla los programas reales de la computadora |
| Usa concurrencia real (varias tareas a la vez) en Go | No trabaja dentro del núcleo del sistema operativo |
| Funciona en la computadora del estudiante (localhost) | No está publicado en internet para varios usuarios |

## 4. El equipo y la forma de trabajo

### 4.1 Quién hizo qué

| Integrante | Rol | Aporte principal |
|---|---|---|
| Monje Maron, Alan Josue | Líder técnico y orquestador web | Servidor, escritorio web, terminal, Task Manager y comandos de archivos |
| Puertas Flores, Daniel Efrén | CPU y memoria (motores en C) | Planificadores, memoria, paginación, segmentación, reemplazo de páginas, disco simulado, E/S y pruebas de estrés |
| Santiago Ayala, Luís Angel | Concurrencia y sincronización | Semáforos, productor-consumidor, filósofos, detector de bloqueos y editor de texto |
| Beltrán Mendoza, Jean Paul Tomas | QA, oráculo teórico y analítica | Oráculos, pruebas automáticas, diagramas de Gantt, experimento del quantum, asignación de archivos, cifrado, validación de mensajes e informe |

### 4.2 Cómo trabajamos

Dividimos el proyecto en *sprints*, es decir, periodos cortos de trabajo con metas claras, alineados con las entregas del curso. Cada tarea del plan tenía un responsable y una forma concreta de comprobar que estaba terminada.

El código está en GitHub. Cada integrante trabajó en su propia **rama** (una copia separada del proyecto), guardó sus avances en **commits** (cambios pequeños con una descripción) y pidió integrarlos mediante un **pull request** (una solicitud de revisión). Antes de aceptar cualquier cambio, GitHub ejecuta automáticamente todas las pruebas. Al cierre, la rama principal reúne 101 commits y 20 pull requests aceptados. Las tareas se organizaron en Notion y la coordinación fue por WhatsApp y Google Meet.

![Recorrido de un cambio: desde la rama de cada integrante hasta la rama principal](diagramas/flujo_trabajo.svg)

### 4.3 Cronograma

| Entrega del curso | Módulos | Responsables | Fecha interna | Estado |
|---|---|---|---|---|
| Semana 4 · Práctica N.° 1 | M1 Procesos | Integrantes 2, 4 y 1 | 21/10/2026 | Entregado |
| Semana 7 · Trabajo domiciliario N.° 1 | M2 Sincronización y M3 Memoria | Integrantes 3, 2 y 4 | 21/10/2026 | Entregado |
| Semana 10 · Práctica N.° 2 | M4 E/S y archivos | Integrantes 2 y 3 | 18/11/2026 | Entregado |
| Semana 15 · Trabajo domiciliario N.° 2 | M5, M6 e integración final | Todo el equipo | 09/12/2026 | Integración final el 14/12/2026 |

## 5. Cómo está construido YacheOS

### 5.1 Las piezas y cómo se comunican

YacheOS tiene tres capas. La primera es lo que se ve en el navegador: el escritorio y sus ventanas. Esta capa solo dibuja y nunca calcula un resultado por su cuenta. La segunda es un servidor escrito en Go que actúa como coordinador: recibe lo que el usuario pide, recuerda el estado de la sesión y llama al programa que debe hacer el cálculo. La tercera son los **motores**, pequeños programas especializados que hacen el trabajo: los de C calculan la CPU, la memoria y los archivos; el paquete de Go simula la sincronización; y los módulos de Python se encargan del reemplazo de páginas y el cifrado.

Las piezas se envían los datos en **JSON**, un formato de texto sencillo y ordenado. Eso permitió que cada integrante probara su motor por separado, sin esperar a que la interfaz estuviera lista.

![Arquitectura de YacheOS: interfaz, servidor coordinador, motores y oráculos](diagramas/arquitectura.svg)

### 5.2 Por qué elegimos estos lenguajes

| Lenguaje | Para qué lo usamos | Por qué |
|---|---|---|
| C | Planificación de CPU, memoria, disco simulado | Es el lenguaje de los sistemas operativos reales y permite manejar las estructuras tal como las describe el libro |
| Go | Servidor y sincronización | Permite ejecutar muchas tareas a la vez de forma sencilla y trae herramientas para detectar errores de concurrencia |
| Python | Oráculos, pruebas, gráficos y cifrado | Es fácil de leer, ideal para escribir una segunda versión de cada cálculo y comparar |
| HTML, CSS y JavaScript | Interfaz | Funciona en cualquier navegador sin instalar nada |

### 5.3 Principios que seguimos

- **Mismo dato de entrada, mismo resultado.** Cuando dos procesos empatan, siempre gana el que llegó primero y, si llegaron juntos, el de menor número. Por eso una simulación se puede repetir y da siempre lo mismo.
- **La interfaz no inventa números.** Todo lo que se muestra viene de un motor.
- **Seguridad.** La terminal solo entiende comandos del simulador.

### 5.4 Vista general

![Escritorio de YacheOS: a la izquierda la terminal propia; a la derecha el Task Manager ejecutando Round Robin](capturas/01_escritorio.png)

## 6. M1 · Procesos y planificación de la CPU

### 6.1 La idea

Un **proceso** es un programa en ejecución. El sistema operativo guarda sus datos en una ficha llamada **PCB** (bloque de control del proceso): su número (PID), su estado, cuánto tiempo de CPU necesita y cuánta memoria usa. Como la CPU solo atiende a un proceso a la vez, el **planificador** decide quién la usa en cada momento. Un proceso pasa por varios estados:

![Estados de un proceso y qué provoca cada cambio](diagramas/estados_proceso.svg)

Para comparar los algoritmos se usan tres medidas, todas en unidades de tiempo:

- **Tiempo de espera:** cuánto estuvo el proceso en la fila sin usar la CPU.
- **Tiempo de retorno:** cuánto tardó desde que llegó hasta que terminó.
- **Tiempo de respuesta:** cuánto tardó en recibir la CPU por primera vez.

| Algoritmo | Cómo elige | ¿Puede interrumpir? | Riesgo |
|---|---|---|---|
| FCFS | Atiende en orden de llegada | No | Un proceso largo al inicio retrasa a todos (efecto convoy) |
| SJF | Elige el que necesita menos CPU | No | Los procesos largos pueden esperar indefinidamente |
| Round Robin | Da turnos de duración fija (*quantum*) | Sí | Turnos muy cortos generan muchos cambios; muy largos lo vuelven FCFS |
| Prioridad | Atiende primero al más importante | Según la variante | Los menos importantes pueden quedar relegados; se corrige con envejecimiento |

### 6.2 El caso de la semana 4

Usamos los mismos cuatro procesos de la práctica: P1 llega en 0 y necesita 5 unidades de CPU; P2 llega en 1 y necesita 3; P3 llega en 2 y necesita 8; y P4 llega en 3 y necesita 6. Sus prioridades son 3, 4, 1 y 2, y el turno de Round Robin dura 4.

| Algoritmo | Orden de atención | Espera promedio | Retorno promedio | Respuesta promedio |
|---|---|---:|---:|---:|
| FCFS | P1, P2, P3, P4 | **5.75** | 11.25 | 5.75 |
| SJF | P1, P2, P4, P3 | **5.25** | 10.75 | 5.25 |
| Round Robin (turno 4) | P1, P2, P3, P4, P1, P3, P4 | **9.25** | 14.75 | **4.00** |
| Prioridad | P1, P3, P4, P2 | **7.75** | 13.25 | 7.75 |

**¿Qué nos dice la tabla?** SJF logra la menor espera porque atiende primero a los procesos cortos. Round Robin es el que responde más rápido (4.0), ya que todos reciben la CPU pronto, pero en total hace esperar más (9.25) porque los procesos largos se interrumpen varias veces. Prioridad atiende primero a P3, el más importante, y deja a P2 para el final.

![El Task Manager durante Round Robin: P3 está usando la CPU, P2 ya terminó y su espacio de memoria quedó libre](capturas/03b_taskmanager_rr_en_curso.png)

![Diagrama de Gantt de Round Robin generado a partir del motor en C: cada barra es un turno de CPU y las zonas rayadas son esperas](gantt/gantt_rr.svg)

### 6.3 Procesos e hilos reales

Además de la simulación, incluimos dos demostraciones reales. La primera crea un proceso hijo en Linux con las llamadas `fork` y `exec` y espera a que termine para que no quede “zombi”, es decir, terminado pero sin recoger. La segunda lanza dos **hilos**, que son tareas dentro de un mismo proceso que comparten su memoria.

### 6.4 Cuando los procesos también usan dispositivos

En la realidad, un proceso alterna entre usar la CPU y esperar a un dispositivo, como el disco o el teclado. Mientras espera queda **bloqueado** y deja la CPU libre; cuando el dispositivo termina, avisa con una **interrupción** y el proceso vuelve a la fila. Con esto en mente medimos cómo cambia el comportamiento de Round Robin según la duración del turno, con tres tipos de carga de 10 procesos cada una.

![Tiempo de respuesta promedio según la duración del turno (quantum), para tres tipos de carga](benchmarks/respuesta_vs_quantum.svg)

| Tipo de carga | Turno 1: respuesta / cambios | Turno 4: respuesta / cambios | Turno 16: respuesta / cambios | Uso de CPU |
|---|---:|---:|---:|---:|
| Mucha E/S | 1.8 / 112 | 4.5 / 51 | 4.5 / 51 | 82–84 % |
| Mixta | 2.9 / 170 | 11.6 / 57 | 16.6 / 36 | 95–98 % |
| Mucha CPU | 3.6 / 157 | 15.8 / 45 | 42.8 / 14 | 100 % |

**Lo que aprendimos.** Con turnos cortos el sistema responde rápido, pero cambia de proceso muchas veces, y cada cambio tiene un costo. Si cada cambio cuesta medio tick, el turno de 1 termina entre 16 % y 30 % menos trabajo que el turno de 16. Con turnos largos ocurre lo contrario: hay pocos cambios, pero la respuesta empeora hasta 12 veces. Cuando los procesos esperan mucho a los dispositivos, la CPU queda ociosa sin importar el turno. La recomendación práctica es usar un turno un poco mayor que el uso típico de CPU de cada proceso.

## 7. M2 · Sincronización

### 7.1 La idea

Cuando dos tareas usan los mismos datos al mismo tiempo, el resultado puede depender de cuál llegó primero. A eso se le llama **condición de carrera**. La parte del código que toca los datos compartidos se llama **sección crítica** y solo debe usarla una tarea a la vez.

Para ordenar el acceso se usa un **semáforo**: un contador con dos operaciones. *Esperar* resta uno o detiene a la tarea si el contador está en cero; *señalar* suma uno y despierta a quien esperaba. Un **mutex** es un semáforo que solo vale 0 o 1, como la llave de un baño.

Un **interbloqueo** (*deadlock*) ocurre cuando un grupo de tareas se queda esperando para siempre porque cada una retiene algo que otra necesita. Solo puede pasar si se cumplen a la vez cuatro condiciones, llamadas condiciones de Coffman: uso exclusivo del recurso, retener mientras se espera, nadie quita recursos a la fuerza y una espera en círculo. Basta romper una para evitarlo.

### 7.2 Los cinco filósofos

Cinco filósofos se sientan alrededor de una mesa con un tenedor entre cada par. Para comer necesitan los dos tenedores que tienen al lado. Si todos toman al mismo tiempo el de la izquierda, todos se quedan esperando el de la derecha: es un interbloqueo. YacheOS lo reproduce, lo detecta con un **grafo de asignación de recursos** (un dibujo de quién tiene qué y quién espera qué) y muestra una alerta.

![Modo de interbloqueo: los cinco filósofos esperan un tenedor y aparece la alerta de espera circular](capturas/04_filosofos_deadlock.png)

**La solución.** En el modo preventivo, uno de los filósofos toma los tenedores en el orden contrario al de los demás. Así ya no se puede formar el círculo de espera y la mesa siempre avanza. Lo comprobamos en 10 000 rondas sin un solo bloqueo.

### 7.3 Productor y consumidor

Un productor deja elementos en una bandeja de 5 espacios y un consumidor los retira. Tres semáforos ordenan el trabajo: `mutex` (vale 1) asegura que solo uno toque la bandeja; `vacíos` (vale 5) cuenta los espacios libres; y `llenos` (vale 0) cuenta los elementos disponibles. Si la bandeja está llena, el productor espera en lugar de sobrescribir; si está vacía, el consumidor espera en lugar de leer basura.

![Productor-consumidor: los tres semáforos, la bandeja con 2 elementos y el registro de eventos](capturas/05_productor_consumidor.png)

En las pruebas, 20 elementos producidos fueron exactamente 20 consumidos, sin pérdidas ni duplicados. En la interfaz intentamos producir 7 elementos en una bandeja de 5: los 2 que sobraban esperaron y luego se cancelaron ordenadamente, y los semáforos volvieron a sus valores iniciales.

### 7.4 Resumen de lo construido

| Pieza | Qué hace | Cómo la comprobamos |
|---|---|---|
| Semáforo | Cuenta permisos; una espera se puede cancelar sin perder la cuenta | Pruebas con muchas tareas a la vez |
| Productor-consumidor | Bandeja de 5 con tres semáforos | 20 producidos = 20 consumidos |
| Filósofos | Modo con interbloqueo y modo preventivo | 10 000 rondas sin bloqueo en el modo preventivo |
| Detector de interbloqueos | Busca círculos de espera en el grafo de recursos | Identifica exactamente quiénes forman el círculo |
| Análisis de concurrencia | Cuenta bloqueos, reanudaciones y cancelaciones | Pruebas de estrés: ninguna tarea queda colgada al reiniciar |
| Editor compartido | Varios pueden leer a la vez; quien escribe va solo | Nadie lee nunca un archivo a medio guardar |

## 8. M3 · Gestión de memoria

### 8.1 Repartir la memoria en bloques seguidos

Si cada proceso necesita un bloque **contiguo** (seguido) de memoria, con el tiempo quedan huecos sueltos entre procesos. Puede haber memoria libre suficiente en total y aun así no poder atender un pedido porque ningún hueco es lo bastante grande. Esto se llama **fragmentación externa**. En nuestra prueba quedan 6 unidades libres repartidas en huecos de 2, y un pedido de 3 se rechaza. El Task Manager lo muestra: cuando P2 terminó, dejó un hueco de 64 KB entre P1 y P3.

### 8.2 Paginación

La **paginación** evita ese problema. Divide la memoria del proceso en **páginas** de igual tamaño y la memoria física en **marcos** del mismo tamaño, como casilleros numerados. Una tabla indica en qué marco está cada página, así que las páginas no necesitan estar juntas. Para traducir una dirección, la **MMU** (la parte del hardware que traduce direcciones) separa el número de página del **desplazamiento**, que es la posición dentro de la página.

![Traducción de la dirección virtual 10000 con páginas de 4096 bytes](diagramas/paginacion.svg)

### 8.3 Segmentación

La **segmentación** divide el programa en partes con significado propio (código, datos y pila). Cada parte tiene una **base**, que es dónde empieza, y un **límite**, que es su tamaño. Si un programa intenta leer fuera del límite, el sistema lo detiene con una excepción (en Linux, el famoso “segmentation fault”).

| Segmento | Base | Límite | Direcciones permitidas |
|---|---:|---:|---|
| 0 · Código | 1000 | 400 | 1000 a 1399 |
| 1 · Datos | 5200 | 800 | 5200 a 5999 |
| 2 · Pila | 9000 | 300 | 9000 a 9299 |

Pedir la posición 300 del segmento de datos da 5200 + 300 = **5500**. Pedir la posición 900 se rechaza, porque el segmento solo mide 800.

### 8.4 Reemplazo de páginas

Cuando la memoria está llena y se necesita una página que no está, ocurre un **fallo de página** y hay que sacar alguna. Comparamos tres criterios. **FIFO** saca la que entró primero. **LRU** saca la que lleva más tiempo sin usarse. **Óptimo** saca la que se usará más tarde; como requiere conocer el futuro, solo sirve como referencia ideal. Con la secuencia `1,2,3,4,1,2,5,1,2,3,4,5`:

| Marcos disponibles | FIFO | LRU | Óptimo |
|---:|---:|---:|---:|
| 3 | 9 fallos | 10 fallos | 7 fallos |
| 4 | **10 fallos** | 8 fallos | 6 fallos |

Lo curioso es que FIFO comete **más** fallos con **más** memoria. Esto se conoce como **anomalía de Belady**. LRU y Óptimo nunca empeoran al tener más memoria, así que no la presentan.

![Panel de memoria de YacheOS: traducción 10000 → 30480, acceso prohibido al segmento 1 y comparación de reemplazo con 3 marcos](capturas/06_mmu_reemplazo.png)

## 9. M4 · Entrada/salida y archivos

### 9.1 Un disco simulado con inodos

YacheOS tiene su propio disco simulado (VFS, sistema de archivos virtual) de 256 bloques de 1 KB. Cada archivo tiene una ficha llamada **inodo**, que guarda su dueño, sus permisos, su tamaño y dónde están sus bloques. Un **mapa de bits** lleva la cuenta de qué bloques están ocupados.

![Cómo un inodo encuentra los bloques de un archivo](diagramas/inodo.svg)

Desde la terminal se pueden crear carpetas y archivos, listarlos, leerlos y borrarlos. El Bloc de Notas guarda en el mismo disco, así que lo que se escribe en el editor se puede leer después con `cat` en la terminal.

![Terminal: se crea la carpeta docs, se escribe nota.txt, se lista con sus permisos y se lee](capturas/02_terminal_vfs.png)

![Bloc de Notas: el archivo se guardó en el disco simulado y se volvió a abrir](capturas/07_editor.png)

Comprobamos que un archivo de 64 KB se guarda y se lee idéntico, byte por byte; que al borrar se recuperan todos los bloques; que un archivo de 64 KB más 1 byte se rechaza sin dañar nada; y que un disco lleno avisa del problema y sigue funcionando.

### 9.2 Tres formas de ubicar un archivo en el disco

Comparamos las tres formas clásicas de asignar bloques. En la **contigua**, el archivo ocupa bloques seguidos. En la **enlazada**, cada bloque guarda la dirección del siguiente, como una cadena. En la **indexada**, un bloque índice guarda la lista de todos los bloques del archivo. Hicimos la misma prueba con las tres:

![Estado del disco con cada método después de borrar B y D e intentar guardar F](diagramas/asignacion_bloques.svg)

| Criterio | Contigua | Enlazada | Indexada |
|---|---|---|---|
| ¿Cabe F (6 bloques)? | **No**: hay 11 bloques libres, pero el tramo más largo es de 5 | Sí | Sí |
| Fragmentación externa | 0.545 | 0 | 0 |
| Información extra | Solo inicio y largo | 2 bytes por bloque | 1 bloque índice por archivo |
| Lecturas para llegar al último byte | 1 | 6 | 2 |

La contigua es la más rápida de leer, pero se desperdicia por los huecos. La enlazada aprovecha todo el espacio, pero para llegar al final hay que recorrer la cadena completa. La indexada combina lo mejor de ambas a cambio de un bloque extra, y por eso es la que usa el disco de YacheOS.

### 9.3 Cómo se comunica la CPU con los dispositivos

| Forma | Qué hace la CPU | Ventaja | Desventaja |
|---|---|---|---|
| Sondeo (*polling*) | Pregunta una y otra vez si el dispositivo terminó | Muy simple | Gasta CPU esperando |
| Interrupciones | Hace otra cosa y el dispositivo le avisa al terminar | Aprovecha la CPU | Cada aviso tiene un pequeño costo |
| DMA | Un controlador copia los datos a memoria sin la CPU | Ideal para transferir mucho | Necesita hardware adicional |

Además, el *buffering* (usar una zona intermedia) permite que dos partes trabajen a distinta velocidad, y el *spooling* pone en fila los trabajos para un dispositivo que no se puede compartir, como una impresora.

## 10. M5 · Seguridad y virtualización

### 10.1 Permisos

Cada archivo del disco simulado tiene dueño y permisos, que se ven con `ls -l`. Por ejemplo, `0644` significa que el dueño puede leer y escribir, y los demás solo leer. Las contraseñas nunca deben guardarse tal cual, sino transformadas con una función especial (*hash*) lenta y con un valor aleatorio añadido, para que no se puedan descubrir aunque alguien robe el archivo.

### 10.2 Cifrado

**Cifrar** es transformar un archivo para que solo pueda leerlo quien tenga la clave. Probamos las dos familias principales con un archivo de prueba de 60 bytes:

![Cifrado simétrico (una clave) y asimétrico (par de claves)](diagramas/cifrado.svg)

| | AES-256-GCM (simétrico) | RSA-2048 (asimétrico) |
|---|---|---|
| Claves | Una sola clave que comparten ambas partes | Una pública para cifrar y una privada para descifrar |
| Tamaño máximo | Todo el archivo (hasta 64 KB) | 190 bytes por mensaje |
| Si algo falla | Rechaza una clave equivocada o un archivo alterado | Rechaza una clave privada que no corresponde |
| Resultado | Se recuperaron exactamente los 60 bytes | Se recuperaron exactamente los 60 bytes |

### 10.3 Máquinas virtuales y contenedores

| | Máquina virtual | Contenedor |
|---|---|---|
| Qué imita | Una computadora completa, con su propio sistema operativo | Solo un espacio aislado que comparte el sistema operativo de la computadora |
| Aislamiento | Muy fuerte | Menor |
| Tamaño y arranque | Gigabytes; tarda segundos o minutos | Megabytes; tarda milisegundos o segundos |
| Ejemplos | Hyper-V, VirtualBox | Docker, Podman |

YacheOS no es ninguna de las dos: es un programa normal que simula el comportamiento de un sistema operativo. Sin embargo, cuando se ejecuta en WSL2 (Linux dentro de Windows), sí corre dentro de una máquina virtual ligera, un ejemplo real de virtualización.

## 11. M6 · Sistemas distribuidos

Un sistema distribuido está formado por varias computadoras, llamadas **nodos**, que trabajan juntas sin compartir memoria: solo se comunican enviándose mensajes. El problema es que, si un nodo no responde, el otro no puede saber si está lento o si se cayó. Por eso toda espera necesita un **tiempo límite** (*timeout*).

Definimos un caso con dos nodos en la misma computadora. A envía un saludo, B responde indicando a qué mensaje contesta, y luego B se detiene: el siguiente mensaje de A no tiene respuesta y, a los 2 segundos, A debe informar `TIMEOUT` y seguir funcionando.

![Intercambio de mensajes entre dos nodos y el caso de falla](diagramas/mensajes.svg)

Los dos nodos están hechos en Go. Cada uno tiene su propio *socket* TCP (la "puerta" por la que un programa recibe mensajes de la red) y pueden ejecutarse como **dos procesos separados** del sistema operativo con `go run ./cmd/node demo`. Los mensajes viajan como texto JSON. Para que B "se detenga", deja de contestar pero sigue con su puerta abierta, igual que una computadora colgada: A no recibe un rechazo inmediato, sino silencio, y a los 2000 ms informa `TIMEOUT` y sigue funcionando.

Como cada nodo tiene su propio reloj, no se puede ordenar el registro por la hora. Usamos un **reloj de Lamport**: un contador que viaja dentro de cada mensaje y que el receptor adelanta al recibirlo. Así, si un evento causó otro, siempre tiene un número menor, y el registro de los dos nodos se puede unir en el orden correcto.

Para revisar el resultado escribimos un validador que comprueba que cada mensaje recibido se haya enviado antes y llegue sin cambios, que no se repitan identificadores, que cada respuesta corresponda a un pedido y que el caso de falla termine en `TIMEOUT`. Las pruebas ejecutan los nodos reales y pasan su registro por este validador. En el escritorio, el comando `nodes` de la terminal ejecuta el caso y muestra cada mensaje junto con el veredicto del validador.

![El comando nodes: A y B intercambian mensajes, B deja de responder y A informa TIMEOUT](capturas/08_nodos_m6.png)

## 12. Cómo comprobamos que funciona

### 12.1 La idea del oráculo

Para cada motor escribimos, por separado y a partir de la teoría del libro, una segunda versión del mismo cálculo en Python: el **oráculo**. Las pruebas ejecutan el motor y el oráculo con la misma entrada y comparan cada número. Si difieren aunque sea en una unidad de tiempo, la prueba falla y muestra la primera diferencia.

![Cómo funciona una prueba con oráculo](diagramas/oraculo.svg)

| Conjunto de pruebas | Qué revisa | Resultado |
|---|---|---:|
| Pruebas en C | Filas de procesos, memoria, disco simulado, E/S y reemplazo | 4 conjuntos aprobados |
| Pruebas de estrés en C | 50 procesos, memoria casi llena (99.6 %), 1000 traducciones | 4 de 4 aprobados |
| Pruebas en Python | Oráculos, gráficos, experimento del quantum, cifrado y los nodos reales de M6 | 185 aprobadas |
| Pruebas en Go | Servidor, Task Manager, terminal, editor, sincronización y nodos de M6 | 58 aprobadas (1 se omite en Windows) |
| GitHub Actions | Todo lo anterior en Linux, más búsqueda de fugas de memoria y de errores de concurrencia | Se ejecuta en cada cambio |

### 12.2 Errores que encontramos a tiempo

- **Round Robin:** un proceso que llegaba justo al terminar un turno quedaba detrás del proceso interrumpido, cuando debía ir delante. Se corrigió.
- **Prioridad con envejecimiento:** la espera acumulada no se reiniciaba al usar la CPU. Se corrigió.
- **Datos inválidos:** el motor aceptaba números de proceso repetidos o negativos. Ahora los rechaza con un mensaje claro.
- **Sincronización:** al reiniciar el productor-consumidor podían quedar tareas esperando para siempre. Ahora se cancelan ordenadamente.
- **Repositorio:** había archivos compilados guardados por error. Se retiraron.

## 13. Estado del proyecto

| Módulo | Terminado y comprobado | Falta integrar |
|---|---|---|
| M1 Procesos | Cuatro algoritmos (y variantes con interrupción y envejecimiento), E/S, procesos e hilos reales, Gantt, experimento del quantum | — |
| M2 Sincronización | Semáforos, productor-consumidor, filósofos, detector de interbloqueos | — |
| M3 Memoria | Asignación contigua, paginación, segmentación, FIFO, LRU y Óptimo | — |
| M4 Archivos | Disco con inodos, terminal, editor, comparación de métodos de asignación | Elegir el método de asignación desde el disco en C, fila de impresión, simulación de sondeo y DMA |
| M5 Seguridad | Cifrado AES y RSA, comparación de virtualización, permisos en los archivos | Usuarios, inicio de sesión y cifrado desde la interfaz |
| M6 Distribuidos | Dos nodos con TCP y reloj de Lamport, aviso de `TIMEOUT`, validador y comando `nodes` | — |

## 14. Conclusiones

1. Los módulos de procesos, sincronización y memoria están completos y funcionan dentro del escritorio web. Los resultados de las prácticas (5.75, 5.25, 9.25 y 7.75; 30480; 5500 y el acceso rechazado; la anomalía de Belady) se reproducen exactamente.
2. El disco simulado, la terminal y el editor trabajan sobre los mismos archivos y pasaron todas las pruebas sin perder bloques.
3. El experimento del quantum mostró con números algo que en papel es difícil de ver: un turno corto mejora la respuesta, pero aumenta el costo de cambiar de proceso.
4. Escribir un oráculo independiente fue la mejor decisión de calidad del proyecto, porque encontró errores pequeños antes de que llegaran a la interfaz.
5. En sistemas distribuidos comprobamos que un nodo caído no siempre rechaza la conexión: a veces solo calla. Por eso el tiempo límite es indispensable, y el reloj de Lamport permitió ordenar lo que pasó en dos procesos sin un reloj común.
6. Separar la interfaz, el servidor y los motores permitió que los cuatro integrantes trabajaran en paralelo sin bloquearse entre sí.

## 15. Recomendaciones y trabajo futuro

- Completar en la interfaz lo pendiente de M4: elegir el método de asignación, la fila de impresión y la comparación de sondeo, interrupciones y DMA.
- Agregar usuarios con contraseña protegida y permisos aplicados en la terminal y el editor.
- Permitir cifrar archivos del disco simulado desde la interfaz.
- Extender M6 a más de dos nodos y a computadoras distintas, con reintentos cuando un mensaje no recibe respuesta.
- Añadir un modo de ejercicios en el que el estudiante prediga el resultado antes de ejecutarlo.

## Referencias

- Silberschatz, A., Galvin, P. B. y Gagne, G. (2018). *Operating System Concepts* (10.ª ed.). Wiley.
- Tanenbaum, A. S. y Bos, H. (2023). *Modern Operating Systems* (5.ª ed.). Pearson.
- Popek, G. J. y Goldberg, R. P. (1974). Formal requirements for virtualizable third generation architectures. *Communications of the ACM*, 17(7), 412–421.
- Python Cryptographic Authority. *cryptography*: documentación de AES-GCM, RSA-OAEP y Scrypt.
- Repositorio del proyecto: https://github.com/santiago2706/YaCheOS

## Anexo A. Glosario

| Término | Significado sencillo |
|---|---|
| Proceso | Un programa que se está ejecutando |
| PCB | Ficha con los datos de un proceso: número, estado, tiempo de CPU y memoria |
| Planificador | Parte del sistema que decide qué proceso usa la CPU |
| Quantum | Duración del turno de CPU en Round Robin |
| Cambio de contexto | Guardar el estado de un proceso y cargar el de otro; cuesta un poco de tiempo |
| Interrupción | Aviso de un dispositivo a la CPU de que terminó un trabajo |
| E/S | Entrada/salida: comunicación con disco, teclado, pantalla, red, etc. |
| Hilo | Tarea dentro de un proceso que comparte su memoria |
| Condición de carrera | Error en el que el resultado depende de qué tarea llegó primero |
| Sección crítica | Parte del código que solo una tarea debe ejecutar a la vez |
| Semáforo / mutex | Contador que ordena el acceso a un recurso; el mutex solo vale 0 o 1 |
| Interbloqueo (*deadlock*) | Tareas que se esperan entre sí para siempre |
| MMU | Parte del hardware que traduce direcciones de memoria |
| Página / marco | Trozos del mismo tamaño en que se dividen el programa y la memoria física |
| Fallo de página | Se necesita una página que no está en memoria |
| Fragmentación externa | Hay memoria libre, pero repartida en huecos demasiado pequeños |
| Inodo | Ficha de un archivo con su dueño, permisos, tamaño y ubicación de sus bloques |
| VFS | Sistema de archivos virtual: el disco simulado de YacheOS |
| Cifrado | Transformar datos para que solo los lea quien tenga la clave |
| Nodo | Cada computadora de un sistema distribuido |
| Socket TCP | Punto de conexión por el que un programa envía y recibe datos por la red |
| Reloj de Lamport | Contador que viaja en los mensajes y permite ordenar eventos de varias computadoras sin un reloj común |
| Timeout | Tiempo máximo de espera antes de dar algo por fallido |
| Oráculo | Segunda versión independiente de un cálculo, usada para comprobar el resultado |
| JSON | Formato de texto ordenado para intercambiar datos entre programas |
| Rama, commit, pull request | Copia de trabajo, cambio guardado y solicitud de revisión en Git |

## Anexo B. Cómo ejecutar YacheOS

**Requisitos:** Go 1.21 o superior, un compilador de C (GCC, o MinGW en Windows), Python 3.11 o superior y un navegador.

```powershell
git clone https://github.com/santiago2706/YaCheOS.git
cd YaCheOS
make -C src/core_c                        # en Windows: mingw32-make -C src/core_c
go run ./cmd/server                       # luego abrir http://localhost:8080
```

**Para ver los dos nodos de M6 como procesos separados:** `go run ./cmd/node demo`

**Para ejecutar todas las pruebas:**

```powershell
make -C src/core_c test
python -m pip install -r tests_python/requirements.txt
python -m pytest -q tests_python
go test -count=1 ./...
```

## Anexo C. Comandos de la terminal

| Comando | Qué hace |
|---|---|
| `help` | Muestra todos los comandos |
| `ps` | Lista los procesos de la simulación |
| `run <algoritmo> [archivo] [turno]` | Ejecuta la planificación (FCFS, SJF, RR o PRIORIDAD) |
| `kill <PID>` | Termina un proceso y libera su memoria |
| `mmu <dirección>` | Traduce una dirección por paginación |
| `seg <segmento> <posición>` | Traduce por segmentación y detecta accesos prohibidos |
| `replace [marcos]` | Compara FIFO, LRU y Óptimo |
| `sync status`, `sync step`, `sync deadlock`, `sync preventive` | Controla la simulación de sincronización |
| `nodes` | Ejecuta los dos nodos de M6 y muestra sus mensajes y el `TIMEOUT` |
| `open tasks`, `open sync`, `open about` | Abre una ventana del escritorio |
| `ls [-l]`, `mkdir`, `cd`, `pwd` | Recorre y crea carpetas en el disco simulado |
| `cat`, `write <archivo> <texto>`, `rm` | Lee, escribe y borra archivos |
| `uname -a`, `date`, `echo` | Utilidades del sistema simulado |

## Anexo D. Servicios del servidor

| Dirección | Para qué sirve |
|---|---|
| `/api/v1/simulation` | Estado de la simulación de procesos |
| `/api/v1/cpu/schedule` | Ejecuta la planificación en el motor C |
| `/api/v1/process/demo`, `/api/v1/thread/demo` | Demostraciones de procesos e hilos reales |
| `/api/v1/memory/map`, `/translate`, `/replace` | Mapa de memoria, traducción y reemplazo de páginas |
| `/api/v1/sync/status`, `/api/v1/sync/step` | Estado y avance de filósofos y productor-consumidor |
| `/api/v1/vfs/...` | Operaciones del disco simulado y del Bloc de Notas |
| `/api/v1/distributed/demo` | Ejecuta los dos nodos de M6 y valida su registro de mensajes |
