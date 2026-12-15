/**
 * YacheOS - Terminal Emulator CLI (Sprint 1 - T1.3)
 * Autor: Integrante 1 (Líder Técnico & Orquestador Web)
 * Emulador de consola con prompt 'yacheos:~$', historial con flechas y despacho de comandos del lab.
 */

class TerminalCLI {
  constructor() {
    this.history = [];
    this.historyIndex = -1;
    this.cwd = '/';
    this.inputEl = document.getElementById('terminal-input');
    this.historyEl = document.getElementById('terminal-history');
    this.screenEl = document.getElementById('terminal-screen');
    this.rootEl = document.getElementById('terminal-root');

    this.init();
  }

  init() {
    if (!this.inputEl || !this.historyEl) return;

    // Foco automático al hacer clic en cualquier parte de la terminal
    if (this.rootEl) {
      this.rootEl.addEventListener('click', () => {
        this.inputEl.focus();
      });
    }

    this.inputEl.addEventListener('keydown', (e) => this.handleKeyDown(e));
    this.syncVfsCwd();
  }

  // Consulta el directorio de trabajo de la sesión del VFS (S3.3).
  async syncVfsCwd() {
    try {
      const res = await fetch('/api/v1/vfs/cwd');
      if (!res.ok) return;
      const data = await res.json();
      if (data && typeof data.cwd === 'string') {
        this.setCwd(data.cwd);
      }
    } catch (_) {
      // Si el motor VFS no está disponible la terminal sigue funcionando.
    }
  }

  setCwd(cwd) {
    this.cwd = cwd || '/';
    const label = this.cwd === '/' ? '~' : this.cwd;
    const promptPath = document.querySelector('.terminal-prompt .prompt-path');
    if (promptPath) {
      promptPath.textContent = label;
    }
  }

  promptHtml() {
    const label = this.cwd === '/' ? '~' : this.cwd;
    return `
          <span class="prompt-user">yacheos</span><span class="prompt-colon">:</span><span class="prompt-path">${this.escapeHtml(label)}</span><span class="prompt-symbol">$</span>
        `;
  }

  handleKeyDown(e) {
    if (e.key === 'Enter') {
      const rawCmd = this.inputEl.value.trim();
      this.executeCommand(rawCmd);
      if (rawCmd.length > 0) {
        this.history.push(rawCmd);
        this.historyIndex = this.history.length;
      }
      this.inputEl.value = '';
      this.scrollToBottom();
    } else if (e.key === 'ArrowUp') {
      // Navegación hacia atrás en el historial
      e.preventDefault();
      if (this.history.length > 0 && this.historyIndex > 0) {
        this.historyIndex--;
        this.inputEl.value = this.history[this.historyIndex];
      }
    } else if (e.key === 'ArrowDown') {
      // Navegación hacia adelante en el historial
      e.preventDefault();
      if (this.historyIndex < this.history.length - 1) {
        this.historyIndex++;
        this.inputEl.value = this.history[this.historyIndex];
      } else {
        this.historyIndex = this.history.length;
        this.inputEl.value = '';
      }
    }
  }

  executeCommand(rawCmd) {
    // Si se pulsa enter sin comando, solo agregar un prompt vacío
    if (!rawCmd) {
      this.appendEntry('', '');
      return;
    }

    const parts = rawCmd.split(/\s+/);
    const cmd = parts[0].toLowerCase();
    const args = parts.slice(1);

    switch (cmd) {
      case 'help':
        this.appendEntry(rawCmd, this.getHelpOutput());
        break;

      case 'clear':
      case 'cls':
        this.historyEl.innerHTML = '';
        break;

      case 'ps':
        this.handlePsCommand(rawCmd);
        break;

      case 'run':
        this.handleRunCommand(rawCmd, args);
        break;

      case 'ls':
        this.handleVfsLs(rawCmd, args);
        break;

      case 'mkdir':
        this.handleVfsMkdir(rawCmd, args);
        break;

      case 'cd':
        this.handleVfsCd(rawCmd, args);
        break;

      case 'pwd':
        this.appendEntry(rawCmd, `<span class="term-cyan">${this.escapeHtml(this.cwd)}</span>`);
        break;

      case 'cat':
        this.handleCatCommand(rawCmd, args);
        break;

      case 'write':
        this.handleVfsWrite(rawCmd, args);
        break;

      case 'rm':
        this.handleVfsRm(rawCmd, args);
        break;

      case 'uname':
        this.appendEntry(rawCmd, `<span class="term-cyan">YacheOS v0.5.0-beta — simulador educativo UNI-FIIS</span>`);
        break;

      case 'date':
        this.appendEntry(rawCmd, `<span class="term-amber">${new Date().toString()}</span>`);
        break;

      case 'echo':
        this.appendEntry(rawCmd, `<span>${this.escapeHtml(args.join(' '))}</span>`);
        break;

      case 'kill':
        this.handleKillCommand(rawCmd, args);
        break;

      case 'mmu':
        this.handleMmuCommand(rawCmd, args);
        break;

      case 'seg':
        this.handleSegCommand(rawCmd, args);
        break;

      case 'replace':
        this.handleReplaceCommand(rawCmd, args);
        break;

      case 'sync':
        this.handleSyncCommand(rawCmd, args);
        break;

      case 'nodes':
        this.handleNodesCommand(rawCmd);
        break;

      case 'open':
        this.handleOpenCommand(rawCmd, args);
        break;

      default:
        this.appendEntry(
          rawCmd,
          `<span class="term-rose">yacheos: comando no encontrado: '${this.escapeHtml(cmd)}'. Escribe '<span class="term-cyan">help</span>' para ver la lista de comandos disponibles.</span>`
        );
        break;
    }
  }

