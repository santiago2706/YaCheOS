# Arquitectura de concurrencia e integración

## Componentes y garantías

- `CountingSemaphore` protege permisos bajo un mutex y despierta a los
  solicitantes mediante un canal de notificación. `WaitContext` permite
  cancelar una espera sin dejar permisos o goroutines pendientes.
- `BoundedBuffer` aplica el orden `empty -> mutex -> insertar -> full` al
  producir y `full -> mutex -> retirar -> empty` al consumir. Las secciones
  críticas protegen el buffer; `eventsMu` protege el registro de eventos.
- `StopPending` cancela el contexto del buffer. Los productores y consumidores
  bloqueados terminan independientemente de cuántos haya; no se liberan
  permisos artificiales.
- `DiningPhilosophers` protege estados y tenedores con un mutex. El detector
  RAG toma una instantánea protegida para buscar ciclos. En modo preventivo,
  la adquisición asimétrica evita la espera circular.
- El servidor toma las referencias de simulación bajo `CoreHandlers.mu`; los
  manejadores obtienen una instantánea y devuelven eventos JSON. VFS/editor
  comparten la imagen C: `vfsMu` serializa su E/S y `ConcurrentVFS` copia los
  bytes al cruzar el contrato.

Una espera observada no prueba starvation por sí sola. La API informa bloqueos,
reanudaciones, cancelaciones y esperas todavía pendientes; la prueba de estrés
comprueba terminación con plazo, integridad de datos y estado final de los
semáforos. El análisis RAG es la comprobación específica de deadlock para los
filósofos.

## Contrato JSON de sincronización

`GET /api/v1/sync/status` devuelve `philosophers` y `prod_cons`. El último
incluye el estado, los eventos y su resumen:

```json
{
  "prod_cons": {
    "capacity": 5,
    "buffer_len": 0,
    "items": [],
    "semaphores": {"mutex": 1, "vacios": 5, "llenos": 0},
    "events": [
      {
        "timestamp": 0,
        "actor": "Consumidor-1",
        "action": "BLOCKED",
        "buffer_len": 0,
        "details": "Buffer vacío. Consumidor bloqueado esperando datos."
      }
    ],
    "analysis": {
      "block_events": 1,
      "resumed_events": 0,
      "cancelled_events": 0,
      "max_buffer_len": 0,
      "pending_waiters": [{"actor": "Consumidor-1", "count": 1}]
    }
  }
}
```

Acciones de evento: `BLOCKED`, `BLOCKED_MUTEX`, `RESUMED`,
`RESUMED_MUTEX`, `CANCELLED`, `PRODUCED` y `CONSUMED`. Los pasos HTTP de
producir/consumir tienen un plazo de 25 ms; al expirar, registran la cancelación
y no dejan una goroutine retenida.

La interfaz del VFS mantiene sus contratos de E/S JSON: por ejemplo,
`POST /api/v1/vfs/editor/save` acepta `{"path":"/nota.txt","content":"hola"}`
y responde con `ok`, `path` y `bytes_written`; `editor/open` responde con
`ok`, `path` y `content`. La E/S se realiza contra el motor VFS C, no contra
datos de demostración paralelos.

## Casos de demostración

1. **Bloqueo y cancelación:** consultar `sync/status`, solicitar
   `/api/v1/sync/step?action=consume` con el buffer vacío y consultar de nuevo.
   Ver `BLOCKED`, `CANCELLED` y `pending_waiters: []`.
2. **Flujo productor-consumidor:** repetir el paso con `action=produce` y luego
   consultar el estado. Ver el evento `PRODUCED`, el elemento del buffer y los
   contadores coherentes.
3. **Prevención de deadlock:** usar
   `/api/v1/sync/step?actor=philosopher&mode=preventiva` y revisar `deadlock`,
   `cycle` y `eat_count` en la respuesta.
4. **E/S conectada:** usar `editor/save` y `editor/open` para escribir y leer
   una nota en la imagen VFS compartida con C.

## Guion técnico para la sustentación

> Una goroutine es una unidad concurrente ligera; no implica que dos tareas
> ejecuten simultáneamente en distintos núcleos. El mutex brinda exclusión
> mutua y protege el estado compartido. El semáforo contador limita recursos:
> los permisos vacíos y llenos coordinan productor y consumidor, mientras el
> mutex protege la sección crítica. Los canales notifican cambios y permiten
> cancelar esperas con contexto. Un deadlock requiere espera circular; el
> detector RAG la busca entre procesos y recursos. Starvation es espera
> indefinida aunque otros progresen, por lo que se evalúa con cargas repetidas
> y límites de tiempo, sin afirmar una garantía de equidad que el semáforo no
> promete. El servidor serializa los cambios de VFS y publica los eventos y
> resultados como JSON para la interfaz.

## Verificación

```powershell
go test -count=1 ./src/sync_go ./cmd/server
go test -race -count=1 ./...
```

La suite de estrés sincroniza 32 productores y 32 consumidores procesando
4.800 elementos, prueba la cancelación de 64 esperas simultáneas y carga los
endpoints HTTP con solicitudes concurrentes. Debe conservar cada elemento
exactamente una vez, respetar la capacidad, dejar los permisos en su estado
inicial y no informar esperas pendientes al terminar.

Resultado ejecutado: `go test -race -count=1 ./src/sync_go` y las pruebas
concurrentes de sincronización/VFS en `cmd/server` pasan. `go test -count=1
./...` aún falla en la prueba preexistente `TestCPUScheduleFailingCBinaryReturns400`:
su fixture usa `#!/bin/sh`, no ejecutable en Windows, por lo que no recibe el
stderr ni el código de salida 3 esperados. No está relacionado con estos cambios.
