# Sprint 1 — integración Go/C del VFS y Bloc de Notas

## Contrato de comunicación

El motor C conserva la propiedad del sistema de archivos. Go no mantiene una
copia paralela: `vfs_cli` recibe la ruta de la imagen de sesión, ejecuta la
operación y devuelve JSON. Para escrituras del editor, Go entrega un archivo
temporal mediante `--file`; esto evita límites de tamaño de línea de comandos
y conserva el texto UTF-8. El CLI guarda la imagen antes de responder éxito.

La interfaz del paquete `src/sync_go` es `VFSFileStore`:

```go
type VFSFileStore interface {
    ReadFile(path string) ([]byte, error)
    WriteFile(path string, content []byte) error
}
```

`ConcurrentVFS` permite lectores paralelos y excluye las escrituras hasta que
terminan las lecturas activas. Una lectura observa el archivo completo anterior
o el archivo completo nuevo, nunca una escritura parcial. El adaptador HTTP del
servidor comparte además `CoreHandlers.vfsMu` con los comandos existentes, por
lo que `cat`, `write`, `rm` y el Bloc de Notas no acceden simultáneamente a la
imagen C. La imagen de `vfs_cli` se reemplaza atómicamente por el motor C.

## API del editor

Las rutas relativas se resuelven desde el `cwd` común del VFS.

| Método | Ruta | Entrada JSON | Respuesta |
|---|---|---|---|
| `POST` | `/api/v1/vfs/editor/open` | `{"path":"/nota.txt"}` | `{"ok":true,"path":"/nota.txt","content":"..."}` |
| `POST` | `/api/v1/vfs/editor/save` | `{"path":"/nota.txt","content":"..."}` | `{"ok":true,"path":"/nota.txt","bytes_written":...}` |

El editor solo abre texto UTF-8; informa explícitamente si se selecciona un
archivo binario o hay un error del motor. El tamaño máximo sigue siendo el
impuesto por el VFS C (64 KiB). Guardar crea o reemplaza el archivo en la misma
imagen que consulta `cat`.

## Comprobación

Desde la raíz del proyecto:

```powershell
go test -count=1 ./src/sync_go ./cmd/server
go test -race -count=1 ./src/sync_go ./cmd/server
```

La prueba del paquete `sync_go` estresa lecturas y escrituras concurrentes y
verifica la integridad del contenido. `TestVFSEditorSavesFilesReadableByCat`
comprueba el recorrido editor → imagen C → `cat` cuando `vfs_cli` está
compilado.