  appendEntry(commandText, outputHtml) {
    const entry = document.createElement('div');
    entry.className = 'term-history-entry';

    if (commandText !== '') {
      entry.innerHTML = `
        <div class="term-command-echo">
          ${this.promptHtml()}
          <span>${this.escapeHtml(commandText)}</span>
        </div>
        <div class="term-output">${outputHtml}</div>
      `;
    } else {
      entry.innerHTML = `
        <div class="term-command-echo">
          ${this.promptHtml()}
        </div>
      `;
    }

    this.historyEl.appendChild(entry);
    this.scrollToBottom();
  }

  getHelpOutput() {
    return `
<div class="term-bold term-cyan">Comandos Disponibles en YacheOS CLI (Módulos 1 a 4 y M6):</div>
<table class="term-table">
  <thead>
    <tr>
      <th style="width: 220px;">Comando</th>
      <th>Descripcion</th>
    </tr>
  </thead>
  <tbody>
    <tr>
      <td><span class="term-green">help</span></td>
      <td>Lista todos los comandos disponibles del simulador.</td>
    </tr>
    <tr>
      <td><span class="term-green">clear</span></td>
      <td>Limpia la pantalla de la terminal.</td>
    </tr>
    <tr>
      <td><span class="term-green">ps</span></td>
      <td>Muestra los procesos activos en la simulación (PID, estado, ráfagas, RAM).</td>
    </tr>
    <tr>
      <td><span class="term-green">run &lt;algo&gt; [archivo] [q]</span></td>
      <td>Ejecuta planificación de CPU (FCFS, SJF, RR, PRIORIDAD) invocando el motor C.</td>
    </tr>
    <tr>
      <td><span class="term-green">kill &lt;PID&gt;</span></td>
      <td>Termina un proceso en simulación y libera su bloque de memoria RAM (T1.5).</td>
    </tr>
    <tr>
      <td><span class="term-green">mmu &lt;dir_virtual&gt; [page_size]</span></td>
      <td>Traductor MMU de direcciones virtuales a físicas por paginación (M3).</td>
    </tr>
    <tr>
      <td><span class="term-green">seg &lt;seg_id&gt; &lt;offset&gt;</span></td>
      <td>Traductor de segmentación con detección de violación de límite / Trap (M3).</td>
    </tr>
    <tr>
      <td><span class="term-green">replace [frames]</span></td>
      <td>Compara fallos FIFO, LRU, Óptimo y verifica la Anomalía de Belády (M3).</td>
    </tr>
    <tr>
      <td><span class="term-green">sync &lt;status|step|deadlock|preventive&gt;</span></td>
      <td>Controla la sincronización concurrente (filósofos y buffer en Go) (M2).</td>
    </tr>
    <tr>
      <td><span class="term-green">nodes</span></td>
      <td>Dos nodos se envían mensajes por TCP; si B deja de responder, A informa TIMEOUT (M6).</td>
    </tr>
    <tr>
      <td><span class="term-green">open &lt;tasks|sync|about&gt;</span></td>
      <td>Abre la ventana gráfica correspondiente en el escritorio.</td>
    </tr>
    <tr>
      <td><span class="term-green">ls [-l] [ruta]</span></td>
      <td>Lista archivos y directorios del VFS; <span class="term-green">-l</span> muestra permisos, dueño, tamaño e inodo (S3.3).</td>
    </tr>
    <tr>
      <td><span class="term-green">mkdir &lt;ruta&gt;</span> | <span class="term-green">cd &lt;ruta&gt;</span> | <span class="term-green">pwd</span></td>
      <td>Crea directorios y navega por ellos; la ruta se conserva durante la sesión (S3.3).</td>
    </tr>
    <tr>
      <td><span class="term-green">cat &lt;archivo&gt;</span> | <span class="term-green">write &lt;archivo&gt; &lt;texto&gt;</span> | <span class="term-green">rm &lt;ruta&gt;</span></td>
      <td>Lee, crea y elimina archivos del VFS (S3.3).</td>
    </tr>
    <tr>
      <td><span class="term-green">uname -a</span> | <span class="term-green">date</span> | <span class="term-green">echo</span></td>
      <td>Utilidades estándar del sistema operativo simulado.</td>
    </tr>
  </tbody>
</table>
`;
  }

