package main

// S3.3 - Comandos VFS en la terminal web (Rol 1 - Go).
//
// Cada servidor mantiene una imagen de disco virtual propia (creada por el
// motor C de S3.2) y un directorio de trabajo por sesión. Los comandos de la
// terminal (ls, mkdir, cd, cat, rm) se traducen a llamadas a vfs_cli, que
// persiste los cambios en la imagen. La persistencia dura lo que dura el
// proceso del servidor, tal como pide el DoD ("sesión activa").

import (
	"bytes"
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"net/http"
	"os"
	"os/exec"
	"path"
	"strings"
	"time"
	"unicode/utf8"
)

const vfsCommandTimeout = 5 * time.Second

type vfsRequest struct {
	Path    string `json:"path"`
	Content string `json:"content"`
}

type vfsCLIStore struct {
	handlers *CoreHandlers
}

func (s vfsCLIStore) ReadFile(filePath string) ([]byte, error) {
	h := s.handlers
	h.vfsMu.RLock()
	initialized := h.vfsImage != ""
	h.vfsMu.RUnlock()
	if !initialized {
		h.vfsMu.Lock()
		err := h.ensureVFSLocked()
		h.vfsMu.Unlock()
		if err != nil {
			return nil, err
		}
	}

	h.vfsMu.RLock()
	payload, err := h.execVFSLocked("cat", filePath)
	h.vfsMu.RUnlock()
	if err != nil {
		return nil, err
	}
	if encoding, _ := payload["encoding"].(string); encoding != "utf-8" {
		return nil, errors.New("el editor solo puede abrir archivos UTF-8")
	}
	content, ok := payload["content"].(string)
	if !ok {
		return nil, errors.New("respuesta inválida del motor VFS: falta content")
	}
	return []byte(content), nil
}

func (s vfsCLIStore) WriteFile(filePath string, content []byte) (resultErr error) {
	if !utf8.Valid(content) {
		return errors.New("el contenido del editor no es texto UTF-8 válido")
	}
	if bytes.IndexByte(content, 0) >= 0 {
		return errors.New("el editor no admite caracteres NUL")
	}

	tempFile, err := os.CreateTemp("", "yacheos_editor_*.txt")
	if err != nil {
		return fmt.Errorf("no se pudo crear el archivo temporal del editor: %w", err)
	}
	tempPath := tempFile.Name()
	defer func() {
		if err := os.Remove(tempPath); err != nil && !errors.Is(err, os.ErrNotExist) {
			resultErr = errors.Join(resultErr, fmt.Errorf("no se pudo eliminar el archivo temporal del editor: %w", err))
		}
	}()
	if _, err := tempFile.Write(content); err != nil {
		_ = tempFile.Close()
		return fmt.Errorf("no se pudo escribir el archivo temporal del editor: %w", err)
	}
	if err := tempFile.Close(); err != nil {
		return fmt.Errorf("no se pudo cerrar el archivo temporal del editor: %w", err)
	}

	h := s.handlers
	h.vfsMu.Lock()
	defer h.vfsMu.Unlock()
	if err := h.ensureVFSLocked(); err != nil {
		return err
	}
	_, err = h.execVFSLocked("write", filePath, "--file", tempPath)
	return err
}

// ensureVFSLocked prepara la imagen y el directorio de trabajo de la sesión.
// El llamador debe mantener h.vfsMu.
func (h *CoreHandlers) ensureVFSLocked() error {
	if h.vfsImage != "" {
		return nil
	}
	dir, err := os.MkdirTemp("", "yacheos_vfs_")
	if err != nil {
		return fmt.Errorf("no se pudo crear el directorio temporal del VFS: %w", err)
	}
	h.vfsDir = dir
	h.vfsImage = path.Join(dir, "vfs.img")
	h.vfsCwd = "/"

	payload, err := h.execVFSLocked("init")
	if err != nil {
		return err
	}
	if ok, _ := payload["ok"].(bool); !ok {
		return fmt.Errorf("el motor VFS no pudo inicializar la imagen")
	}
	return nil
}

