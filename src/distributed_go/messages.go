// Package distributed implementa el paso de mensajes entre dos nodos de M6.
//
// Cada nodo tiene su propio socket TCP en localhost y un reloj lógico de
// Lamport. Los mensajes viajan como una línea JSON. Como los nodos no comparten
// reloj, la traza final se ordena con el reloj de Lamport: un evento que causa
// otro siempre tiene un valor menor.
package distributed

import (
	"bufio"
	"encoding/json"
	"errors"
	"fmt"
	"net"
	"os"
	"sort"
	"strconv"
	"sync"
	"time"
)

// Tipos de evento y de mensaje que acepta el validador del oráculo.
const (
	EventSend    = "SEND"
	EventReceive = "RECEIVE"
	EventTimeout = "TIMEOUT"
	EventError   = "ERROR"

	TypeRequest = "REQUEST"
	TypeReply   = "REPLY"
)

// NodeSpec es la dirección de un nodo en el caso de prueba.
type NodeSpec struct {
	ID   string `json:"id"`
	Host string `json:"host"`
	Port int    `json:"port"`
}

// Address devuelve host:puerto.
func (n NodeSpec) Address() string {
	return net.JoinHostPort(n.Host, strconv.Itoa(n.Port))
}

// Message es lo que un nodo envía a otro.
type Message struct {
	ID        string `json:"message_id"`
	From      string `json:"from"`
	To        string `json:"to"`
	Type      string `json:"type"`
	InReplyTo string `json:"in_reply_to,omitempty"`
	Content   string `json:"content,omitempty"`
	Lamport   int    `json:"lamport,omitempty"`
}

// Failure describe el caso en que el destino deja de responder.
type Failure struct {
	StoppedNode    string `json:"stopped_node"`
	MessageID      string `json:"message_id"`
	From           string `json:"from"`
	To             string `json:"to"`
	ExpectedStatus string `json:"expected_status"`
}

// Case es el contrato de data/distributed_case.json.
type Case struct {
	Description string     `json:"description"`
	TimeoutMs   int        `json:"timeout_ms"`
	Nodes       []NodeSpec `json:"nodes"`
	Exchanges   []Message  `json:"exchanges"`
	FailureCase Failure    `json:"failure_case"`
}

// LoadCase lee y revisa el caso de prueba.
func LoadCase(path string) (Case, error) {
	var c Case
	data, err := os.ReadFile(path)
	if err != nil {
		return c, err
	}
	if err := json.Unmarshal(data, &c); err != nil {
		return c, fmt.Errorf("caso inválido: %w", err)
	}
	return c, c.Check()
}

// Check valida lo mínimo para poder ejecutar el caso.
func (c Case) Check() error {
	if c.TimeoutMs <= 0 {
		return errors.New("timeout_ms debe ser positivo")
	}
	if len(c.Nodes) != 2 || c.Nodes[0].ID == c.Nodes[1].ID {
		return errors.New("el caso necesita exactamente dos nodos distintos")
	}
	if c.FailureCase.MessageID == "" || c.FailureCase.StoppedNode == "" {
		return errors.New("falta el caso de falla")
	}
	return nil
}

// Node devuelve la especificación del nodo con ese identificador.
func (c Case) Node(id string) (NodeSpec, error) {
	for _, n := range c.Nodes {
		if n.ID == id {
			return n, nil
		}
	}
	return NodeSpec{}, fmt.Errorf("nodo desconocido %q", id)
}

// Timeout devuelve el plazo de espera del caso.
func (c Case) Timeout() time.Duration {
	return time.Duration(c.TimeoutMs) * time.Millisecond
}

// Event es una línea de la traza.
type Event struct {
	Seq       int    `json:"seq"`
	Node      string `json:"node"`
	Event     string `json:"event"`
	MessageID string `json:"message_id"`
	From      string `json:"from"`
	To        string `json:"to"`
	Type      string `json:"type,omitempty"`
	InReplyTo string `json:"in_reply_to,omitempty"`
	Content   string `json:"content,omitempty"`
	ElapsedMs *int   `json:"elapsed_ms,omitempty"`
	Detail    string `json:"detail,omitempty"`
	Lamport   int    `json:"lamport"`
}

func eventFor(kind, node string, m Message, clock int) Event {
	return Event{Node: node, Event: kind, MessageID: m.ID, From: m.From, To: m.To, Type: m.Type,
		InReplyTo: m.InReplyTo, Content: m.Content, Lamport: clock}
}

// Recorder junta eventos de uno o varios nodos de forma segura.
type Recorder struct {
	mu     sync.Mutex
	events []Event
}

