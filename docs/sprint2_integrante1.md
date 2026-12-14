# Sprint 2 — Integrante 1 (T1.4 – T1.6)

Verificación del cierre del Sprint 2 sobre la rama `feat/sprint2-web-taskmanager`.
La implementación base de estas tareas está en el commit `2bbbe14`
(*feat(web): implementar endpoints de integracion, task manager y consola cli*),
complementada después por la integración del motor C en `80850b3` y los ajustes
de interfaz en `a60266a`.

> Fecha de la verificación: 13/12/2026
> Requisito previo: `make -C src/core_c all` (si faltan los binarios,
> `/api/v1/simulation` responde 503 y los endpoints C responden 400 con un
> mensaje que indica ejecutar `make`).

## T1.4 — Endpoints API en Go e invocación del motor C

| Criterio del DoD | Resultado |
|---|---|
| `POST /api/v1/cpu/schedule` con 15 procesos | **HTTP 200**, 15 procesos planificados |
| Latencia con 15 procesos | **2 ms** reportados por el servidor; **3.5–4.1 ms** de extremo a extremo (límite: 200 ms) |
| Fallo del binario C | **HTTP 400** con `error`, `exit_code` y `details` (stderr del motor); el servidor sigue respondiendo |
| Binario C ausente | **HTTP 400** con mensaje accionable (`ejecute 'make' en src/core_c`) |
| Motor C inválido / trap | **HTTP 400**, sin *panic* (recuperación con `defer recover`) |

Pruebas automáticas añadidas en `cmd/server/sprint2_integrante1_test.go`:

- `TestCPUSchedule15ProcessesUnder200ms`
- `TestCPUScheduleFailingCBinaryReturns400`
- `TestCPUScheduleMissingCBinaryReturns400`

Reproducción manual:

```bash
curl -s -o /dev/null -w '%{http_code} %{time_total}s\n' \
  -X POST -H 'Content-Type: application/json' \
  --data @lote15.json http://localhost:8080/api/v1/cpu/schedule
```

## T1.5 — Ventana del Administrador de Tareas

| Criterio del DoD | Resultado |
|---|---|
| Tabla en vivo (PID, nombre, estado, CPU restante, RAM) | Se actualiza en cada tick; verificado con `Paso` (`tick=1`) |
| Mapa gráfico de memoria | Bloques ocupados/libres con dirección y tamaño |
| `kill <PID>` | El proceso pasa a `TERMINATED` y la RAM libre sube de **448 KB a 576 KB** |
| Ordenar columnas al hacer clic | 9 columnas ordenables; primer clic ascendente, segundo descendente |
| Accesibilidad del ordenamiento | `tabindex=0`, `role=button`, Enter/Espacio, `aria-sort` e icono ▲/▼ |
| Persistencia del orden | El orden elegido se conserva tras avanzar un tick |

Mejora añadida en esta rama (`web/js/app.js`, `web/css/desktop.css`):
indicador visual de dirección, `aria-sort` y activación por teclado, en línea
con la accesibilidad de iconos del Sprint 1.

## T1.6 — Integración final de la versión beta

| Criterio del DoD | Resultado |
|---|---|
| Ventana de Sincronización integrada en el escritorio | `win-sync` abre desde el icono y la terminal (`open sync`) |
| Filósofos adquieren y liberan recursos | Modo preventivo: **10 platos consumidos** tras 12 pasos, sin deadlock |
| Detector de deadlock | Modo demostrativo muestra la alerta RAG y bloquea a los 5 filósofos |
| Navegación completa | Terminal + Task Manager + Sincronización + Acerca de abren y se enfocan |
| Etiqueta `v0.5.0-beta` | Ya existe en `main` (`d76f1e9`, creada el 19/10) |

### Guion de demo de 5 minutos (verificado por partes)

1. **0:00–0:45** — Abrir Terminal y ejecutar `uname`, `ps`.
   *Evidencia:* `YaKcheOS v0.5.0-beta` y 4 procesos del PCB con estado/CPU/RAM.
2. **0:45–1:45** — Abrir Task Manager, iniciar la simulación FCFS y avanzar con
   `Paso`; ordenar por *Restante* y por *Nombre*.
3. **1:45–2:30** — Terminar un proceso con `Kill`; comprobar el cambio a
   `TERMINATED` y el aumento de memoria libre.
4. **2:30–3:15** — En Terminal, `mmu 10000` (→ **30480**) y `seg 1 900`
   (→ `EXCEPTION_SEGMENTATION_FAULT`), mostrando integración con el motor C.
5. **3:15–4:15** — Abrir Sincronización, modo *Preventiva*, avanzar varios pasos
   y ver los filósofos comer; cambiar a *Deadlock* para ver la alerta RAG.
6. **4:15–5:00** — `sync` en la terminal, volver al escritorio y cerrar ventanas.

## Suite ejecutada

```bash
go test -count=1 ./...          # OK
make -C src/core_c test         # OK
pytest                          # 72 passed
gofmt -l cmd/server             # sin salida
node --check web/js/app.js      # OK
```
