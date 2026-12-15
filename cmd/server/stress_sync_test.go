package main

import (
	"encoding/json"
	"fmt"
	"net/http"
	"net/http/httptest"
	"path/filepath"
	"sync"
	"testing"
)

func TestSyncAPIStressReturnsEventsAndAnalysis(t *testing.T) {
	base := resolveBaseDir()
	router := setupRouter(filepath.Join(base, "web"), filepath.Join(base, "data"), base)

	reset := httptest.NewRecorder()
	router.ServeHTTP(reset, httptest.NewRequest(http.MethodGet, "/api/v1/sync/step?action=reset", nil))
	if reset.Code != http.StatusOK {
		t.Fatalf("reset status %d: %s", reset.Code, reset.Body.String())
	}

	cancelled := httptest.NewRecorder()
	router.ServeHTTP(cancelled, httptest.NewRequest(http.MethodGet, "/api/v1/sync/step?action=consume", nil))
	if cancelled.Code != http.StatusOK {
		t.Fatalf("empty-buffer consume status %d: %s", cancelled.Code, cancelled.Body.String())
	}

	const requests = 64
	var wg sync.WaitGroup
	errs := make(chan error, requests)
	for i := 0; i < requests; i++ {
		action := "produce"
		if i%2 == 1 {
			action = "consume"
		}
		wg.Add(1)
		go func(action string) {
			defer wg.Done()
			recorder := httptest.NewRecorder()
			router.ServeHTTP(recorder, httptest.NewRequest(http.MethodGet, "/api/v1/sync/step?action="+action, nil))
			if recorder.Code != http.StatusOK {
				errs <- fmt.Errorf("%s returned %d: %s", action, recorder.Code, recorder.Body.String())
				return
			}
			var payload map[string]any
			if err := json.Unmarshal(recorder.Body.Bytes(), &payload); err != nil {
				errs <- fmt.Errorf("%s returned invalid JSON: %w", action, err)
			}
		}(action)
	}
	wg.Wait()
	close(errs)
	for err := range errs {
		t.Error(err)
	}

	status := httptest.NewRecorder()
	router.ServeHTTP(status, httptest.NewRequest(http.MethodGet, "/api/v1/sync/status", nil))
	if status.Code != http.StatusOK {
		t.Fatalf("status endpoint returned %d: %s", status.Code, status.Body.String())
	}
	var response struct {
		ProdCons struct {
			Events []struct {
				Action string `json:"action"`
			} `json:"events"`
			Analysis struct {
				BlockEvents     int `json:"block_events"`
				CancelledEvents int `json:"cancelled_events"`
				PendingWaiters  []struct {
					Actor string `json:"actor"`
					Count int    `json:"count"`
				} `json:"pending_waiters"`
			} `json:"analysis"`
		} `json:"prod_cons"`
	}
	if err := json.Unmarshal(status.Body.Bytes(), &response); err != nil {
		t.Fatal(err)
	}
	if len(response.ProdCons.Events) == 0 {
		t.Fatal("server did not return synchronization events")
	}
	if response.ProdCons.Analysis.BlockEvents == 0 || response.ProdCons.Analysis.CancelledEvents == 0 {
		t.Fatalf("server did not return blocking analysis: %+v", response.ProdCons.Analysis)
	}
	if len(response.ProdCons.Analysis.PendingWaiters) != 0 {
		t.Fatalf("request waiters remained pending: %+v", response.ProdCons.Analysis.PendingWaiters)
	}
}