// Add guarda un evento.
func (r *Recorder) Add(e Event) {
	r.mu.Lock()
	r.events = append(r.events, e)
	r.mu.Unlock()
}

// Ordered devuelve la traza ordenada por reloj de Lamport, con seq desde 1.
func (r *Recorder) Ordered() []Event {
	r.mu.Lock()
	events := append([]Event(nil), r.events...)
	r.mu.Unlock()
	return Order(events)
}

// Order ordena eventos por (Lamport, nodo) y numera seq.
func Order(events []Event) []Event {
	sorted := append([]Event(nil), events...)
	sort.SliceStable(sorted, func(i, j int) bool {
		if sorted[i].Lamport != sorted[j].Lamport {
			return sorted[i].Lamport < sorted[j].Lamport
		}
		return sorted[i].Node < sorted[j].Node
	})
	for i := range sorted {
		sorted[i].Seq = i + 1
	}
	return sorted
}

// Node es un participante con su reloj lógico.
type Node struct {
	ID    string
	mu    sync.Mutex
	clock int
	emit  func(Event)
}

// NewNode crea un nodo que informa sus eventos con emit.
func NewNode(id string, emit func(Event)) *Node {
	return &Node{ID: id, emit: emit}
}

// tick avanza el reloj; con remote > 0 aplica la regla de recepción de Lamport.
func (n *Node) tick(remote int) int {
	n.mu.Lock()
	defer n.mu.Unlock()
	if remote > n.clock {
		n.clock = remote
	}
	n.clock++
	return n.clock
}

func (n *Node) record(kind string, m Message, clock int, mutate func(*Event)) {
	e := eventFor(kind, n.ID, m, clock)
	if mutate != nil {
		mutate(&e)
	}
	n.emit(e)
}

// Request envía m por TCP y espera la respuesta en la misma conexión hasta timeout.
// Registra SEND y luego RECEIVE, TIMEOUT o ERROR. Nunca se bloquea más que timeout.
func (n *Node) Request(addr string, m Message, timeout time.Duration) (*Message, error) {
	m.From, m.Type = n.ID, TypeRequest
	m.Lamport = n.tick(0)
	n.record(EventSend, m, m.Lamport, nil)
	start := time.Now()
	deadline := start.Add(timeout)

	fail := func(err error) (*Message, error) {
		elapsed := int(time.Since(start).Milliseconds())
		var ne net.Error
		kind := EventError
		if errors.As(err, &ne) && ne.Timeout() {
			kind = EventTimeout
		}
		n.record(kind, m, n.tick(0), func(e *Event) {
			e.Type, e.Content, e.InReplyTo = "", "", ""
			e.ElapsedMs = &elapsed
			e.Detail = err.Error()
		})
		return nil, err
	}

	conn, err := net.DialTimeout("tcp", addr, timeout)
	if err != nil {
		return fail(err)
	}
	defer conn.Close()
	if err := conn.SetDeadline(deadline); err != nil {
		return fail(err)
	}
	if err := writeMessage(conn, m); err != nil {
		return fail(err)
	}
	reply, err := readMessage(bufio.NewReader(conn))
	if err != nil {
		return fail(err)
	}
	n.record(EventReceive, reply, n.tick(reply.Lamport), nil)
	return &reply, nil
}

// Serve atiende hasta maxRequests pedidos y luego deja de responder, simulando
// que el nodo se detuvo: el socket sigue abierto, pero nadie contesta.
// replies indica qué responder a cada pedido (por in_reply_to).
func (n *Node) Serve(ln net.Listener, maxRequests int, replies map[string]Message) error {
	for served := 0; served < maxRequests; served++ {
		conn, err := ln.Accept()
		if err != nil {
			return err
		}
		if err := n.answer(conn, replies); err != nil {
			return err
		}
	}
	return nil
}

func (n *Node) answer(conn net.Conn, replies map[string]Message) error {
	defer conn.Close()
	_ = conn.SetDeadline(time.Now().Add(5 * time.Second))
	request, err := readMessage(bufio.NewReader(conn))
	if err != nil {
		return err
	}
	n.record(EventReceive, request, n.tick(request.Lamport), nil)
	reply, ok := replies[request.ID]
	if !ok {
		reply = Message{ID: request.ID + "-r", Content: "recibido"}
	}
	reply.From, reply.To, reply.Type, reply.InReplyTo = n.ID, request.From, TypeReply, request.ID
	reply.Lamport = n.tick(0)
	n.record(EventSend, reply, reply.Lamport, nil)
	return writeMessage(conn, reply)
}

func writeMessage(conn net.Conn, m Message) error {
	data, err := json.Marshal(m)
	if err != nil {
		return err
	}
	_, err = conn.Write(append(data, '\n'))
	return err
}

