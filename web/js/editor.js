class VFSNotepad {
  constructor() {
    this.pathInput = document.getElementById('editor-path');
    this.contentInput = document.getElementById('editor-content');
    this.status = document.getElementById('editor-status');

    document.getElementById('editor-open').addEventListener('click', () => this.open());
    document.getElementById('editor-save').addEventListener('click', () => this.save());
    this.contentInput.addEventListener('input', () => this.setStatus('Cambios sin guardar'));
    this.contentInput.addEventListener('keydown', (event) => {
      if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === 's') {
        event.preventDefault();
        this.save();
      }
    });
  }

  async request(action, payload) {
    const response = await fetch(`/api/v1/vfs/editor/${action}`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(payload),
    });
    const result = await response.json();
    if (!response.ok || !result.ok) {
      throw new Error(result.message || `Error HTTP ${response.status}`);
    }
    return result;
  }

  async open() {
    const filePath = this.pathInput.value.trim();
    this.setStatus('Abriendo…');
    try {
      const result = await this.request('open', { path: filePath });
      this.pathInput.value = result.path;
      this.contentInput.value = result.content;
      this.setStatus(`Abierto: ${result.path}`);
    } catch (error) {
      this.setStatus(error.message, 'error');
    }
  }

  async save() {
    const filePath = this.pathInput.value.trim();
    this.setStatus('Guardando…');
    try {
      const result = await this.request('save', {
        path: filePath,
        content: this.contentInput.value,
      });
      this.pathInput.value = result.path;
      this.setStatus(`Guardado: ${result.path} (${result.bytes_written} bytes)`, 'saved');
    } catch (error) {
      this.setStatus(error.message, 'error');
    }
  }

  setStatus(message, state = '') {
    this.status.textContent = message;
    this.status.dataset.state = state;
  }
}

document.addEventListener('DOMContentLoaded', () => {
  window.vfsNotepad = new VFSNotepad();
});
