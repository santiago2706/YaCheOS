// Comando node: ejecuta los nodos de M6 como procesos separados.
//
//	go run ./cmd/node demo                 # lanza B y A como dos procesos y muestra la traza
//	go run ./cmd/node demo -trace-only     # solo la traza, para el validador Python
//	go run ./cmd/node serve -id B          # un nodo que responde y luego se detiene
//	go run ./cmd/node client -id A -to 127.0.0.1:9102
package main

import (
	"bufio"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io"
	"net"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"time"

	"yacheos/src/distributed_go"
)

func main() {
	if len(os.Args) < 2 {
		usage()
		os.Exit(2)
	}
	var err error
	switch os.Args[1] {
	case "serve":
		err = serve(os.Args[2:])
	case "client":
		err = client(os.Args[2:])
	case "demo":
		err = demo(os.Args[2:])
	default:
		usage()
		os.Exit(2)
	}
	if err != nil {
		fmt.Fprintln(os.Stderr, "error:", err)
		os.Exit(1)
	}
}

func usage() {
	fmt.Fprintln(os.Stderr, "uso: node <demo|serve|client> [opciones]")
}

func defaultCase() string {
	for _, dir := range []string{".", "..", filepath.Join("..", "..")} {
		path := filepath.Join(dir, "data", "distributed_case.json")
		if _, err := os.Stat(path); err == nil {
			return path
		}
	}
	return filepath.Join("data", "distributed_case.json")
}

// printer escribe cada evento como una línea JSON con el prefijo EVENT.
func printer(w io.Writer) func(distributed.Event) {
	enc := json.NewEncoder(w)
	return func(e distributed.Event) {
		fmt.Fprint(w, "EVENT ")
		_ = enc.Encode(e)
	}
}

func serve(args []string) error {
	fs := flag.NewFlagSet("serve", flag.ContinueOnError)
	id := fs.String("id", "B", "identificador del nodo")
	casePath := fs.String("case", defaultCase(), "caso de prueba")
	addr := fs.String("addr", "", "dirección donde escuchar (por defecto, la del caso)")
	if err := fs.Parse(args); err != nil {
		return err
	}
	c, err := distributed.LoadCase(*casePath)
	if err != nil {
		return err
	}
	spec, err := c.Node(*id)
	if err != nil {
		return err
	}
	listenAddr := spec.Address()
	if *addr != "" {
		listenAddr = *addr
	}
	ln, err := net.Listen("tcp", listenAddr)
	if err != nil && *addr == "" {
		// El puerto del caso está ocupado: se usa uno libre y se anuncia en READY.
		ln, err = net.Listen("tcp", net.JoinHostPort(spec.Host, "0"))
	}
	if err != nil {
		return err
	}
	defer ln.Close()
	fmt.Printf("READY %s\n", ln.Addr().String())
	node := distributed.NewNode(*id, printer(os.Stdout))
	client := c.FailureCase.From
	if err := node.Serve(ln, len(c.Requests(client)), c.Replies(*id)); err != nil {
		return err
	}
	// Se detiene: sigue vivo y con el puerto abierto, pero ya no contesta.
	fmt.Println("STOPPED")
	for {
		time.Sleep(time.Hour) // vivo y sin contestar hasta que lo terminen
	}
}

func client(args []string) error {
	fs := flag.NewFlagSet("client", flag.ContinueOnError)
	id := fs.String("id", "A", "identificador del nodo")
	casePath := fs.String("case", defaultCase(), "caso de prueba")
	to := fs.String("to", "", "dirección del otro nodo (por defecto, la del caso)")
	if err := fs.Parse(args); err != nil {
		return err
	}
	c, err := distributed.LoadCase(*casePath)
	if err != nil {
		return err
	}
	target := *to
	if target == "" {
		spec, err := c.Node(c.FailureCase.To)
		if err != nil {
			return err
		}
		target = spec.Address()
	}
	status, err := distributed.RunClient(c, distributed.NewNode(*id, printer(os.Stdout)), target)
	if err != nil {
		return err
	}
	fmt.Printf("STATUS %s\n", status)
	return nil
}