func readMessage(r *bufio.Reader) (Message, error) {
	var m Message
	line, err := r.ReadBytes('\n')
	if err != nil {
		return m, err
	}
	if err := json.Unmarshal(line, &m); err != nil {
		return m, fmt.Errorf("mensaje inválido: %w", err)
	}
	if m.ID == "" || m.From == "" || m.To == "" {
		return m, errors.New("mensaje incompleto")
	}
	return m, nil
}

// Requests devuelve los pedidos del caso que hace el nodo cliente, en orden.
func (c Case) Requests(client string) []Message {
	var out []Message
	for _, m := range c.Exchanges {
		if m.Type == TypeRequest && m.From == client {
			out = append(out, m)
		}
	}
	return out
}

// Replies devuelve las respuestas del caso indexadas por el pedido que responden.
func (c Case) Replies(server string) map[string]Message {
	out := map[string]Message{}
	for _, m := range c.Exchanges {
		if m.Type == TypeReply && m.From == server {
			out[m.InReplyTo] = m
		}
	}
	return out
}

// FailureMessage es el pedido que se envía cuando el destino ya no responde.
func (c Case) FailureMessage() Message {
	f := c.FailureCase
	return Message{ID: f.MessageID, From: f.From, To: f.To, Type: TypeRequest,
		Content: "¿sigues ahí? (" + f.StoppedNode + " detenido)"}
}

// RunClient ejecuta el lado cliente del caso: los pedidos normales y luego el de falla.
// Devuelve el estado final del pedido de falla ("TIMEOUT", "ERROR" o "OK").
func RunClient(c Case, n *Node, serverAddr string) (string, error) {
	for _, m := range c.Requests(n.ID) {
		if _, err := n.Request(serverAddr, m, c.Timeout()); err != nil {
			return "", fmt.Errorf("el intercambio %s falló: %w", m.ID, err)
		}
	}
	_, err := n.Request(serverAddr, c.FailureMessage(), c.Timeout())
	if err == nil {
		return "OK", nil
	}
	var ne net.Error
	if errors.As(err, &ne) && ne.Timeout() {
		return EventTimeout, nil
	}
	return EventError, nil
}

// Result es lo que devuelve una demostración completa.
type Result struct {
	Description   string     `json:"description"`
	Mode          string     `json:"mode"`
	Nodes         []NodeSpec `json:"nodes"`
	TimeoutMs     int        `json:"timeout_ms"`
	StoppedNode   string     `json:"stopped_node"`
	FailureStatus string     `json:"failure_status"`
	Trace         []Event    `json:"trace"`
}

// listen abre el puerto del nodo; si está ocupado, usa uno libre y lo informa.
func listen(spec NodeSpec) (net.Listener, NodeSpec, error) {
	ln, err := net.Listen("tcp", spec.Address())
	if err != nil {
		ln, err = net.Listen("tcp", net.JoinHostPort(spec.Host, "0"))
		if err != nil {
			return nil, spec, err
		}
	}
	spec.Port = ln.Addr().(*net.TCPAddr).Port
	return ln, spec, nil
}

// RunInProcess ejecuta los dos nodos dentro del mismo programa, cada uno con su
// propio socket TCP. Lo usa el servidor web para mostrar la traza en la terminal.
func RunInProcess(c Case) (Result, error) {
	if err := c.Check(); err != nil {
		return Result{}, err
	}
	client, server := c.FailureCase.From, c.FailureCase.StoppedNode
	serverSpec, err := c.Node(server)
	if err != nil {
		return Result{}, err
	}
	ln, serverSpec, err := listen(serverSpec)
	if err != nil {
		return Result{}, err
	}
	defer ln.Close()

	rec := &Recorder{}
	serverNode, clientNode := NewNode(server, rec.Add), NewNode(client, rec.Add)
	done := make(chan error, 1)
	go func() { done <- serverNode.Serve(ln, len(c.Requests(client)), c.Replies(server)) }()

	status, err := RunClient(c, clientNode, serverSpec.Address())
	if err != nil {
		return Result{}, err
	}
	if serveErr := <-done; serveErr != nil {
		return Result{}, serveErr
	}
	nodes := []NodeSpec{}
	for _, n := range c.Nodes {
		if n.ID == server {
			n = serverSpec
		}
		nodes = append(nodes, n)
	}
	return Result{Description: c.Description, Mode: "dos nodos con sockets TCP propios", Nodes: nodes,
		TimeoutMs: c.TimeoutMs, StoppedNode: server, FailureStatus: status, Trace: rec.Ordered()}, nil
}