  async handlePsCommand(rawCmd) {
    try {
      const res = await fetch('/api/v1/simulation');
      if (!res.ok) throw new Error(`HTTP ${res.status}`);
      const data = await res.json();
      const list = data.processes || [];

      let rows = '';
      list.forEach((p) => {
        const pid = p.pid;
        const name = p.name || p.nombre;
        const arr = p.arrival_time !== undefined ? p.arrival_time : p.llegada;
        const burst = p.burst_time !== undefined ? p.burst_time : p.rafaga;
        const prio = p.priority !== undefined ? p.priority : p.prioridad;
        const mem = p.memory_kb + 'KB';
        rows += `
          <tr>
            <td>${pid}</td>
            <td><span class="term-cyan">${this.escapeHtml(name)}</span></td>
            <td>${p.state}</td>
            <td>${arr}m</td>
            <td>${burst}m</td>
            <td>${prio}</td>
            <td>${mem}</td>
          </tr>
        `;
      });

      const output = `
<table class="term-table">
  <thead>
    <tr>
      <th>PID</th>
      <th>CMD</th>
      <th>STAT</th>
      <th>LLEGADA</th>
      <th>BURST</th>
      <th>PRIO</th>
      <th>MEM</th>
    </tr>
  </thead>
  <tbody>
    ${rows}
  </tbody>
</table>
<div class="term-gray" style="margin-top:4px;">Total: ${list.length} procesos cargados en el PCB de simulación.</div>
`;
      this.appendEntry(rawCmd, output);
    } catch (err) {
      this.appendEntry(rawCmd, `<span class="term-rose">Error al consultar procesos del contrato: ${err.message}</span>`);
    }
  }

  async handleRunCommand(rawCmd, args) {
    if (args.length < 1) {
      this.appendEntry(
        rawCmd,
        `<span class="term-rose">Uso: run &lt;FCFS|SJF|RR|PRIORIDAD&gt; [archivo.json] [quantum]</span><br><span class="term-gray">Ejemplo: run FCFS data/procesos_semana4.json</span>`
      );
      return;
    }

    const algo = args[0].toUpperCase();
    const file = args[1] || 'data/procesos_semana4.json';
    const quantum = args[2] || '4';

    try {
      const res = await fetch(`/api/v1/cpu/schedule?algo=${encodeURIComponent(algo)}&file=${encodeURIComponent(file)}&quantum=${encodeURIComponent(quantum)}`);
      const data = await res.json();

      if (!res.ok) {
        this.appendEntry(rawCmd, `<span class="term-rose">Error C (${res.status}): ${this.escapeHtml(data.error || 'Fallo de simulacion')}</span><br><span class="term-gray">${this.escapeHtml(data.details || '')}</span>`);
        return;
      }

      let ganttStr = '';
      if (data.timeline && data.timeline.length > 0) {
        ganttStr = data.timeline.map(t => `[${t.start}]--${this.escapeHtml(t.name)}(${t.duration}m)--[${t.end}]`).join('');
      }

      let rows = '';
      if (data.processes && data.processes.length > 0) {
        data.processes.forEach(p => {
          rows += `<tr>
            <td>${this.escapeHtml(p.name)} (PID ${p.pid})</td>
            <td>${p.waiting_time} min</td>
            <td>${p.turnaround_time} min</td>
            <td>${p.response_time !== undefined ? p.response_time + ' min' : '-'}</td>
          </tr>`;
        });
      }

      const metricsHtml = `
<div class="term-green term-bold">[MOTOR C OK - Latencia: ${data.latency_ms || 0}ms] Planificación: ${data.algorithm}</div>
<div>Archivo: <span class="term-cyan">${this.escapeHtml(file)}</span> ${algo === 'RR' ? `| Quantum: <span class="term-amber">${quantum} min</span>` : ''}</div>
<div style="margin-top: 6px;">Traza de Ejecución (Gantt determinista):</div>
<div class="term-amber" style="font-family: monospace; padding: 4px 0; word-break: break-all;">${ganttStr}</div>
<table class="term-table">
  <thead>
    <tr><th>Proceso</th><th>Espera (W_i)</th><th>Retorno (T_i)</th><th>Respuesta (R_i)</th></tr>
  </thead>
  <tbody>
    ${rows}
  </tbody>
</table>
<div class="term-cyan term-bold">
  Espera Promedio: ${data.average_waiting_time} min | Retorno Promedio: ${data.average_turnaround_time} min | Respuesta Promedio: ${data.average_response_time} min
</div>
`;
      this.appendEntry(rawCmd, metricsHtml);

      // Sincronizar y abrir la ventana de Task Manager
      if (window.osManager) {
        window.osManager.openWindow('win-tasks');
      }
      if (window.taskManager) {
        if (file === 'data/procesos_semana4.json' && quantum === '4') {
          const select = document.getElementById('select-sim-algo');
          if (select) select.value = algo;
          window.taskManager.currentAlgo = algo;
          await window.taskManager.reset();
        } else {
          this.appendEntry(rawCmd, '<span class="term-gray">El Task Manager conserva su contrato base; el resultado solicitado se muestra arriba.</span>');
        }
      }
    } catch (err) {
      this.appendEntry(rawCmd, `<span class="term-rose">Fallo de conexion con API /api/v1/cpu/schedule: ${this.escapeHtml(err.message)}</span>`);
    }
  }

