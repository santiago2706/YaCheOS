package syncgo

import (
	"context"
	"fmt"
	"sync"
	"testing"
	"time"
)

func TestStressSyncConcurrentProducersAndConsumers(t *testing.T) {
	const actors = 32
	const itemsPerActor = 150
	const capacity = 7

	bb := NewBoundedBuffer(capacity)
	ctx, cancel := context.WithTimeout(context.Background(), 15*time.Second)
	defer cancel()

	var wg sync.WaitGroup
	var consumedMu sync.Mutex
	consumed := make(map[int]int, actors*itemsPerActor)
	errs := make(chan error, actors*2)

	for producer := 0; producer < actors; producer++ {
		producer := producer
		wg.Add(1)
		go func() {
			defer wg.Done()
			for i := 0; i < itemsPerActor; i++ {
				item := producer*itemsPerActor + i
				if err := bb.ProduceContext(ctx, producer, item); err != nil {
					errs <- fmt.Errorf("producer %d: %w", producer, err)
					return
				}
			}
		}()
	}

	for consumer := 0; consumer < actors; consumer++ {
		consumer := consumer
		wg.Add(1)
		go func() {
			defer wg.Done()
			for i := 0; i < itemsPerActor; i++ {
				item, err := bb.ConsumeContext(ctx, consumer)
				if err != nil {
					errs <- fmt.Errorf("consumer %d: %w", consumer, err)
					return
				}
				consumedMu.Lock()
				consumed[item]++
				consumedMu.Unlock()
			}
		}()
	}

	done := make(chan struct{})
	go func() {
		wg.Wait()
		close(done)
	}()
	select {
	case <-done:
	case <-ctx.Done():
		bb.StopPending()
		t.Fatalf("concurrent flow did not finish: %v", ctx.Err())
	}
	close(errs)
	for err := range errs {
		t.Error(err)
	}

	if len(consumed) != actors*itemsPerActor {
		t.Fatalf("consumed %d unique items, want %d", len(consumed), actors*itemsPerActor)
	}
	for item, count := range consumed {
		if count != 1 {
			t.Errorf("item %d consumed %d times", item, count)
		}
	}

	length, _, mutexValue, emptyValue, fullValue := bb.GetState()
	if length != 0 || mutexValue != 1 || emptyValue != capacity || fullValue != 0 {
		t.Fatalf("invalid final state: len=%d mutex=%d empty=%d full=%d",
			length, mutexValue, emptyValue, fullValue)
	}
	analysis := AnalyzeConcurrency(bb.GetEvents())
	if len(analysis.PendingWaiters) != 0 {
		t.Fatalf("waiters remain after completion: %+v", analysis.PendingWaiters)
	}
	if analysis.MaxBufferLen > capacity {
		t.Fatalf("buffer reached %d items, capacity is %d", analysis.MaxBufferLen, capacity)
	}
}

func TestStopPendingCancelsMoreWaitersThanLegacySignalLimit(t *testing.T) {
	const waiters = 64

	bb := NewBoundedBuffer(2)
	var wg sync.WaitGroup
	errs := make(chan error, waiters)
	for i := 0; i < waiters; i++ {
		wg.Add(1)
		go func(id int) {
			defer wg.Done()
			_, err := bb.ConsumeContext(context.Background(), id)
			errs <- err
		}(i)
	}

	deadline := time.Now().Add(2 * time.Second)
	for len(bb.GetEvents()) < waiters && time.Now().Before(deadline) {
		time.Sleep(time.Millisecond)
	}
	if got := len(bb.GetEvents()); got != waiters {
		bb.StopPending()
		t.Fatalf("only %d of %d consumers reached the wait state", got, waiters)
	}

	bb.StopPending()
	done := make(chan struct{})
	go func() {
		wg.Wait()
		close(done)
	}()
	select {
	case <-done:
	case <-time.After(2 * time.Second):
		t.Fatal("StopPending left consumer goroutines blocked")
	}
	close(errs)
	for err := range errs {
		if err == nil {
			t.Error("cancelled consumer returned without an error")
		}
	}
}

func TestSemaphoreWaitContextCancellationRestoresWaiterCount(t *testing.T) {
	sem := NewCountingSemaphore(0)
	ctx, cancel := context.WithTimeout(context.Background(), 10*time.Millisecond)
	defer cancel()

	if err := sem.WaitContext(ctx); err != context.DeadlineExceeded {
		t.Fatalf("WaitContext() error = %v, want deadline exceeded", err)
	}
	if got := sem.Value(); got != 0 {
		t.Fatalf("semaphore value after cancellation = %d, want 0", got)
	}

	sem.Signal()
	if err := sem.WaitContext(context.Background()); err != nil {
		t.Fatal(err)
	}
	if got := sem.Value(); got != 0 {
		t.Fatalf("semaphore value after reacquiring = %d, want 0", got)
	}
}
