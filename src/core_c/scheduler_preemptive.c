#include "pcb.h"

void schedule_rr(const Process *input, int n, int quantum, ScheduleResult *out) {
    if (quantum <= 0) quantum = 4;
    init_schedule_result(out, "RR", quantum, 0, input, n);

    Queue ready;
    queue_init(&ready);
    int current_time = 0;
    int completed = 0;
    Process *curr = NULL;
    int quantum_used = 0;

    process_new_arrivals(out, current_time, &ready);

    while (completed < out->process_count) {
        if (curr == NULL) {
            if (queue_is_empty(&ready)) {
                int next_t = advance_idle_to_next_event(out->processes, out->process_count, current_time);
                if (next_t <= current_time) break;
                current_time = next_t;
                process_io_completions(out, current_time, &completed, &ready);
                process_new_arrivals(out, current_time, &ready);
                continue;
            }
            curr = queue_dequeue(&ready);
            curr->state = STATE_RUNNING;
            quantum_used = 0;
            if (curr->start_time == -1) {
                curr->start_time = current_time;
            }
        }

        /* Ejecutar 1 tick de CPU en paralelo con los procesos bloqueados en E/S */
        record_cpu_tick(out, curr, current_time, current_time + 1);
        out->cpu_busy_time++;
        curr->current_burst_remaining--;
        curr->remaining_time--;
        quantum_used++;

        for (int i = 0; i < out->process_count; i++) {
            if (out->processes[i].state == STATE_BLOCKED) {
                out->processes[i].current_burst_remaining--;
            }
        }

        current_time++;

        /* Interrupciones de fin de E/S y nuevas llegadas se encolan antes de reinsertar por quantum */
        process_io_completions(out, current_time, &completed, &ready);
        process_new_arrivals(out, current_time, &ready);

        if (curr->current_burst_remaining == 0) {
            if (!advance_process_after_burst(out, curr, current_time, &completed, false)) {
                curr = NULL;
                quantum_used = 0;
            } else if (quantum_used >= quantum) {
                curr->state = STATE_READY;
                queue_enqueue(&ready, curr);
                curr = NULL;
                quantum_used = 0;
            } else {
                curr->state = STATE_RUNNING;
            }
        } else if (quantum_used >= quantum) {
            curr->state = STATE_READY;
            queue_enqueue(&ready, curr);
            curr = NULL;
            quantum_used = 0;
        }
    }

    queue_clear(&ready);
    finalize_schedule_metrics(out);
}

void schedule_priority_preemptive(const Process *input, int n, int aging_interval, ScheduleResult *out) {
    const char *algo_name = (aging_interval > 0) ? "PRIORITY_PREEMPTIVE_AGING" : "PRIORITY_PREEMPTIVE";
    init_schedule_result(out, algo_name, 0, aging_interval, input, n);

    int current_time = 0;
    int completed = 0;

    process_new_arrivals(out, current_time, NULL);

    while (completed < out->process_count) {
        int best = -1;
        for (int i = 0; i < out->process_count; i++) {
            Process *p = &out->processes[i];
            if (p->state == STATE_READY) {
                if (best == -1 ||
                    p->effective_priority < out->processes[best].effective_priority ||
                    (p->effective_priority == out->processes[best].effective_priority &&
                     p->ready_since < out->processes[best].ready_since) ||
                    (p->effective_priority == out->processes[best].effective_priority &&
                     p->ready_since == out->processes[best].ready_since &&
                     p->pid < out->processes[best].pid)) {
                    best = i;
                }
            }
        }

        if (best == -1) {
            int next_t = advance_idle_to_next_event(out->processes, out->process_count, current_time);
            if (next_t <= current_time) break;
            current_time = next_t;
            process_io_completions(out, current_time, &completed, NULL);
            process_new_arrivals(out, current_time, NULL);
            continue;
        }

        Process *curr = &out->processes[best];
        curr->state = STATE_RUNNING;
        if (curr->start_time == -1) {
            curr->start_time = current_time;
        }

        /* Ejecutar 1 tick */
        record_cpu_tick(out, curr, current_time, current_time + 1);
        out->cpu_busy_time++;
        curr->current_burst_remaining--;
        curr->remaining_time--;
        curr->wait_ticks_since_boost = 0;

        /* Envejecimiento (aging) solo para procesos esperando en READY durante este tick */
        if (aging_interval > 0) {
            for (int i = 0; i < out->process_count; i++) {
                if (i != best && out->processes[i].state == STATE_READY) {
                    out->processes[i].wait_ticks_since_boost++;
                    if (out->processes[i].wait_ticks_since_boost >= aging_interval) {
                        if (out->processes[i].effective_priority > 1) {
                            out->processes[i].effective_priority--;
                        }
                        out->processes[i].wait_ticks_since_boost = 0;
                    }
                }
            }
        }

        /* Avanzar E/S en paralelo para procesos BLOCKED */
        for (int i = 0; i < out->process_count; i++) {
            if (out->processes[i].state == STATE_BLOCKED) {
                out->processes[i].current_burst_remaining--;
            }
        }

        current_time++;
        process_io_completions(out, current_time, &completed, NULL);
        process_new_arrivals(out, current_time, NULL);

        if (curr->current_burst_remaining == 0) {
            advance_process_after_burst(out, curr, current_time, &completed, false);
        } else {
            curr->state = STATE_READY;
        }
    }

    finalize_schedule_metrics(out);
}
