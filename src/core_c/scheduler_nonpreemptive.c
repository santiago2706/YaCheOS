#include "pcb.h"

typedef enum {
    POLICY_FCFS = 0,
    POLICY_SJF = 1,
    POLICY_PRIORITY_NP = 2
} NonPreemptivePolicy;

static bool is_better_candidate(const Process *cand, const Process *best, NonPreemptivePolicy policy) {
    if (policy == POLICY_FCFS) {
        if (cand->ready_since != best->ready_since) {
            return cand->ready_since < best->ready_since;
        }
        return cand->pid < best->pid;
    }
    if (policy == POLICY_SJF) {
        if (cand->current_burst_remaining != best->current_burst_remaining) {
            return cand->current_burst_remaining < best->current_burst_remaining;
        }
        if (cand->ready_since != best->ready_since) {
            return cand->ready_since < best->ready_since;
        }
        return cand->pid < best->pid;
    }
    /* POLICY_PRIORITY_NP */
    if (cand->priority != best->priority) {
        return cand->priority < best->priority;
    }
    if (cand->ready_since != best->ready_since) {
        return cand->ready_since < best->ready_since;
    }
    return cand->pid < best->pid;
}

static int pick_next_ready(const ScheduleResult *out, NonPreemptivePolicy policy) {
    int best = -1;
    for (int i = 0; i < out->process_count; i++) {
        const Process *p = &out->processes[i];
        if (p->state == STATE_READY) {
            if (best == -1 || is_better_candidate(p, &out->processes[best], policy)) {
                best = i;
            }
        }
    }
    return best;
}

static void run_nonpreemptive(const char *algo, NonPreemptivePolicy policy,
                              const Process *input, int n, ScheduleResult *out) {
    init_schedule_result(out, algo, 0, 0, input, n);
    int current_time = 0;
    int completed = 0;
    Process *curr = NULL;

    process_new_arrivals(out, current_time, NULL);

    while (completed < out->process_count) {
        if (curr == NULL) {
            int idx = pick_next_ready(out, policy);
            if (idx == -1) {
                int next_t = advance_idle_to_next_event(out->processes, out->process_count, current_time);
                if (next_t <= current_time) break;
                current_time = next_t;
                process_io_completions(out, current_time, &completed, NULL);
                process_new_arrivals(out, current_time, NULL);
                continue;
            }
            curr = &out->processes[idx];
            curr->state = STATE_RUNNING;
            if (curr->start_time == -1) {
                curr->start_time = current_time;
            }
        }

        /* Ejecutar 1 tick de CPU en paralelo con los contadores de E/S en BLOCKED */
        record_cpu_tick(out, curr, current_time, current_time + 1);
        out->cpu_busy_time++;
        curr->current_burst_remaining--;
        curr->remaining_time--;

        for (int i = 0; i < out->process_count; i++) {
            if (out->processes[i].state == STATE_BLOCKED) {
                out->processes[i].current_burst_remaining--;
            }
        }

        current_time++;
        process_io_completions(out, current_time, &completed, NULL);
        process_new_arrivals(out, current_time, NULL);

        if (curr->current_burst_remaining == 0) {
            if (!advance_process_after_burst(out, curr, current_time, &completed, false)) {
                curr = NULL;
            } else {
                curr->state = STATE_RUNNING;
            }
        }
    }

    finalize_schedule_metrics(out);
}

void schedule_fcfs(const Process *input, int n, ScheduleResult *out) {
    run_nonpreemptive("FCFS", POLICY_FCFS, input, n, out);
}

void schedule_sjf(const Process *input, int n, ScheduleResult *out) {
    run_nonpreemptive("SJF", POLICY_SJF, input, n, out);
}

void schedule_priority_nonpreemptive(const Process *input, int n, ScheduleResult *out) {
    run_nonpreemptive("PRIORITY", POLICY_PRIORITY_NP, input, n, out);
}
