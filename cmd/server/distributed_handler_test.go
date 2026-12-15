package main

import (
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"os/exec"
	"path/filepath"
	"testing"
)

func TestDistributedDemoEndpointReturnsValidatedTrace(t *testing.T) {
	baseDir := resolveBaseDir()
	router := setupRouter(filepath.Join(baseDir, "web"), filepath.Join(baseDir, "data"), baseDir)
	rr := httptest.NewRecorder()
	router.ServeHTTP(rr, httptest.NewRequest(http.MethodGet, "/api/v1/distributed/demo", nil))
	if rr.Code != http.StatusOK {
		t.Fatalf("estado HTTP %d: %s", rr.Code, rr.Body.String())
	}
	var body distributedResponse
	if err := json.Unmarshal(rr.Body.Bytes(), &body); err != nil {
		t.Fatalf("JSON inválido: %v", err)
	}
	if body.FailureStatus != "TIMEOUT" || len(body.Trace) != 6 {
		t.Fatalf("resultado inesperado: estado=%s eventos=%d", body.FailureStatus, len(body.Trace))
	}
	if last := body.Trace[5]; last.Event != "TIMEOUT" || last.Node != "A" || last.ElapsedMs == nil {
		t.Fatalf("el último evento debería ser el TIMEOUT de A: %+v", last)
	}
	_, errPython := exec.LookPath("python")
	_, errPython3 := exec.LookPath("python3")
	if errPython == nil || errPython3 == nil {
		if body.Validation.Valid == nil || !*body.Validation.Valid {
			t.Fatalf("el oráculo rechazó la traza: %+v", body.Validation)
		}
	}
}

func TestDistributedDemoRejectsOtherMethods(t *testing.T) {
	baseDir := resolveBaseDir()
	router := setupRouter(filepath.Join(baseDir, "web"), filepath.Join(baseDir, "data"), baseDir)
	rr := httptest.NewRecorder()
	router.ServeHTTP(rr, httptest.NewRequest(http.MethodDelete, "/api/v1/distributed/demo", nil))
	if rr.Code != http.StatusMethodNotAllowed {
		t.Fatalf("se esperaba 405, llegó %d", rr.Code)
	}
}