  async handleKillCommand(rawCmd, args) {
    if (args.length === 0) {
      this.appendEntry(rawCmd, `<span class="term-rose">Uso: kill &lt;PID&gt;</span>`);
      return;
    }
    const pid = Number(args[0]);
    if (!Number.isInteger(pid) || pid < 1) {
      this.appendEntry(rawCmd, `<span class="term-rose">kill: argumento PID inválido: '${this.escapeHtml(args[0])}'</span>`);
      return;
    }
    if (window.taskManager) {
      const p = window.taskManager.processes.find(x => x.pid === pid);
      if (!p) {
        this.appendEntry(rawCmd, `<span class="term-rose">kill: no existe proceso con PID ${pid} en la simulación</span>`);
        return;
      }
      if (p.state === 'TERMINATED') {
        this.appendEntry(rawCmd, `<span class="term-amber">kill: el proceso ${this.escapeHtml(p.name)} (PID ${pid}) ya se encuentra TERMINATED.</span>`);
        return;
      }
      const success = await window.taskManager.killProcess(pid);
      if (success) this.appendEntry(rawCmd, `<span class="term-green">[SIGTERM] Proceso ${this.escapeHtml(p.name)} (PID ${pid}) terminado. El asignador C liberó su bloque de memoria.</span>`);
      else this.appendEntry(rawCmd, `<span class="term-rose">kill: no se pudo terminar el proceso ${pid}; revisa el Task Manager.</span>`);
    } else {
      this.appendEntry(rawCmd, `<span class="term-rose">Task Manager no inicializado.</span>`);
    }
  }

  async handleMmuCommand(rawCmd, args) {
    const virtualAddr = args[0] || '10000';
    const pageSize = args[1] || '4096';
    try {
      const res = await fetch(`/api/v1/memory/translate?virtual=${encodeURIComponent(virtualAddr)}&page_size=${encodeURIComponent(pageSize)}`);
      const data = await res.json();
      if (!res.ok) {
        this.appendEntry(rawCmd, `<span class="term-rose">Fallo MMU (${res.status}): ${this.escapeHtml(data.error || '')}</span>`);
        return;
      }
      this.appendEntry(rawCmd, `
<div class="term-green term-bold">[MMU Paginación - Motor C OK]</div>
<div>Dirección Virtual: <span class="term-cyan">${data.virtual_address}</span> | Tamaño Página: <span class="term-amber">${data.page_size} B</span></div>
<div>Número de Página (p): <span class="term-cyan">${data.page_number}</span> &rarr; Marco Asignado (f): <span class="term-green">${data.frame_number}</span></div>
<div>Desplazamiento (d): <span class="term-amber">${data.offset}</span></div>
<div>Dirección Física (f &times; 4096 + d): <strong class="term-green" style="font-size:1.1em;">${data.physical_address}</strong></div>
      `);
    } catch (err) {
      this.appendEntry(rawCmd, `<span class="term-rose">Error al consultar MMU: ${this.escapeHtml(err.message)}</span>`);
    }
  }

