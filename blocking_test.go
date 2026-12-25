package main

import (
	"testing"
	"time"
)

func TestBlocklistOrder(t *testing.T) {
	handler := &Handler{}
	done := make(chan int, 10)
	handler.in_blocklist_order(func() {
		// asked for while the first is done: after it
		handler.in_blocklist_order(func() { done <- 2 })
		handler.in_blocklist_order(func() {
			done <- 3
			handler.closed.Store(true)
		})
		handler.in_blocklist_order(func() { done <- 4 })
		done <- 1
	})
	for want := 1; want <= 3; want++ {
		select {
		case got := <-done:
			if got != want {
				t.Fatalf("%d done, want %d", got, want)
			}
		case <-time.After(5 * time.Second):
			t.Fatalf("%d not done", want)
		}
	}
	// the account signed off: the rest is dropped, the queue with it
	for i := 0; i < 500; i++ {
		blocklist_mutex.Lock()
		_, running := blocklist_queues[handler]
		blocklist_mutex.Unlock()
		if !running {
			break
		}
		time.Sleep(10 * time.Millisecond)
	}
	if len(done) != 0 || len(blocklist_queues) != 0 {
		t.Errorf("done after signing off: %d; queues left: %d", len(done), len(blocklist_queues))
	}
}

func TestBlocklistRetry(t *testing.T) {
	handler := &Handler{}
	// signed off by the time it fires: nothing is asked for
	handler.closed.Store(true)
	handler.retry_blocklist(20 * time.Millisecond)
	handler.retry_blocklist(time.Hour)
	blocklist_mutex.Lock()
	pending := len(blocklist_retries)
	blocklist_mutex.Unlock()
	if pending != 1 {
		t.Errorf("%d retries pending, want 1", pending)
	}
	for i := 0; i < 500 && pending != 0; i++ {
		time.Sleep(10 * time.Millisecond)
		blocklist_mutex.Lock()
		pending = len(blocklist_retries)
		blocklist_mutex.Unlock()
	}
	if pending != 0 {
		t.Error("the retry is still pending: no other could be made")
	}
}
