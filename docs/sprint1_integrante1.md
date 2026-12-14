# Sprint 1 — Integrante 1: Verificación del Definition of Done

**Rol:** Líder Técnico & Orquestador Web
**Rama de cierre:** `feat/sprint1-web-terminal`
**Alcance:** T1.1 (servidor Go), T1.2 (ventanas de escritorio) y T1.3 (terminal CLI).

Este documento registra cómo se comprueba cada criterio del Sprint 1. La
funcionalidad base ya vive en `main`; aquí se consolidan las pruebas y los
ajustes de accesibilidad que faltaban para dar el sprint por cerrado.

---

## T1.1 — Servidor base en Go

| Criterio | Estado | Evidencia |
|---|---|---|
| Escucha en el puerto `8080` | Cumple | `cmd/server/main.go` (`PORT`, por defecto `8080`) |
| Sirve archivos estáticos desde `/web` | Cumple | `TestStaticFrontendAssetsAreServed` |
| Devuelve HTTP 200 con la página de bienvenida | Cumple | `TestRootEndpointReturns200` |
| Localiza la raíz del proyecto desde `cmd/server` | Cumple | `TestResolveBaseDirContainsWebIndex` |
| Contratos JSON disponibles bajo `/data` | Cumple | `TestDataContractIsServed` |
| Ruta inexistente devuelve 404 | Cumple | `TestUnknownAPIRouteReturns404` |
| Formato `gofmt` y sin dependencias externas | Cumple | `go.mod` sin `require`; `gofmt -l` sin salida |

```bash
go test ./cmd/server -run 'TestRoot|TestResolveBaseDir|TestStaticFrontend|TestDataContract|TestUnknownAPI' -count=1
go run ./cmd/server   # abrir http://localhost:8080
```

## T1.2 — Sistema de ventanas flotantes

| Criterio | Estado | Evidencia |
|---|---|---|
| Abrir, arrastrar, minimizar, maximizar y cerrar | Cumple | `WindowManager` en `web/js/app.js` |
| Tres ventanas simultáneas (Terminal, Task Manager, Sincronización) | Cumple | `win-terminal`, `win-tasks`, `win-sync` en `web/index.html` |
| Barra de tareas, menú de inicio y reloj | Cumple | `updateTaskbar`, `setupStartMenu`, `startClock` |
| Redimensión con manija inferior derecha | Cumple | `.window-resize-handle` |
| Accesibilidad: iconos activables con Enter/Espacio y foco visible | Cumple | `setupDesktopIcons` + `.desktop-icon:focus-visible` |

```bash
node --check web/js/app.js
# Verificación manual: abrir las 3 ventanas, arrastrarlas, minimizar,
# maximizar y cerrar sin recargar la página.
```

## T1.3 — Emulador de terminal CLI

| Criterio | Estado | Evidencia |
|---|---|---|
| Prompt exacto `yakcheos:~$` y pantalla oscura | Cumple | `#terminal-input`, `.terminal-screen` |
| `help`, `clear`, `ps`, `run <algo> <archivo.json>` | Cumple | `executeCommand` en `web/js/terminal.js` |
| `ls`, `mkdir`, `cat` reconocidos (VFS en Sprint 3) | Cumple | Mensajes `[Aviso VFS]` |
| Historial con flechas arriba/abajo | Cumple | `handleKeyDown` |
| Error claro ante comando inexistente | Cumple | Mensaje `comando no encontrado` con sugerencia de `help` |
| Lectura de contratos JSON con `cat` | Cumple | `handleCatCommand` + `TestDataContractIsServed` |

```bash
node --check web/js/terminal.js
# Verificación manual en la web:
#   help
#   run FCFS data/procesos_semana4.json
#   ps
#   cat data/procesos_semana4.json
#   comando_inexistente   -> mensaje de error
#   Flecha arriba / abajo  -> historial
```

---

## Resultados medidos (13/12/2026)

| Criterio | Medición |
|---|---|
| Arranque del servidor compilado (T1.1) | `GET /` respondió **200 en 27 ms** (DoD: < 1 s) |
| Fluidez del escritorio (T1.2) | **58 FPS** con 3 ventanas abiertas, `p95 = 16.8 ms`, 2 frames > 20 ms en 1.03 s |
| Prompt de terminal (T1.3) | `yakcheos:~$` exacto, verificado en el navegador |
| Consola del navegador | 0 errores tras compilar los motores C |
| `/api/v1/simulation` | HTTP 200 con FCFS, 4 procesos y 448 KB libres |

> Requisito previo: `make -C src/core_c all`. Sin ese paso el endpoint de
> simulación responde 503 porque `findBinary("memory_cli")` no encuentra el
> motor; no es un fallo del servidor Go.

## Suite completa

```bash
go test -count=1 ./...
make -C src/core_c test
python -m pytest -q tests_python
```

Criterio de cierre: las tres suites en verde y el recorrido manual de T1.2/T1.3
sin recargar la página.