  async handleSegCommand(rawCmd, args) {
    if (args.length < 2) {
      this.appendEntry(rawCmd, `<span class="term-rose">Uso: seg &lt;segment_id: 0=Codigo, 1=Datos, 2=Pila&gt; &lt;offset&gt;</span><br><span class="term-gray">Ejemplo válido: seg 1 300 &rarr; 5500 | Ejemplo Trap: seg 1 900 &rarr; Exception</span>`);
      return;
    }
    const segId = args[0];
    const offset = args[1];
    try {
      const res = await fetch(`/api/v1/memory/translate?mode=segmentation&segment=${encodeURIComponent(segId)}&offset=${encodeURIComponent(offset)}`);
      const data = await res.json();
      if (!res.ok) {
        this.appendEntry(rawCmd, `
<div class="term-rose term-bold">🛑 [TRAP / EXCEPCIÓN DETECTADA]</div>
<div class="term-rose">${this.escapeHtml(data.details || data.error || 'Violación de segmento')}</div>
<div class="term-gray">El desplazamiento ${offset} supera el límite del segmento ${segId}. Señal SIGSEGV simulada.</div>
        `);
        return;
      }
      this.appendEntry(rawCmd, `
<div class="term-green term-bold">[Segmentación MMU - Motor C OK]</div>
<div>Segmento: <span class="term-cyan">${data.segment_name} (ID: ${data.segment_id})</span> | Base: <span class="term-cyan">${data.base}</span> | Límite: <span class="term-amber">${data.limit}</span></div>
<div>Desplazamiento solicitado: <span class="term-amber">${data.offset}</span> (&lt; límite ${data.limit} &check;)</div>
<div>Dirección Física (Base + Offset): <strong class="term-green" style="font-size:1.1em;">${data.physical_address}</strong></div>
      `);
    } catch (err) {
      this.appendEntry(rawCmd, `<span class="term-rose">Error al consultar segmentación: ${this.escapeHtml(err.message)}</span>`);
    }
  }

  async handleReplaceCommand(rawCmd, args) {
    const frames = args[0] || '3';
    try {
      const res = await fetch(`/api/v1/memory/replace?frames=${encodeURIComponent(frames)}`);
      const data = await res.json();
      if (!res.ok) {
        this.appendEntry(rawCmd, `<span class="term-rose">Error en reemplazo de páginas: ${this.escapeHtml(data.error || '')}</span>`);
        return;
      }
      const b = data.belady_anomaly;
      this.appendEntry(rawCmd, `
<div class="term-green term-bold">[Reemplazo de Páginas - Algoritmos M3]</div>
<div>Patrón de Referencias: <span class="term-cyan">[${data.references.join(', ')}]</span> | Marcos: <span class="term-amber">${data.frames}</span></div>
<table class="term-table">
  <thead>
    <tr><th>Algoritmo</th><th>Fallos de Página</th><th>Aciertos</th></tr>
  </thead>
  <tbody>
    <tr><td>FIFO (${frames} marcos)</td><td><span class="term-rose">${data.fifo.faults}</span></td><td>${data.fifo.hits}</td></tr>
    <tr><td>LRU (${frames} marcos)</td><td><span class="term-amber">${data.lru.faults}</span></td><td>${data.lru.hits}</td></tr>
    <tr><td>Óptimo (${frames} marcos)</td><td><span class="term-green">${data.optimal.faults}</span></td><td>${data.optimal.hits}</td></tr>
  </tbody>
</table>
<div class="term-cyan" style="margin-top:4px;">
  <strong>Anomalía de Belády:</strong> FIFO (3 marcos) = <span class="term-green">${b.fifo_3_frames_faults} fallos</span> vs FIFO (4 marcos) = <span class="term-rose">${b.fifo_4_frames_faults} fallos</span>.
  <br><span class="term-gray">${b.anomaly_confirmed
    ? 'Anomalía confirmada: con más marcos, FIFO tuvo más fallos.'
    : 'Sin anomalía: con más marcos, FIFO no tuvo más fallos.'}</span>
</div>
      `);
    } catch (err) {
      this.appendEntry(rawCmd, `<span class="term-rose">Error al consultar reemplazo: ${this.escapeHtml(err.message)}</span>`);
    }
  }

