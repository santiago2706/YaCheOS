package syncgo

import "sort"

// ConcurrencyAnalysis summarizes observable blocking from the event stream.
type ConcurrencyAnalysis struct {
	BlockEvents     int           `json:"block_events"`
	ResumedEvents   int           `json:"resumed_events"`
	CancelledEvents int           `json:"cancelled_events"`
	MaxBufferLen    int           `json:"max_buffer_len"`
	PendingWaiters  []PendingWait `json:"pending_waiters"`
}

// PendingWait reports actors with a block event not yet resumed or cancelled.
type PendingWait struct {
	Actor string `json:"actor"`
	Count int    `json:"count"`
}

// AnalyzeConcurrency summarizes waits visible in the supplied event snapshot.
func AnalyzeConcurrency(events []SyncEvent) ConcurrencyAnalysis {
	pending := make(map[string]int)
	result := ConcurrencyAnalysis{PendingWaiters: make([]PendingWait, 0)}

	for _, event := range events {
		if event.BufferLen > result.MaxBufferLen {
			result.MaxBufferLen = event.BufferLen
		}
		switch event.Action {
		case "BLOCKED", "BLOCKED_MUTEX":
			result.BlockEvents++
			pending[event.Actor]++
		case "RESUMED", "RESUMED_MUTEX":
			result.ResumedEvents++
			if pending[event.Actor] > 0 {
				pending[event.Actor]--
			}
		case "CANCELLED":
			result.CancelledEvents++
			if pending[event.Actor] > 0 {
				pending[event.Actor]--
			}
		}
	}

	for actor, count := range pending {
		if count > 0 {
			result.PendingWaiters = append(result.PendingWaiters, PendingWait{Actor: actor, Count: count})
		}
	}
	sort.Slice(result.PendingWaiters, func(i, j int) bool {
		return result.PendingWaiters[i].Actor < result.PendingWaiters[j].Actor
	})
	return result
}
