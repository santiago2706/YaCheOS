package main

import (
	"bytes"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"path/filepath"
	"testing"
)

// newVFSTestRouter prepara el router real con el motor C del VFS. Si el
// binario no está compilado, la prueba se omite en lugar de fallar.
func newVFSTestRouter(t *testing.T) http.Handler {
	t.Helper()
	baseDir := resolveBaseDir()
	probe := NewCoreHandlers(baseDir)
	if probe.findBinary("vfs_cli") == "" {
		t.Skip("vfs_cli no compilado; ejecuta 'make -C src/core_c'")
	}
	return setupRouter(filepath.Join(baseDir, "web"), filepath.Join(baseDir, "data"), baseDir)
}

func vfsCall(t *testing.T, router http.Handler, method, endpoint string, body any, wantStatus int) map[string]any {
	t.Helper()
	var reader *bytes.Reader
	if body != nil {
		raw, err := json.Marshal(body)
		if err != nil {
			t.Fatalf("no se pudo serializar el cuerpo: %v", err)
		}
		reader = bytes.NewReader(raw)
	} else {
		reader = bytes.NewReader(nil)
	}

	req := httptest.NewRequest(method, endpoint, reader)
	req.Header.Set("Content-Type", "application/json")
	rr := httptest.NewRecorder()
	router.ServeHTTP(rr, req)

	if rr.Code != wantStatus {
		t.Fatalf("%s %s: se esperaba HTTP %d, se obtuvo %d (%s)", method, endpoint, wantStatus, rr.Code, rr.Body.String())
	}
	if rr.Body.Len() == 0 {
		return nil
	}
	var payload map[string]any
	if err := json.Unmarshal(rr.Body.Bytes(), &payload); err != nil {
		t.Fatalf("%s %s: respuesta no es JSON válido: %v (%s)", method, endpoint, err, rr.Body.String())
	}
	return payload
}

func TestVFSCommandsNavigateCreateReadAndRemove(t *testing.T) {
	router := newVFSTestRouter(t)

	// La sesión arranca en la raíz y sin archivos.
	ls := vfsCall(t, router, http.MethodPost, "/api/v1/vfs/ls", map[string]any{}, http.StatusOK)
	if ls["cwd"] != "/" {
		t.Fatalf("cwd inicial = %v, se esperaba /", ls["cwd"])
	}
	if entries, _ := ls["entries"].([]any); len(entries) != 0 {
		t.Fatalf("la raíz debería estar vacía, se obtuvo %v", entries)
	}

	// mkdir + cd en directorios anidados.
	vfsCall(t, router, http.MethodPost, "/api/v1/vfs/mkdir", map[string]any{"path": "docs"}, http.StatusOK)
	cd := vfsCall(t, router, http.MethodPost, "/api/v1/vfs/cd", map[string]any{"path": "docs"}, http.StatusOK)
	if cd["cwd"] != "/docs" {
		t.Fatalf("cwd tras 'cd docs' = %v, se esperaba /docs", cd["cwd"])
	}
	vfsCall(t, router, http.MethodPost, "/api/v1/vfs/mkdir", map[string]any{"path": "anidado"}, http.StatusOK)
	cd = vfsCall(t, router, http.MethodPost, "/api/v1/vfs/cd", map[string]any{"path": "anidado"}, http.StatusOK)
	if cd["cwd"] != "/docs/anidado" {
		t.Fatalf("cwd anidado = %v, se esperaba /docs/anidado", cd["cwd"])
	}

	// La ruta relativa se resuelve contra el cwd y persiste entre peticiones.
	write := vfsCall(t, router, http.MethodPost, "/api/v1/vfs/write", map[string]any{"path": "nota.txt", "content": "hola VFS"}, http.StatusOK)
	if write["bytes_written"].(float64) != 8 {
		t.Fatalf("bytes_written = %v, se esperaba 8", write["bytes_written"])
	}
	cwd := vfsCall(t, router, http.MethodGet, "/api/v1/vfs/cwd", nil, http.StatusOK)
	if cwd["cwd"] != "/docs/anidado" {
		t.Fatalf("el cwd no persistió: %v", cwd["cwd"])
	}

	// ls -l devuelve metadatos del archivo.
	ls = vfsCall(t, router, http.MethodPost, "/api/v1/vfs/ls", map[string]any{}, http.StatusOK)
	entries, _ := ls["entries"].([]any)
	if len(entries) != 1 {
		t.Fatalf("se esperaba 1 entrada, se obtuvo %v", entries)
	}
	entry := entries[0].(map[string]any)
	if entry["name"] != "nota.txt" || entry["type"] != "file" || entry["size"].(float64) != 8 {
		t.Fatalf("entrada inesperada: %v", entry)
	}

	// cat lee el contenido y falla con 400 si no existe.
	cat := vfsCall(t, router, http.MethodPost, "/api/v1/vfs/cat", map[string]any{"path": "nota.txt"}, http.StatusOK)
	if cat["content"] != "hola VFS" {
		t.Fatalf("contenido = %v, se esperaba 'hola VFS'", cat["content"])
	}
	vfsCall(t, router, http.MethodPost, "/api/v1/vfs/cat", map[string]any{"path": "noexiste.txt"}, http.StatusBadRequest)

	// cd .. vuelve al padre; rm elimina con ruta absoluta.
	cd = vfsCall(t, router, http.MethodPost, "/api/v1/vfs/cd", map[string]any{"path": ".."}, http.StatusOK)
	if cd["cwd"] != "/docs" {
		t.Fatalf("cwd tras 'cd ..' = %v, se esperaba /docs", cd["cwd"])
	}
	vfsCall(t, router, http.MethodPost, "/api/v1/vfs/rm", map[string]any{"path": "/docs/anidado/nota.txt"}, http.StatusOK)
	vfsCall(t, router, http.MethodPost, "/api/v1/vfs/cat", map[string]any{"path": "/docs/anidado/nota.txt"}, http.StatusBadRequest)
}

func TestVFSRejectsInvalidOperations(t *testing.T) {
	router := newVFSTestRouter(t)

	// No se puede borrar la raíz.
	vfsCall(t, router, http.MethodPost, "/api/v1/vfs/rm", map[string]any{"path": "/"}, http.StatusBadRequest)

	// cd a un directorio inexistente no cambia el cwd.
	vfsCall(t, router, http.MethodPost, "/api/v1/vfs/mkdir", map[string]any{"path": "/tmpvfs"}, http.StatusOK)
	vfsCall(t, router, http.MethodPost, "/api/v1/vfs/cd", map[string]any{"path": "/tmpvfs"}, http.StatusOK)
	vfsCall(t, router, http.MethodPost, "/api/v1/vfs/cd", map[string]any{"path": "/noexiste"}, http.StatusBadRequest)
	cwd := vfsCall(t, router, http.MethodGet, "/api/v1/vfs/cwd", nil, http.StatusOK)
	if cwd["cwd"] != "/tmpvfs" {
		t.Fatalf("el cwd cambió tras un cd inválido: %v", cwd["cwd"])
	}

	// mkdir duplicado devuelve 400 detallado.
	vfsCall(t, router, http.MethodPost, "/api/v1/vfs/mkdir", map[string]any{"path": "/tmpvfs"}, http.StatusBadRequest)

	// rm de un directorio no vacío devuelve 400.
	vfsCall(t, router, http.MethodPost, "/api/v1/vfs/mkdir", map[string]any{"path": "/tmpvfs/hijo"}, http.StatusOK)
	vfsCall(t, router, http.MethodPost, "/api/v1/vfs/rm", map[string]any{"path": "/tmpvfs"}, http.StatusBadRequest)
}