  async handleSyncCommand(rawCmd, args) {
    const sub = (args[0] || 'status').toLowerCase();
    try {
      let url = '/api/v1/sync/status';
      if (sub === 'step') {
        url = '/api/v1/sync/step?actor=philosopher';
      } else if (sub === 'deadlock') {
        url = '/api/v1/sync/step?mode=deadlock';
      } else if (sub === 'preventive' || sub === 'preventiva') {
        url = '/api/v1/sync/step?mode=preventiva';
      } else if (sub === 'produce') {
        url = '/api/v1/sync/step?action=produce';
      } else if (sub === 'consume') {
        url = '/api/v1/sync/step?action=consume';
      }

      const res = await fetch(url);
      const data = await res.json();
      const ph = data.philosophers;
      const pc = data.prod_cons;

      this.appendEntry(rawCmd, `
<div class="term-green term-bold">[Sincronización Go - Concurrencia M2]</div>
<div><strong>Filósofos:</strong> Modo: <span class="term-cyan">${ph.mode}</span> | Deadlock RAG: ${ph.deadlock ? '<span class="term-rose term-bold">SÍ (Ciclo: [' + ph.cycle.join(', ') + '])</span>' : '<span class="term-green">NO</span>'}</div>
<div>Estados: [${ph.states.join(', ')}] | Platos: ${Array.isArray(ph.eat_count) ? ph.eat_count.join(', ') : ph.eat_count}</div>
<div style="margin-top:4px;"><strong>Buffer Productor-Consumidor:</strong> Ocupación: <span class="term-cyan">${pc.buffer_len}/${pc.capacity}</span> | Items: [${pc.items.join(', ')}]</div>
<div>Semáforos: mutex=<span class="term-green">${pc.semaphores.mutex}</span>, vacios=<span class="term-cyan">${pc.semaphores.vacios}</span>, llenos=<span class="term-amber">${pc.semaphores.llenos}</span></div>
      `);

      if (window.osManager) {
        window.osManager.openWindow('win-sync');
      }
      if (window.syncManager) {
        window.syncManager.philoMode = ph.mode;
        window.syncManager.philoStates = ph.states;
        window.syncManager.forksOwner = ph.forks_owner;
        window.syncManager.renderPhilosophers();

        window.syncManager.buffer = pc.items;
        window.syncManager.mutex = pc.semaphores.mutex;
        window.syncManager.empty = pc.semaphores.vacios;
        window.syncManager.full = pc.semaphores.llenos;
        window.syncManager.renderProdCons();
      }
    } catch (err) {
      this.appendEntry(rawCmd, `<span class="term-rose">Error sync: ${this.escapeHtml(err.message)}</span>`);
    }
  }
  async handleNodesCommand(rawCmd) {
    try {
      const res = await fetch('/api/v1/distributed/demo');
      const data = await res.json();
      if (!res.ok) {
        this.appendEntry(rawCmd, `<span class="term-rose">Error en los nodos: ${this.escapeHtml(data.error || '')}</span>`);
        return;
      }
      const colors = { SEND: 'term-cyan', RECEIVE: 'term-green', TIMEOUT: 'term-amber', ERROR: 'term-rose' };
      const rows = data.trace.map((e) => {
        let detail = this.escapeHtml(e.content || '');
        if (e.in_reply_to) detail += ` <span class="term-gray">(responde a ${this.escapeHtml(e.in_reply_to)})</span>`;
        if (e.event === 'TIMEOUT' || e.event === 'ERROR') detail = `sin respuesta tras ${e.elapsed_ms} ms`;
        return `<tr><td>${e.seq}</td><td>${this.escapeHtml(e.node)}</td><td><span class="${colors[e.event] || ''}">${e.event}</span></td>`
          + `<td>${this.escapeHtml(e.message_id)}</td><td>${this.escapeHtml(e.from)} → ${this.escapeHtml(e.to)}</td><td>${detail}</td></tr>`;
      }).join('');
      const nodes = data.nodes.map((n) => `${this.escapeHtml(n.id)} = ${this.escapeHtml(n.host)}:${n.port}`).join(' | ');
      const v = data.validation || {};
      let verdict = `<span class="term-gray">${this.escapeHtml(v.note || 'Sin validación')}</span>`;
      if (v.valid === true) {
        verdict = '<span class="term-green term-bold">✔ Traza válida según el oráculo (distributed_trace.py)</span>';
      } else if (v.valid === false) {
        verdict = `<span class="term-rose term-bold">✖ Traza inválida:</span> ${this.escapeHtml((v.problems || []).join('; '))}`;
      }
      this.appendEntry(rawCmd, `
<div class="term-green term-bold">[Sistemas Distribuidos - Paso de mensajes M6]</div>
<div>Nodos: <span class="term-cyan">${nodes}</span> | Plazo: <span class="term-amber">${data.timeout_ms} ms</span> | Nodo detenido: ${this.escapeHtml(data.stopped_node)}</div>
<table class="term-table">
  <thead><tr><th>Seq</th><th>Nodo</th><th>Evento</th><th>Mensaje</th><th>Ruta</th><th>Detalle</th></tr></thead>
  <tbody>${rows}</tbody>
</table>
<div style="margin-top:4px;">Resultado de la falla: <span class="term-amber term-bold">${this.escapeHtml(data.failure_status)}</span> · A siguió funcionando.</div>
<div>${verdict}</div>
      `);
    } catch (err) {
      this.appendEntry(rawCmd, `<span class="term-rose">Error al ejecutar los nodos: ${this.escapeHtml(err.message)}</span>`);
    }
  }
  // ---------- Comandos del VFS (S3.3) ----------

