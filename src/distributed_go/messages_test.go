package distributed

import (
	"net"
	"path/filepath"
	"testing"
	"time"
)

// testCase usa puertos libres y un plazo corto para que las pruebas sean rápidas.
func testCase(t *testing.T) Case {
	t.Helper()
	c, err := LoadCase(filepath.Join("..", "..", "data", "distributed_case.json"))
	if err != nil {
		t.Fatalf("no se pudo leer el caso: %v", err)
	}
	c.TimeoutMs = 300
	for i := range c.Nodes {
		c.Nodes[i].Port = 0
	}
	return c
}

func TestRunInProcessFollowsTheCase(t *testing.T) {
	c := testCase(t)
	result, err := RunInProcess(c)
	if err != nil {
		t.Fatalf("RunInProcess: %v", err)
	}
	if result.FailureStatus != EventTimeout {
		t.Fatalf("estado de falla = %q, se esperaba TIMEOUT", result.FailureStatus)
	}
	want := []struct{ node, event, id string }{
		{"A", EventSend, "m-001"},
		{"B", EventReceive, "m-001"},
		{"B", EventSend, "m-002"},
		{"A", EventReceive, "m-002"},
		{"A", EventSend, "m-003"},
		{"A", EventTimeout, "m-003"},
	}
	if len(result.Trace) != len(want) {
		t.Fatalf("la traza tiene %d eventos, se esperaban %d: %+v", len(result.Trace), len(want), result.Trace)
	}
	for i, w := range want {
		got := result.Trace[i]
		if got.Seq != i+1 || got.Node != w.node || got.Event != w.event || got.MessageID != w.id {
			t.Errorf("evento %d = %+v, se esperaba %+v", i, got, w)
		}
		if i > 0 && got.Lamport <= result.Trace[i-1].Lamport {
			t.Errorf("el reloj de Lamport no crece en el evento %d", i)
		}
	}
	reply := result.Trace[3]
	if reply.InReplyTo != "m-001" || reply.Content != "pong desde B" {
		t.Errorf("respuesta inesperada: %+v", reply)
	}
	timeout := result.Trace[5]
	if timeout.ElapsedMs == nil || *timeout.ElapsedMs < 250 || *timeout.ElapsedMs > 1300 {
		t.Errorf("TIMEOUT fuera del plazo: %+v", timeout.ElapsedMs)
	}
}

func TestRequestReportsErrorWhenNobodyListens(t *testing.T) {
	ln, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	addr := ln.Addr().String()
	ln.Close()

	rec := &Recorder{}
	node := NewNode("A", rec.Add)
	start := time.Now()
	if _, err := node.Request(addr, Message{ID: "x-1", To: "B", Content: "hola"}, time.Second); err == nil {
		t.Fatal("se esperaba un error al enviar a un puerto cerrado")
	}
	if time.Since(start) > 1500*time.Millisecond {
		t.Error("el emisor se bloqueó más que el plazo")
	}
	trace := rec.Ordered()
	if len(trace) != 2 || trace[0].Event != EventSend || trace[1].Event != EventError || trace[1].ElapsedMs == nil {
		t.Fatalf("traza inesperada: %+v", trace)
	}
}

func TestOrderUsesLamportAndNumbersFromOne(t *testing.T) {
	events := []Event{
		{Node: "A", Event: EventReceive, Lamport: 4},
		{Node: "B", Event: EventReceive, Lamport: 2},
		{Node: "A", Event: EventSend, Lamport: 1},
		{Node: "B", Event: EventSend, Lamport: 3},
	}
	ordered := Order(events)
	for i, e := range ordered {
		if e.Lamport != i+1 || e.Seq != i+1 {
			t.Fatalf("orden incorrecto en %d: %+v", i, ordered)
		}
	}
}

func TestCaseHelpers(t *testing.T) {
	c := testCase(t)
	if got := c.Requests("A"); len(got) != 1 || got[0].ID != "m-001" {
		t.Errorf("Requests(A) = %+v", got)
	}
	if got := c.Replies("B"); got["m-001"].ID != "m-002" {
		t.Errorf("Replies(B) = %+v", got)
	}
	if f := c.FailureMessage(); f.ID != "m-003" || f.From != "A" || f.To != "B" {
		t.Errorf("FailureMessage = %+v", f)
	}
	bad := c
	bad.Nodes = bad.Nodes[:1]
	if bad.Check() == nil {
		t.Error("Check debería rechazar un caso con un solo nodo")
	}
}
