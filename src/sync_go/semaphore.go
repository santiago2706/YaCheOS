package syncgo

import (
	"context"
	"sync"
)

// CountingSemaphore implementa un semáforo contador seguro para concurrencia.
type CountingSemaphore struct {
	mu      sync.Mutex
	permits int
	waiters int
	changed chan struct{}
}

// NewCountingSemaphore crea un nuevo semáforo con permisos iniciales.
func NewCountingSemaphore(initialPermits int) *CountingSemaphore {
	if initialPermits < 0 {
		panic("syncgo: los permisos iniciales no pueden ser negativos")
	}
	return &CountingSemaphore{
		permits: initialPermits,
		changed: make(chan struct{}),
	}
}

// Wait adquiere un permiso y bloquea mientras no haya permisos disponibles.
func (cs *CountingSemaphore) Wait() {
	_ = cs.WaitContext(context.Background())
}

// WaitContext adquiere un permiso o devuelve el error de cancelación.
func (cs *CountingSemaphore) WaitContext(ctx context.Context) error {
	return cs.WaitNotifyContext(ctx, nil)
}

// WaitNotifyContext llama a onBlock una vez antes de esperar el primer permiso.
func (cs *CountingSemaphore) WaitNotifyContext(ctx context.Context, onBlock func()) error {
	if err := ctx.Err(); err != nil {
		return err
	}

	blocked := false
	for {
		cs.mu.Lock()
		if cs.permits > 0 {
			cs.permits--
			cs.mu.Unlock()
			return nil
		}

		cs.waiters++
		changed := cs.changed
		cs.mu.Unlock()

		if !blocked {
			blocked = true
			if onBlock != nil {
				onBlock()
			}
		}

		select {
		case <-changed:
			cs.mu.Lock()
			cs.waiters--
			cs.mu.Unlock()
		case <-ctx.Done():
			cs.mu.Lock()
			cs.waiters--
			cs.mu.Unlock()
			return ctx.Err()
		}
	}
}

// WaitNotify adquiere un permiso y notifica si tuvo que bloquearse.
func (cs *CountingSemaphore) WaitNotify(onBlock func()) {
	_ = cs.WaitNotifyContext(context.Background(), onBlock)
}

// P es un alias estándar para Wait.
func (cs *CountingSemaphore) P() {
	cs.Wait()
}

// Signal libera un permiso y despierta a las goroutines en espera.
func (cs *CountingSemaphore) Signal() {
	cs.mu.Lock()
	cs.permits++
	close(cs.changed)
	cs.changed = make(chan struct{})
	cs.mu.Unlock()
}

// V es un alias estándar para Signal.
func (cs *CountingSemaphore) V() {
	cs.Signal()
}

// Value retorna el contador; un valor negativo representa goroutines esperando.
func (cs *CountingSemaphore) Value() int {
	cs.mu.Lock()
	defer cs.mu.Unlock()
	return cs.permits - cs.waiters
}