// execVFSLocked ejecuta vfs_cli sobre la imagen activa. El llamador debe
// mantener h.vfsMu para serializar las operaciones que modifican la imagen.
func (h *CoreHandlers) execVFSLocked(args ...string) (map[string]any, error) {
	binary := h.findBinary("vfs_cli")
	if binary == "" {
		return nil, errors.New("motor VFS no disponible: compila src/core_c con 'make -C src/core_c'")
	}

	ctx, cancel := context.WithTimeout(context.Background(), vfsCommandTimeout)
	defer cancel()

	fullArgs := append([]string{"--image", h.vfsImage}, args...)
	cmd := exec.CommandContext(ctx, binary, fullArgs...)
	var stdout, stderr bytes.Buffer
	cmd.Stdout = &stdout
	cmd.Stderr = &stderr

	runErr := cmd.Run()

	var payload map[string]any
	if runErr != nil {
		if json.Unmarshal(stderr.Bytes(), &payload) == nil {
			message, _ := payload["message"].(string)
			if message == "" {
				message = strings.TrimSpace(stderr.String())
			}
			return payload, errors.New(message)
		}
		if ctx.Err() == context.DeadlineExceeded {
			return nil, errors.New("el motor VFS excedió el tiempo de espera")
		}
		return nil, fmt.Errorf("fallo del motor VFS: %v", runErr)
	}

	if err := json.Unmarshal(stdout.Bytes(), &payload); err != nil {
		return nil, fmt.Errorf("respuesta inválida del motor VFS: %w", err)
	}
	if ok, _ := payload["ok"].(bool); !ok {
		return payload, errors.New("operación VFS rechazada")
	}
	// La ruta de la imagen es un detalle interno del servidor.
	delete(payload, "image")
	return payload, nil
}

// resolveVFSPath convierte una ruta relativa en absoluta dentro del VFS.
func resolveVFSPath(cwd, input string) string {
	p := strings.TrimSpace(input)
	if p == "" || p == "~" {
		return "/"
	}
	if strings.HasPrefix(p, "~") {
		p = strings.TrimPrefix(p, "~")
		if p == "" {
			p = "/"
		}
	}
	if !strings.HasPrefix(p, "/") {
		p = path.Join(cwd, p)
	} else {
		p = path.Clean(p)
	}
	if p == "." || p == "" {
		return "/"
	}
	if !strings.HasPrefix(p, "/") {
		p = "/" + p
	}
	return p
}

func writeJSON(w http.ResponseWriter, status int, payload any) {
	w.Header().Set("Content-Type", "application/json")
	w.WriteHeader(status)
	_ = json.NewEncoder(w).Encode(payload)
}

func vfsError(w http.ResponseWriter, err error) {
	writeJSON(w, http.StatusBadRequest, map[string]any{"ok": false, "message": err.Error()})
}

// readVFSRequest acepta JSON en el cuerpo o ?path= en la URL.
func readVFSRequest(r *http.Request) vfsRequest {
	var req vfsRequest
	if r.Body != nil {
		_ = json.NewDecoder(r.Body).Decode(&req)
	}
	if req.Path == "" {
		req.Path = r.URL.Query().Get("path")
	}
	return req
}

// HandleVFSCwd devuelve el directorio de trabajo actual de la sesión.
func (h *CoreHandlers) HandleVFSCwd(w http.ResponseWriter, r *http.Request) {
	h.vfsMu.Lock()
	defer h.vfsMu.Unlock()
	if err := h.ensureVFSLocked(); err != nil {
		vfsError(w, err)
		return
	}
	writeJSON(w, http.StatusOK, map[string]any{"ok": true, "cwd": h.vfsCwd})
}

// HandleVFSList lista el contenido de un directorio (por defecto el actual).
func (h *CoreHandlers) HandleVFSList(w http.ResponseWriter, r *http.Request) {
	req := readVFSRequest(r)

	h.vfsMu.Lock()
	defer h.vfsMu.Unlock()
	if err := h.ensureVFSLocked(); err != nil {
		vfsError(w, err)
		return
	}

	target := h.vfsCwd
	if req.Path != "" {
		target = resolveVFSPath(h.vfsCwd, req.Path)
	}
	payload, err := h.execVFSLocked("ls", target)
	if err != nil {
		vfsError(w, err)
		return
	}
	payload["cwd"] = h.vfsCwd
	writeJSON(w, http.StatusOK, payload)
}

// HandleVFSCd cambia el directorio de trabajo validando que exista.
func (h *CoreHandlers) HandleVFSCd(w http.ResponseWriter, r *http.Request) {
	req := readVFSRequest(r)

	h.vfsMu.Lock()
	defer h.vfsMu.Unlock()
	if err := h.ensureVFSLocked(); err != nil {
		vfsError(w, err)
		return
	}

	target := resolveVFSPath(h.vfsCwd, req.Path)
	payload, err := h.execVFSLocked("ls", target)
	if err != nil {
		vfsError(w, err)
		return
	}
	h.vfsCwd = target
	payload["cwd"] = h.vfsCwd
	writeJSON(w, http.StatusOK, payload)
}

