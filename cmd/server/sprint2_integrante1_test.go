package main

import (
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"runtime"
	"strings"
	"testing"
	"time"
)

// buildFifteenProcesses construye un lote de 15 procesos para el DoD de T1.4.
func buildFifteenProcesses() []map[string]any {
	processes := make([]map[string]any, 0, 15)
	for i := 1; i <= 15; i++ {
		processes = append(processes, map[string]any{
			"pid":          i,
			"name":         "P" + string(rune('A'+i-1)),
			"arrival_time": (i - 1) / 3,
			"burst_time":   2 + (i % 5),
			"priority":     1 + (i % 4),
			"memory_kb":    64,
		})
	}
	return processes
}

// TestCPUSchedule15ProcessesUnder200ms verifica el DoD de T1.4 con el lote
// exacto de 15 procesos: respuesta < 200 ms y los 15 procesos planificados.
func TestCPUSchedule15ProcessesUnder200ms(t *testing.T) {
	baseDir := resolveBaseDir()
	router := setupRouter(filepath.Join(baseDir, "web"), filepath.Join(baseDir, "data"), baseDir)

	payload, err := json.Marshal(map[string]any{
		"algo":      "FCFS",
		"quantum":   4,
		"processes": buildFifteenProcesses(),
	})
	if err != nil {
		t.Fatalf("no se pudo serializar el lote de 15 procesos: %v", err)
	}

	req := httptest.NewRequest(http.MethodPost, "/api/v1/cpu/schedule", strings.NewReader(string(payload)))
	req.Header.Set("Content-Type", "application/json")
	rr := httptest.NewRecorder()

	start := time.Now()
	router.ServeHTTP(rr, req)
	elapsed := time.Since(start)

	if rr.Code != http.StatusOK {
		t.Fatalf("se esperaba HTTP 200 para 15 procesos, se obtuvo %d: %s", rr.Code, rr.Body.String())
	}
	if elapsed > 200*time.Millisecond {
		t.Errorf("la latencia total %v supera el límite DoD de 200 ms", elapsed)
	}

	var result struct {
		Algorithm   string           `json:"algorithm"`
		Processes   []map[string]any `json:"processes"`
		LatencyMS   float64          `json:"latency_ms"`
		AverageWait float64          `json:"average_waiting_time"`
	}
	if err := json.Unmarshal(rr.Body.Bytes(), &result); err != nil {
		t.Fatalf("respuesta JSON inválida: %v", err)
	}
	if len(result.Processes) != 15 {
		t.Errorf("se esperaban 15 procesos planificados, se obtuvieron %d", len(result.Processes))
	}
	if result.Algorithm != "FCFS" {
		t.Errorf("se esperaba algorithm FCFS, se obtuvo %q", result.Algorithm)
	}
	if result.LatencyMS < 0 || result.LatencyMS >= 200 {
		t.Errorf("latency_ms reportado fuera de rango: %v", result.LatencyMS)
	}
	if result.AverageWait < 0 {
		t.Errorf("average_waiting_time inválido: %v", result.AverageWait)
	}
}

// TestCPUScheduleFailingCBinaryReturns400 verifica que un fallo del motor C
// produzca HTTP 400 detallado y que el servidor siga respondiendo (sin panic).
func TestCPUScheduleFailingCBinaryReturns400(t *testing.T) {
	if runtime.GOOS == "windows" {
		t.Skip("el motor C falso es un script #!/bin/sh; Windows no puede ejecutarlo (CI lo cubre en Linux)")
	}
	baseDir := t.TempDir()
	binDir := filepath.Join(baseDir, "bin")
	if err := os.MkdirAll(binDir, 0o755); err != nil {
		t.Fatalf("no se pudo crear bin/: %v", err)
	}
	fake := filepath.Join(binDir, "scheduler")
	script := "#!/bin/sh\necho 'fallo simulado del motor C' >&2\nexit 3\n"
	if err := os.WriteFile(fake, []byte(script), 0o755); err != nil {
		t.Fatalf("no se pudo escribir el binario falso: %v", err)
	}

	h := NewCoreHandlers(baseDir)
	body := `{"algo":"FCFS","processes":[{"pid":1,"name":"A","arrival_time":0,"burst_time":3}]}`

	for attempt := 1; attempt <= 2; attempt++ {
		req := httptest.NewRequest(http.MethodPost, "/api/v1/cpu/schedule", strings.NewReader(body))
		rr := httptest.NewRecorder()
		h.HandleCPUSchedule(rr, req)

		if rr.Code != http.StatusBadRequest {
			t.Fatalf("intento %d: se esperaba HTTP 400, se obtuvo %d: %s", attempt, rr.Code, rr.Body.String())
		}

		var payload map[string]any
		if err := json.Unmarshal(rr.Body.Bytes(), &payload); err != nil {
			t.Fatalf("intento %d: respuesta no es JSON: %s", attempt, rr.Body.String())
		}
		if payload["error"] == "" || payload["error"] == nil {
			t.Errorf("intento %d: falta el campo error", attempt)
		}
		details, _ := payload["details"].(string)
		if !strings.Contains(details, "fallo simulado del motor C") {
			t.Errorf("intento %d: details no incluye el stderr del motor C: %q", attempt, details)
		}
		if code, ok := payload["exit_code"].(float64); !ok || code != 3 {
			t.Errorf("intento %d: se esperaba exit_code 3, se obtuvo %v", attempt, payload["exit_code"])
		}
	}
}

// TestCPUScheduleMissingCBinaryReturns400 verifica el mensaje accionable cuando
// el binario C no está compilado, sin romper el servidor.
func TestCPUScheduleMissingCBinaryReturns400(t *testing.T) {
	baseDir := t.TempDir()
	h := NewCoreHandlers(baseDir)
	body := `{"algo":"FCFS","processes":[{"pid":1,"name":"A","arrival_time":0,"burst_time":3}]}`

	req := httptest.NewRequest(http.MethodPost, "/api/v1/cpu/schedule", strings.NewReader(body))
	rr := httptest.NewRecorder()
	h.HandleCPUSchedule(rr, req)

	if rr.Code != http.StatusBadRequest {
		t.Fatalf("se esperaba HTTP 400, se obtuvo %d: %s", rr.Code, rr.Body.String())
	}
	bodyText := rr.Body.String()
	if !strings.Contains(bodyText, "make") || !strings.Contains(bodyText, "exit_code") {
		t.Errorf("el error debe indicar cómo compilar y el exit_code: %s", bodyText)
	}
}