// demo lanza este mismo programa dos veces: B como servidor y A como cliente.
func demo(args []string) error {
	fs := flag.NewFlagSet("demo", flag.ContinueOnError)
	casePath := fs.String("case", defaultCase(), "caso de prueba")
	traceOnly := fs.Bool("trace-only", false, "imprimir solo la traza JSON")
	if err := fs.Parse(args); err != nil {
		return err
	}
	c, err := distributed.LoadCase(*casePath)
	if err != nil {
		return err
	}
	self, err := os.Executable()
	if err != nil {
		return err
	}
	clientID, serverID := c.FailureCase.From, c.FailureCase.StoppedNode
	serverSpec, err := c.Node(serverID)
	if err != nil {
		return err
	}

	server := exec.Command(self, "serve", "-id", serverID, "-case", *casePath)
	server.Stderr = os.Stderr
	serverOut, err := server.StdoutPipe()
	if err != nil {
		return err
	}
	if err := server.Start(); err != nil {
		return err
	}
	defer func() {
		_ = server.Process.Kill()
		_ = server.Wait()
	}()

	serverLines := make(chan string, 64)
	go func() {
		scanner := bufio.NewScanner(serverOut)
		for scanner.Scan() {
			serverLines <- scanner.Text()
		}
		close(serverLines)
	}()

	addr, err := waitReady(serverLines, 5*time.Second)
	if err != nil {
		return err
	}
	var events []distributed.Event

	clientOut, err := exec.Command(self, "client", "-id", clientID, "-case", *casePath, "-to", addr).Output()
	if err != nil {
		return fmt.Errorf("el nodo %s falló: %w", clientID, err)
	}
	status := ""
	for _, line := range strings.Split(string(clientOut), "\n") {
		if e, ok := parseEvent(line); ok {
			events = append(events, e)
		} else if strings.HasPrefix(line, "STATUS ") {
			status = strings.TrimSpace(strings.TrimPrefix(line, "STATUS "))
		}
	}
	// El servidor ya escribió sus eventos antes de detenerse.
	for done := false; !done; {
		select {
		case line, ok := <-serverLines:
			if !ok {
				done = true
				break
			}
			if e, ok := parseEvent(line); ok {
				events = append(events, e)
			} else if line == "STOPPED" {
				done = true
			}
		case <-time.After(2 * time.Second):
			done = true
		}
	}

	trace := distributed.Order(events)
	if *traceOnly {
		return printJSON(trace)
	}
	host, port := splitAddr(addr, serverSpec)
	nodes := []distributed.NodeSpec{}
	for _, n := range c.Nodes {
		if n.ID == serverID {
			n.Host, n.Port = host, port
		}
		nodes = append(nodes, n)
	}
	return printJSON(distributed.Result{Description: c.Description, Mode: "dos procesos del sistema operativo",
		Nodes: nodes, TimeoutMs: c.TimeoutMs, StoppedNode: serverID, FailureStatus: status, Trace: trace})
}

func waitReady(lines <-chan string, limit time.Duration) (string, error) {
	timer := time.After(limit)
	for {
		select {
		case line, ok := <-lines:
			if !ok {
				return "", errors.New("el nodo servidor terminó antes de estar listo")
			}
			if strings.HasPrefix(line, "READY ") {
				return strings.TrimSpace(strings.TrimPrefix(line, "READY ")), nil
			}
		case <-timer:
			return "", errors.New("el nodo servidor no estuvo listo a tiempo")
		}
	}
}

func parseEvent(line string) (distributed.Event, bool) {
	var e distributed.Event
	line = strings.TrimSpace(line)
	if !strings.HasPrefix(line, "EVENT ") {
		return e, false
	}
	return e, json.Unmarshal([]byte(strings.TrimPrefix(line, "EVENT ")), &e) == nil
}

func splitAddr(addr string, fallback distributed.NodeSpec) (string, int) {
	host, portText, err := net.SplitHostPort(addr)
	if err != nil {
		return fallback.Host, fallback.Port
	}
	var port int
	if _, err := fmt.Sscanf(portText, "%d", &port); err != nil {
		return fallback.Host, fallback.Port
	}
	return host, port
}

func printJSON(v any) error {
	enc := json.NewEncoder(os.Stdout)
	enc.SetEscapeHTML(false)
	enc.SetIndent("", "  ")
	return enc.Encode(v)
}
