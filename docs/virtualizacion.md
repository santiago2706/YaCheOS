# M5 · Nociones de virtualización: máquina virtual frente a contenedor (S4.8)

**Responsables:** Integrantes 3 y 4 · **Revisión:** equipo completo

La propuesta pide *nociones* de virtualización, no construir un hipervisor ni un motor de contenedores. Este documento compara ambos enfoques y ubica a YacheOS dentro de ellos.

## 1. Comparación conceptual

| Criterio | Máquina virtual (VM) | Contenedor |
|---|---|---|
| Qué se virtualiza | El **hardware**: CPU, memoria, discos y dispositivos que ve un sistema operativo invitado completo | El **entorno del sistema operativo**: vista de procesos, archivos, red y usuarios |
| Kernel | Cada VM ejecuta **su propio kernel** (puede ser distinto del anfitrión: Linux sobre Windows) | Todos los contenedores **comparten el kernel del anfitrión**; no se puede ejecutar otro kernel |
| Capa que aísla | Hipervisor tipo 1 (sobre el hardware: ESXi, Hyper-V, KVM) o tipo 2 (sobre un SO: VirtualBox, VMware Workstation) | El propio kernel: *namespaces* (PID, mount, net, user, UTS, IPC) y *cgroups* (límites de CPU, memoria, E/S) |
| Aislamiento | Fuerte: un fallo o compromiso del kernel invitado queda dentro de la VM; la frontera es el hipervisor | Menor: una vulnerabilidad del kernel compartido afecta a todos; se refuerza con seccomp, capacidades y AppArmor/SELinux |
| Recursos | Memoria y disco reservados para cada SO invitado (cientos de MB a GB); arranque en segundos o minutos | Solo los procesos de la aplicación (MB); arranque en milisegundos o segundos; mayor densidad por servidor |
| Imagen | Disco virtual con SO completo | Capas de sistema de archivos con la aplicación y sus bibliotecas |
| Soporte de hardware | Intel VT-x / AMD-V, EPT/NPT para paginación anidada, IOMMU | No requiere extensiones especiales; usa funciones del kernel |
| Casos de uso | Ejecutar SO distintos, aislar inquilinos no confiables, laboratorios de SO | Empaquetar y desplegar servicios, microservicios, entornos reproducibles de CI |

**Relación con los módulos del curso.** Un hipervisor aplica las ideas de M1 y M3 un nivel más abajo: planifica CPUs virtuales y traduce direcciones dos veces (virtual del invitado → física del invitado → física real). Los contenedores aplican M5 (control de acceso, usuarios aislados) y la contabilidad de recursos de M1/M3 mediante cgroups.

## 2. Diagrama

```mermaid
flowchart TB
    subgraph VM["Máquinas virtuales"]
        direction TB
        A1["App A"] --> G1["SO invitado 1<br/>(kernel propio)"]
        A2["App B"] --> G2["SO invitado 2<br/>(kernel propio)"]
        G1 --> H["Hipervisor"]
        G2 --> H
        H --> HW1["Hardware"]
    end
    subgraph CT["Contenedores"]
        direction TB
        C1["App A + bibliotecas"] --> K["Kernel anfitrión compartido<br/>namespaces + cgroups"]
        C2["App B + bibliotecas"] --> K
        K --> HW2["Hardware"]
    end
```

Versión en texto (para el PDF):

```text
   MÁQUINAS VIRTUALES                       CONTENEDORES
 +--------+  +--------+                 +-----------+ +-----------+
 | App A  |  | App B  |                 | App A+libs| | App B+libs|
 +--------+  +--------+                 +-----------+ +-----------+
 | SO inv.|  | SO inv.|                 | Motor de contenedores     |
 | kernel |  | kernel |                 +---------------------------+
 +--------+--+--------+                 | Kernel anfitrión          |
 |     Hipervisor     |                 | (namespaces + cgroups)    |
 +--------------------+                 +---------------------------+
 |      Hardware      |                 |         Hardware          |
 +--------------------+                 +---------------------------+
```

## 3. Dónde se ejecuta YacheOS

YacheOS **no es** una máquina virtual ni un hipervisor, y tampoco un contenedor. Es un **simulador**: un conjunto de procesos de usuario normales del sistema anfitrión que representan mecanismos de SO como datos en memoria.

```text
 Navegador (HTML/CSS/JS)  --HTTP/JSON-->  Servidor Go (cmd/server, proceso de usuario)
                                              |-- motores C como subprocesos (scheduler, memory_cli, vfs_cli)
                                              |-- scripts Python (reemplazo, cifrado)
                                              '-- goroutines de sincronización (sync_go)
                         SO anfitrión (Windows, Linux o WSL2) -> hardware real
```

- Los PCB, PIDs simulados, marcos de página, inodos y dispositivos de YacheOS son **estructuras de datos**; no se modifica el kernel ni la memoria física del anfitrión.
- La única excepción didáctica es `process_demo` (M1), que usa `fork/exec/waitpid` reales en Linux/WSL, separado de los procesos simulados.
- Si el equipo usa **WSL2**, el servidor corre dentro de una VM ligera de Hyper-V con kernel Linux propio: es un ejemplo real de máquina virtual que aloja al simulador.
- YacheOS **podría** empaquetarse en un contenedor (por ejemplo, una imagen con Go, GCC y Python que ejecute `go run ./cmd/server`); el contenedor compartiría el kernel del anfitrión y aislaría el sistema de archivos y la red. El repositorio no incluye ese empaquetado porque la propuesta no lo exige.

## 4. Preguntas de sustentación

1. *¿Por qué un contenedor Linux no puede ejecutar un kernel Windows?* Porque comparte el kernel del anfitrión; solo aísla la vista de recursos.
2. *¿Qué aporta la paginación anidada (EPT/NPT)?* Evita que el hipervisor mantenga tablas sombra: el hardware recorre las dos traducciones.
3. *¿Cuál aísla mejor un código no confiable?* La VM, porque la frontera es el hipervisor y no un kernel compartido.
4. *¿YacheOS es una VM?* No: simula mecanismos de SO dentro de procesos de usuario del anfitrión.

Referencias: Silberschatz, Galvin y Gagne, *Operating System Concepts*, 10.ª ed., cap. 18 (Máquinas virtuales); Tanenbaum y Bos, *Modern Operating Systems*, 4.ª ed., cap. 7 (Virtualización y la nube); Popek y Goldberg (1974), requisitos formales de virtualización.
