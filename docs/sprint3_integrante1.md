# Sprint 3 — S3.3: comandos VFS en la terminal web (Integrante 1)

## Objetivo

Habilitar en la terminal del simulador los comandos de gestión de archivos
`ls -l`, `mkdir`, `cd`, `cat` y `rm`, navegando directorios anidados con
persistencia durante la sesión activa.

## Diseño

La terminal no reimplementa el sistema de archivos: consume el motor C de
S3.2 (`src/core_c/vfs_cli.c`, PR #11), que mantiene inodos, mapa de bits y
bloques de 1 KB sobre una imagen de disco virtual.

- El servidor Go crea **una imagen por sesión** en un directorio temporal
  (`yacheos_vfs_*`) y la reutiliza en cada comando.
- El directorio de trabajo (`cwd`) vive en el servidor, por lo que `cd`
  persiste entre peticiones y recargas de la página.
- Las rutas relativas se resuelven contra el `cwd`; `~` y una ruta vacía
  apuntan a `/`. No se permite escapar de la raíz virtual.
- Las operaciones que modifican la imagen se serializan con un mutex para
  evitar carreras entre peticiones concurrentes.
- `vfs_cli` se ejecuta con un tiempo máximo de 5 s. Sus errores (`NOT_FOUND`,
  `EXISTS`, `NOT_EMPTY`, etc.) se devuelven como HTTP 400 con mensaje legible.

## Endpoints

| Método | Ruta | Cuerpo / query | Efecto |
|---|---|---|---|
| `GET` | `/api/v1/vfs/cwd` | — | Devuelve el directorio actual |
| `POST`/`GET` | `/api/v1/vfs/ls` | `{"path": "..."}` o `?path=` | Lista entradas con permisos, dueño, tamaño e inodo |
| `POST` | `/api/v1/vfs/cd` | `{"path": "..."}` | Cambia el `cwd` si el directorio existe |
| `POST` | `/api/v1/vfs/mkdir` | `{"path": "..."}` | Crea un directorio |
| `POST` | `/api/v1/vfs/cat` | `{"path": "..."}` | Lee un archivo (UTF-8 o base64) |
| `POST` | `/api/v1/vfs/write` | `{"path": "...", "content": "..."}` | Crea o sobrescribe un archivo |
| `POST` | `/api/v1/vfs/rm` | `{"path": "..."}` | Elimina un archivo o directorio vacío |

`write` se agregó como apoyo para demostrar `cat`/`rm` antes de que exista el
editor de S3.4; no sustituye al editor del Rol 3.

## Comandos de terminal

| Comando | Ejemplo |
|---|---|
| `ls [-l] [ruta]` | `ls -l /docs` |
| `mkdir <ruta>` | `mkdir docs` |
| `cd <ruta>` | `cd docs/anidado` |
| `pwd` | `pwd` |
| `cat <archivo>` | `cat nota.txt` |
| `write <archivo> <texto>` | `write nota.txt hola VFS` |
| `rm <ruta>` | `rm nota.txt` |

El prompt muestra `~` en la raíz y la ruta absoluta en el resto de
directorios, por ejemplo `yacheos:/docs/anidado$`.

## Evidencia del DoD

Flujo ejecutado en el navegador (localhost:8080) sin errores de consola:

```
yacheos:~$ pwd
/
yacheos:~$ mkdir demo
Directorio creado: /demo
yacheos:~$ cd demo
Directorio actual: /demo
yacheos:~$ mkdir anidado
Directorio creado: /demo/anidado
yacheos:~$ cd anidado
Directorio actual: /demo/anidado
yacheos:/demo/anidado$ write nota.txt hola mundo virtual
18 bytes escritos en /demo/anidado/nota.txt
yacheos:/demo/anidado$ ls -l
Permisos  Dueño  Tamaño  Inodo  Nombre
0644      root   18      2      nota.txt
yacheos:/demo/anidado$ cat ../nota.txt
hola mundo virtual
yacheos:/demo/anidado$ cd ..
yacheos:/demo$ rm anidado/nota.txt
Eliminado: /demo/anidado/nota.txt
yacheos:/demo$ cat anidado/nota.txt
cat: no existe el archivo o directorio
```

Verificación automática:

- `go test -count=1 ./cmd/server` → incluye `TestVFSCommandsNavigateCreateReadAndRemove`
  y `TestVFSRejectsInvalidOperations` (rutas anidadas, persistencia del `cwd`,
  lectura/escritura/borrado y errores 400).
- `go test -count=1 ./...` → OK.
- `make -C src/core_c test` → incluye la prueba del VFS en C (`vfs_test`).
- `pytest` → 72 passed.

## Limitaciones conocidas

- La sesión del VFS es única por proceso del servidor; no hay sesiones
  aisladas por usuario ni autenticación (eso llega en el Sprint 4).
- La imagen se guarda en un directorio temporal y se descarta al reiniciar
  el servidor, tal como permite el plan ("persistencia durante la sesión
  activa").
- El Bloc de Notas conectado al mismo VFS está documentado en
  [Sprint 1 — integración y editor](sprint1_vfs_editor.md).