  async vfsFetch(action, body) {
    const res = await fetch('/api/v1/vfs/' + action, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(body || {}),
    });
    let data = {};
    try {
      data = await res.json();
    } catch (_) {
      // Respuesta sin JSON; se usa el código HTTP.
    }
    if (!res.ok || data.ok === false) {
      throw new Error(data.message || data.error || ('HTTP ' + res.status));
    }
    return data;
  }

  formatVfsEntries(entries, long) {
    if (!entries || entries.length === 0) {
      return '<span class="term-gray">(directorio vacío)</span>';
    }
    if (!long) {
      return entries
        .map((e) => {
          const name = this.escapeHtml(e.name) + (e.type === 'dir' ? '/' : '');
          return `<span class="${e.type === 'dir' ? 'term-cyan' : 'term-green'}" style="margin-right:14px; display:inline-block;">${name}</span>`;
        })
        .join('');
    }
    const rows = entries
      .map((e) => {
        const name = this.escapeHtml(e.name) + (e.type === 'dir' ? '/' : '');
        const size = e.type === 'dir' ? '-' : String(e.size);
        return `<tr><td>${this.escapeHtml(e.permissions)}</td><td>${this.escapeHtml(e.owner)}</td><td style="text-align:right;">${size}</td><td>${e.inode}</td><td class="${e.type === 'dir' ? 'term-cyan' : 'term-green'}">${name}</td></tr>`;
      })
      .join('');
    return `<table class="term-table"><thead><tr><th>Permisos</th><th>Dueño</th><th>Tamaño</th><th>Inodo</th><th>Nombre</th></tr></thead><tbody>${rows}</tbody></table>`;
  }

  async handleVfsLs(rawCmd, args) {
    const long = args.includes('-l') || args.includes('-la') || args.includes('-al');
    const target = args.find((a) => !a.startsWith('-')) || '';
    try {
      const data = await this.vfsFetch('ls', { path: target });
      const header = `<div class="term-gray" style="margin-bottom:4px;">${this.escapeHtml(data.path || target || this.cwd)}</div>`;
      this.appendEntry(rawCmd, header + this.formatVfsEntries(data.entries, long));
    } catch (err) {
      this.appendEntry(rawCmd, `<span class="term-rose">ls: ${this.escapeHtml(err.message)}</span>`);
    }
  }

  async handleVfsMkdir(rawCmd, args) {
    if (args.length === 0) {
      this.appendEntry(rawCmd, `<span class="term-rose">mkdir: falta el operando de directorio. Uso: mkdir &lt;ruta&gt;</span>`);
      return;
    }
    try {
      const data = await this.vfsFetch('mkdir', { path: args[0] });
      this.appendEntry(rawCmd, `<span class="term-green">Directorio creado: ${this.escapeHtml(data.path)}</span>`);
    } catch (err) {
      this.appendEntry(rawCmd, `<span class="term-rose">mkdir: ${this.escapeHtml(err.message)}</span>`);
    }
  }

  async handleVfsCd(rawCmd, args) {
    const target = args[0] || '/';
    try {
      const data = await this.vfsFetch('cd', { path: target });
      this.setCwd(data.cwd);
      this.appendEntry(rawCmd, `<span class="term-gray">Directorio actual: ${this.escapeHtml(data.cwd)}</span>`);
    } catch (err) {
      this.appendEntry(rawCmd, `<span class="term-rose">cd: ${this.escapeHtml(err.message)}</span>`);
    }
  }

  async handleVfsWrite(rawCmd, args) {
    if (args.length === 0) {
      this.appendEntry(rawCmd, `<span class="term-rose">write: uso: write &lt;archivo&gt; &lt;texto&gt;</span>`);
      return;
    }
    const content = args.slice(1).join(' ');
    try {
      const data = await this.vfsFetch('write', { path: args[0], content });
      this.appendEntry(rawCmd, `<span class="term-green">${data.bytes_written} bytes escritos en ${this.escapeHtml(data.path)}</span>`);
    } catch (err) {
      this.appendEntry(rawCmd, `<span class="term-rose">write: ${this.escapeHtml(err.message)}</span>`);
    }
  }

  async handleVfsRm(rawCmd, args) {
    if (args.length === 0) {
      this.appendEntry(rawCmd, `<span class="term-rose">rm: falta el operando. Uso: rm &lt;ruta&gt;</span>`);
      return;
    }
    try {
      const data = await this.vfsFetch('rm', { path: args[0] });
      this.appendEntry(rawCmd, `<span class="term-green">Eliminado: ${this.escapeHtml(data.path)}</span>`);
    } catch (err) {
      this.appendEntry(rawCmd, `<span class="term-rose">rm: ${this.escapeHtml(err.message)}</span>`);
    }
  }

  async handleCatCommand(rawCmd, args) {
    if (args.length === 0) {
      this.appendEntry(rawCmd, `<span class="term-rose">cat: falta el nombre del archivo. Uso: cat &lt;archivo&gt;</span>`);
      return;
    }

    let filePath = args[0];
    const isServedData = filePath.startsWith('data/') || filePath.startsWith('/data/');
    if (isServedData) {
      const cleanPath = filePath.startsWith('/') ? filePath : '/' + filePath;
      try {
        const res = await fetch(cleanPath);
        if (!res.ok) throw new Error('HTTP ' + res.status);
        const text = await res.text();
        this.appendEntry(rawCmd, `<pre class="term-cyan" style="white-space: pre-wrap; font-family: inherit;">${this.escapeHtml(text)}</pre>`);
        return;
      } catch (err) {
        this.appendEntry(rawCmd, `<span class="term-rose">cat: no se pudo leer '${this.escapeHtml(filePath)}': ${err.message}</span>`);
        return;
      }
    }

    try {
      const data = await this.vfsFetch('cat', { path: filePath });
      if (data.encoding === 'base64') {
        this.appendEntry(rawCmd, `<span class="term-amber">${this.escapeHtml(filePath)} es binario (${data.size} bytes); no se muestra en la terminal.</span>`);
        return;
      }
      this.appendEntry(rawCmd, `<pre class="term-cyan" style="white-space: pre-wrap; font-family: inherit;">${this.escapeHtml(data.content || '')}</pre>`);
    } catch (err) {
      this.appendEntry(rawCmd, `<span class="term-rose">cat: ${this.escapeHtml(err.message)}</span>`);
    }
  }

  handleOpenCommand(rawCmd, args) {
    if (args.length === 0) {
      this.appendEntry(rawCmd, `<span class="term-rose">Uso: open &lt;terminal|tasks|sync|about&gt;</span>`);
      return;
    }

    const target = args[0].toLowerCase();
    const map = {
      terminal: 'win-terminal',
      tasks: 'win-tasks',
      sync: 'win-sync',
      about: 'win-about',
    };

    const winId = map[target];
    if (winId && window.osManager) {
      window.osManager.openWindow(winId);
      this.appendEntry(rawCmd, `<span class="term-green">Ventana '${target}' abierta en el escritorio.</span>`);
    } else {
      this.appendEntry(rawCmd, `<span class="term-rose">Ventana desconocida: '${this.escapeHtml(target)}'. Opciones: terminal, tasks, sync, about</span>`);
    }
  }

  scrollToBottom() {
    if (this.screenEl) {
      this.screenEl.scrollTop = this.screenEl.scrollHeight;
    }
  }

  escapeHtml(str) {
    if (!str) return '';
    return str
      .replace(/&/g, '&amp;')
      .replace(/</g, '&lt;')
      .replace(/>/g, '&gt;')
      .replace(/"/g, '&quot;')
      .replace(/'/g, '&#039;');
  }
}

// Inicialización de la terminal al cargar el DOM
window.addEventListener('DOMContentLoaded', () => {
  window.terminalCLI = new TerminalCLI();
});
