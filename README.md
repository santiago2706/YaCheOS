# YacheOS — primera mitad funcional

Simulador web de los módulos M1 (procesos, hilos y CPU), M2 (sincronización), M3 (memoria) y del VFS de M4. El alcance y los casos numéricos se definen en [el plan de sprints](plan_de_sprints_yacheos_6_modulos.md). El servidor Go conserva el estado de la simulación; C calcula planificación, asignación y traducción de memoria; Python calcula y audita el reemplazo de páginas.

## Requisitos

Go, Python 3 y GCC. Las dependencias de Python se instalan con `python -m pip install -r tests_python/requirements.txt` (`pytest` y `cryptography`). Para la demostración real de `fork/exec/waitpid` se necesita Linux o Ubuntu en WSL. Los procesos y PID de C son reales únicamente en ese demostrador; los del Task Manager son simulados.

## Compilar los motores C

En Linux o WSL, desde la raíz:

```bash
make -C src/core_c
```

En Windows con GCC, desde PowerShell en la raíz:

```powershell
New-Item -ItemType Directory -Path bin -Force | Out-Null
gcc -std=c11 -Wall -Wextra -Werror -O2 -o bin/scheduler.exe src/core_c/queue.c src/core_c/scheduler_nonpreemptive.c src/core_c/scheduler_preemptive.c src/core_c/scheduler.c
gcc -std=c11 -Wall -Wextra -Werror -O2 -o bin/memory_translate.exe src/core_c/memory_translate.c
gcc -std=c11 -Wall -Wextra -Werror -O2 -DCORE_ENGINE_UNIFIED -o bin/memory_cli.exe src/core_c/queue.c src/core_c/scheduler_nonpreemptive.c src/core_c/scheduler_preemptive.c src/core_c/scheduler.c src/core_c/memory_contigous.c src/core_c/memory_paging.c src/core_c/memory_segmentation.c src/core_c/memory.c
gcc -std=c11 -Wall -Wextra -Werror -O2 -o bin/vfs_cli.exe src/core_c/vfs_cli.c src/core_c/vfs.c
```

Los binarios de `bin/` son locales y están ignorados por Git. Recompílalos después de cambiar las fuentes C. En Linux, `make` también genera `process_demo`.

## Ejecutar

```bash
go run ./cmd/server
```

Abrir [http://localhost:8080](http://localhost:8080). No basta con `go run` en una copia recién clonada: primero se compilan los motores C anteriores.

## Pruebas

```bash
python -m pytest -q tests_python
go test -count=1 ./...
make -C src/core_c test
```

En Windows sin `make`, el test C se puede compilar así:

```powershell
gcc -std=c11 -Wall -Wextra -Werror -O2 -o bin/core_test.exe src/core_c/main_test.c src/core_c/queue.c src/core_c/memory_contigous.c
bin/core_test.exe
```

Para comprobar carreras de Go: `go test -race ./src/sync_go ./cmd/server`. En Windows se necesita un GCC de 64 bits compatible con Go `amd64`; un GCC `mingw32` de 32 bits no sirve para esa prueba.

## Recorrido de demostración

1. En Task Manager, cambiar FCFS/SJF/RR/Prioridad y observar Gantt, bloques de espera, tabla y promedios. Avanzar ticks, terminar P2 y comprobar que el planificador C recalcula la línea de tiempo y que el asignador C libera 64 KB.
2. Ejecutar la demostración de dos hilos. En Linux/WSL, ejecutar también `fork/exec` y observar PID/PPID, recolección con `waitpid` y la diferencia frente al PCB simulado.
3. En Sincronización, ejecutar productor-consumidor y los dos modos de filósofos; comprobar la alerta RAG y el reinicio.
4. En MMU, traducir 10000 a 30480 y verificar segmentación válida y trap. En Reemplazo, comparar FIFO/LRU/Óptimo con el mismo patrón y marcos, abrir la traza por referencia y observar la anomalía de Belady (FIFO: 9 fallos con 3 marcos, 10 con 4).
5. En la terminal, probar el VFS del Sprint 3: `mkdir docs`, `cd docs`, `write nota.txt hola`, `ls -l` y `cat nota.txt`. Abrir Bloc de Notas desde el escritorio o Inicio para crear/editar texto; la nota guardada también aparece en `cat`. Los archivos persisten mientras el servidor siga activo. Detalles: [VFS y editor concurrente](docs/sprint1_vfs_editor.md) y [terminal VFS](docs/sprint3_integrante1.md).

Las entradas de referencia están en `data/` y `tests_python/fixtures/`. Las trazas C, SVG e informe comparativo están en [docs/informe_tecnico_beta.md](docs/informe_tecnico_beta.md).

## Segunda mitad: QA, analítica y dossier

| Tarea | Documento | Reproducir |
|---|---|---|
| S3.5 asignación contigua, enlazada e indexada (oráculo) | [docs/asignacion_archivos.md](docs/asignacion_archivos.md) | `python tests_python/file_allocation.py` |
| S4.4 benchmark del quantum con ráfagas de E/S | [docs/benchmark_es.md](docs/benchmark_es.md) | `python tests_python/io_benchmark.py` |
| S4.7 cifrado AES-GCM y RSA-OAEP | [docs/seguridad_cifrado.md](docs/seguridad_cifrado.md) | `python tests_python/crypto_demo.py demo` |
| S4.8 máquina virtual frente a contenedor | [docs/virtualizacion.md](docs/virtualizacion.md) | — |
| S5.0 validación de trazas entre nodos | [data/distributed_case.json](data/distributed_case.json) | `python tests_python/distributed_trace.py --trace traza.json` |
| S5.3 dossier final y guía de demostración | [docs/dossier_final.pdf](docs/dossier_final.pdf) | `python tests_python/build_dossier.py` (Chrome o Edge) |

Las suites `test_page_replacement_c.py`, `test_vfs_cli.py` y `test_io_benchmark.py` compilan los motores C y los comparan con los oráculos Python (reemplazo, VFS de 64 KB y Round Robin con E/S).

## API principal

- `GET /api/v1/simulation`, `POST /api/v1/simulation`: estado, paso, reinicio y terminación de PID.
- `GET/POST /api/v1/cpu/schedule`: ejecución del planificador C.
- `GET /api/v1/memory/map` y `GET/POST /api/v1/memory/translate`: asignador y traductor C.
- `GET/POST /api/v1/memory/replace`: Python con entrada de referencias y marcos, tabla y trazas.
- `GET /api/v1/sync/status`, `GET/POST /api/v1/sync/step`: sincronización Go.
- `POST /api/v1/vfs/editor/open`, `POST /api/v1/vfs/editor/save`: Bloc de Notas conectado al VFS C.
- `GET /api/v1/thread/demo`, `GET /api/v1/process/demo`: demostradores controlados (el segundo requiere Linux/WSL).
