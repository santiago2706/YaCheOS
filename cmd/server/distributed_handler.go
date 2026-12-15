package main

import (
	"context"
	"encoding/json"
	"errors"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"sync"
	"time"

	"yacheos/src/distributed_go"
)

// distributedMu evita que dos demostraciones usen los mismos puertos a la vez.
var distributedMu sync.Mutex

type traceValidation struct {
	Valid    *bool    `json:"valid"`
	Problems []string `json:"problems"`
	Note     string   `json:"note,omitempty"`
}

type distributedResponse struct {
	distributed.Result
	Validation traceValidation `json:"validation"`
}

// validateTrace pasa la traza por el oráculo Python (tests_python/distributed_trace.py).
func (h *CoreHandlers) validateTrace(ctx context.Context, trace []distributed.Event) traceValidation {
	python, err := exec.LookPath("python")
	if err != nil {
		if python, err = exec.LookPath("python3"); err != nil {
			return traceValidation{Note: "Python no está disponible; no se pudo validar la traza"}
		}
	}
	file, err := os.CreateTemp("", "yacheos-m6-*.json")
	if err != nil {
		return traceValidation{Note: err.Error()}
	}
	defer os.Remove(file.Name())
	if err := json.NewEncoder(file).Encode(trace); err != nil {
		file.Close()
		return traceValidation{Note: err.Error()}
	}
	file.Close()

	script := filepath.Join(h.baseDir, "tests_python", "distributed_trace.py")
	cmd := exec.CommandContext(ctx, python, script, "--trace", file.Name(),
		"--case", filepath.Join(h.baseDir, "data", "distributed_case.json"))
	output, err := cmd.Output()
	var exitErr *exec.ExitError
	if err != nil && !(errors.As(err, &exitErr) && exitErr.ExitCode() == 1) {
		return traceValidation{Note: "falló el validador: " + err.Error()}
	}
	var v traceValidation
	if err := json.Unmarshal(output, &v); err != nil {
		return traceValidation{Note: "respuesta inválida del validador"}
	}
	if v.Problems == nil {
		v.Problems = []string{}
	}
	return v
}

// HandleDistributedDemo ejecuta los dos nodos de M6 y devuelve su traza validada.
func (h *CoreHandlers) HandleDistributedDemo(w http.ResponseWriter, r *http.Request) {
	w.Header().Set("Content-Type", "application/json")
	if r.Method != http.MethodGet && r.Method != http.MethodPost {
		w.WriteHeader(http.StatusMethodNotAllowed)
		_ = json.NewEncoder(w).Encode(map[string]string{"error": "Método no permitido"})
		return
	}
	c, err := distributed.LoadCase(filepath.Join(h.baseDir, "data", "distributed_case.json"))
	if err != nil {
		w.WriteHeader(http.StatusInternalServerError)
		_ = json.NewEncoder(w).Encode(map[string]string{"error": err.Error()})
		return
	}

	distributedMu.Lock()
	result, err := distributed.RunInProcess(c)
	distributedMu.Unlock()
	if err != nil {
		w.WriteHeader(http.StatusInternalServerError)
		_ = json.NewEncoder(w).Encode(map[string]string{"error": err.Error()})
		return
	}

	ctx, cancel := context.WithTimeout(r.Context(), 20*time.Second)
	defer cancel()
	enc := json.NewEncoder(w)
	enc.SetEscapeHTML(false)
	_ = enc.Encode(distributedResponse{Result: result, Validation: h.validateTrace(ctx, result.Trace)})
}