// HandleVFSMkdir crea un directorio.
func (h *CoreHandlers) HandleVFSMkdir(w http.ResponseWriter, r *http.Request) {
	req := readVFSRequest(r)

	h.vfsMu.Lock()
	defer h.vfsMu.Unlock()
	if err := h.ensureVFSLocked(); err != nil {
		vfsError(w, err)
		return
	}

	target := resolveVFSPath(h.vfsCwd, req.Path)
	payload, err := h.execVFSLocked("mkdir", target)
	if err != nil {
		vfsError(w, err)
		return
	}
	payload["cwd"] = h.vfsCwd
	writeJSON(w, http.StatusOK, payload)
}

// HandleVFSCat lee un archivo del VFS.
func (h *CoreHandlers) HandleVFSCat(w http.ResponseWriter, r *http.Request) {
	req := readVFSRequest(r)

	h.vfsMu.Lock()
	defer h.vfsMu.Unlock()
	if err := h.ensureVFSLocked(); err != nil {
		vfsError(w, err)
		return
	}

	target := resolveVFSPath(h.vfsCwd, req.Path)
	payload, err := h.execVFSLocked("cat", target)
	if err != nil {
		vfsError(w, err)
		return
	}
	payload["cwd"] = h.vfsCwd
	writeJSON(w, http.StatusOK, payload)
}

// HandleVFSWrite crea o sobrescribe un archivo de texto en el VFS.
func (h *CoreHandlers) HandleVFSWrite(w http.ResponseWriter, r *http.Request) {
	req := readVFSRequest(r)

	h.vfsMu.Lock()
	defer h.vfsMu.Unlock()
	if err := h.ensureVFSLocked(); err != nil {
		vfsError(w, err)
		return
	}

	target := resolveVFSPath(h.vfsCwd, req.Path)
	payload, err := h.execVFSLocked("write", target, "--content", req.Content)
	if err != nil {
		vfsError(w, err)
		return
	}
	payload["cwd"] = h.vfsCwd
	writeJSON(w, http.StatusOK, payload)
}

// HandleVFSRm elimina un archivo o un directorio vacío.
func (h *CoreHandlers) HandleVFSRm(w http.ResponseWriter, r *http.Request) {
	req := readVFSRequest(r)

	h.vfsMu.Lock()
	defer h.vfsMu.Unlock()
	if err := h.ensureVFSLocked(); err != nil {
		vfsError(w, err)
		return
	}

	target := resolveVFSPath(h.vfsCwd, req.Path)
	if target == "/" {
		vfsError(w, errors.New("rm: no se puede eliminar el directorio raíz"))
		return
	}
	payload, err := h.execVFSLocked("rm", target)
	if err != nil {
		vfsError(w, err)
		return
	}
	payload["cwd"] = h.vfsCwd
	writeJSON(w, http.StatusOK, payload)
}

func (h *CoreHandlers) resolveEditorPath(input string) (string, error) {
	h.vfsMu.Lock()
	defer h.vfsMu.Unlock()
	if err := h.ensureVFSLocked(); err != nil {
		return "", err
	}
	return resolveVFSPath(h.vfsCwd, input), nil
}

// HandleVFSEditorOpen abre un archivo de texto desde la imagen compartida del VFS.
func (h *CoreHandlers) HandleVFSEditorOpen(w http.ResponseWriter, r *http.Request) {
	req := readVFSRequest(r)
	if strings.TrimSpace(req.Path) == "" {
		vfsError(w, errors.New("se requiere la ruta del archivo"))
		return
	}
	target, err := h.resolveEditorPath(req.Path)
	if err != nil {
		vfsError(w, err)
		return
	}
	content, err := h.vfsEditor.Open(target)
	if err != nil {
		vfsError(w, err)
		return
	}
	writeJSON(w, http.StatusOK, map[string]any{"ok": true, "path": target, "content": content})
}

// HandleVFSEditorSave crea o sobrescribe un archivo de texto en el VFS.
func (h *CoreHandlers) HandleVFSEditorSave(w http.ResponseWriter, r *http.Request) {
	req := readVFSRequest(r)
	if strings.TrimSpace(req.Path) == "" {
		vfsError(w, errors.New("se requiere la ruta del archivo"))
		return
	}
	target, err := h.resolveEditorPath(req.Path)
	if err != nil {
		vfsError(w, err)
		return
	}
	if err := h.vfsEditor.Save(target, req.Content); err != nil {
		vfsError(w, err)
		return
	}
	writeJSON(w, http.StatusOK, map[string]any{
		"ok":            true,
		"path":          target,
		"bytes_written": len(req.Content),
	})
}
