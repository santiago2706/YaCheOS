#include "pcb.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static bool approx_eq(double a, double b, double eps) {
    return fabs(a - b) <= eps;
}

static const char *resolve_semana4_path(void) {
    const char *candidates[] = {
        "data/procesos_semana4.json",
        "../../data/procesos_semana4.json"
    };
    for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
        FILE *fp = fopen(candidates[i], "r");
        if (fp) {
            fclose(fp);
            return candidates[i];
        }
    }
    return NULL;
}

static Process make_proc_bursts(int pid, const char *name, int arrival, int priority,
                                const BurstPhase *bursts, int burst_count) {
    Process p;
    memset(&p, 0, sizeof(p));
    p.pid = pid;
    snprintf(p.name, sizeof(p.name), "%s", name);
    p.arrival_time = arrival;
    p.priority = priority;
    p.memory_kb = 64;
    p.burst_count = burst_count;
    for (int i = 0; i < burst_count && i < MAX_BURSTS; i++) {
        p.bursts[i] = bursts[i];
    }
    return p;
}

static const Process *find_proc(const ScheduleResult *res, int pid) {
    for (int i = 0; i < res->process_count; i++) {
        if (res->processes[i].pid == pid) return &res->processes[i];
    }
    return NULL;
}

static void assert_valid_timeline(const ScheduleResult *res) {
    assert(!res->timeline_failed);
    int busy_sum = 0;
    int prev_end = 0;
    for (int i = 0; i < res->segment_count; i++) {
        const TimelineSegment *s = &res->segments[i];
        assert(s->start_time >= prev_end);
        assert(s->end_time > s->start_time);
        busy_sum += (s->end_time - s->start_time);
        prev_end = s->end_time;
    }
    assert(busy_sum == res->cpu_busy_time);
    for (int i = 0; i < res->process_count; i++) {
        assert(res->processes[i].state == STATE_TERMINATED);
        assert(res->processes[i].remaining_time == 0);
    }
}

/* 1. Regresión Fase 1 sobre data/procesos_semana4.json */
static void test_phase1_regression(void) {
    const char *path = resolve_semana4_path();
    assert(path != NULL);

    Process procs[MAX_PROCESSES];
    int n = load_processes_from_json(path, procs, MAX_PROCESSES);
    assert(n == 4);

    ScheduleResult res;

    schedule_fcfs(procs, n, &res);
    assert_valid_timeline(&res);
    assert(approx_eq(res.avg_waiting_time, 5.75, 1e-6));
    assert(res.io_event_count == 0);
    assert(res.total_time == 22);
    assert(approx_eq(res.cpu_utilization, 100.0, 1e-6));
    assert(approx_eq(res.throughput, 4.0 / 22.0, 1e-6));
    free_schedule_result(&res);

    schedule_sjf(procs, n, &res);
    assert_valid_timeline(&res);
    assert(approx_eq(res.avg_waiting_time, 5.25, 1e-6));
    assert(res.io_event_count == 0);
    free_schedule_result(&res);

    schedule_rr(procs, n, 4, &res);
    assert_valid_timeline(&res);
    assert(approx_eq(res.avg_waiting_time, 9.25, 1e-6));
    assert(approx_eq(res.avg_response_time, 4.0, 1e-6));
    assert(res.io_event_count == 0);
    free_schedule_result(&res);

    schedule_priority_nonpreemptive(procs, n, &res);
    assert_valid_timeline(&res);
    assert(approx_eq(res.avg_waiting_time, 7.75, 1e-6));
    assert(res.io_event_count == 0);
    free_schedule_result(&res);

    puts("[PASS] Regresion Fase 1 (FCFS=5.75, SJF=5.25, RR q=4=9.25/resp=4.0, Prioridad=7.75)");
}

/* 2. No ociosidad con E/S: P1(CPU 2, IO 4, CPU 2) y P2(CPU 4) llegando en t=0 */
static void test_no_idle_during_io(void) {
    BurstPhase p1_bursts[] = {
        {BURST_CPU, 2},
        {BURST_IO, 4},
        {BURST_CPU, 2}
    };
    BurstPhase p2_bursts[] = {
        {BURST_CPU, 4}
    };
    Process procs[2] = {
        make_proc_bursts(1, "P1", 0, 1, p1_bursts, 3),
        make_proc_bursts(2, "P2", 0, 2, p2_bursts, 1)
    };

    ScheduleResult res;
    schedule_fcfs(procs, 2, &res);
    assert_valid_timeline(&res);

    /* Timeline esperado: P1 [0,2], P2 [2,6], P1 [6,8] -> 0 ticks ociosos */
    assert(res.segment_count == 3);
    assert(res.segments[0].pid == 1 && res.segments[0].start_time == 0 && res.segments[0].end_time == 2);
    assert(res.segments[1].pid == 2 && res.segments[1].start_time == 2 && res.segments[1].end_time == 6);
    assert(res.segments[2].pid == 1 && res.segments[2].start_time == 6 && res.segments[2].end_time == 8);

    /* Eventos de E/S: IO_BLOCK en t=2 (dur 4), IO_INTERRUPT en t=6 (dur 4) */
    assert(res.io_event_count == 2);
    assert(res.io_events[0].time == 2 && res.io_events[0].pid == 1 &&
           res.io_events[0].type == IO_EVENT_BLOCK && res.io_events[0].duration == 4);
    assert(res.io_events[1].time == 6 && res.io_events[1].pid == 1 &&
           res.io_events[1].type == IO_EVENT_INTERRUPT && res.io_events[1].duration == 4);

    const Process *p1 = find_proc(&res, 1);
    const Process *p2 = find_proc(&res, 2);
    assert(p1 != NULL && p2 != NULL);
    assert(p1->start_time == 0 && p1->completion_time == 8 && p1->waiting_time == 0);
    assert(p2->start_time == 2 && p2->completion_time == 6 && p2->waiting_time == 2);
    assert(res.total_time == 8 && res.cpu_busy_time == 8);
    assert(approx_eq(res.cpu_utilization, 100.0, 1e-6));
    assert(approx_eq(res.throughput, 0.25, 1e-6));
    free_schedule_result(&res);

    /* Verificar tambien en SJF: P1 tiene rafaga CPU inicial de 2 < P2 de 4, mismo aprovechamiento 100% */
    schedule_sjf(procs, 2, &res);
    assert_valid_timeline(&res);
    assert(res.total_time == 8 && res.cpu_busy_time == 8);
    assert(approx_eq(res.cpu_utilization, 100.0, 1e-6));
    assert(res.io_event_count == 2);
    free_schedule_result(&res);

    puts("[PASS] No ociosidad con E/S (P1 CPU2-IO4-CPU2 + P2 CPU4 -> 100% CPU, 0 ticks ociosos)");
}

/* 3. Multiples procesos con E/S en RR con quantums q=2 y q=4 */
static void test_rr_multiple_io_processes(void) {
    BurstPhase p1_bursts[] = {
        {BURST_CPU, 3},
        {BURST_IO, 4},
        {BURST_CPU, 2}
    };
    BurstPhase p2_bursts[] = {
        {BURST_CPU, 2},
        {BURST_IO, 2},
        {BURST_CPU, 3}
    };
    BurstPhase p3_bursts[] = {
        {BURST_CPU, 4},
        {BURST_IO, 3},
        {BURST_CPU, 1}
    };
    Process procs[3] = {
        make_proc_bursts(1, "P1", 0, 1, p1_bursts, 3),
        make_proc_bursts(2, "P2", 0, 2, p2_bursts, 3),
        make_proc_bursts(3, "P3", 1, 3, p3_bursts, 3)
    };

    /* RR q=2 */
    ScheduleResult res_q2;
    schedule_rr(procs, 3, 2, &res_q2);
    assert_valid_timeline(&res_q2);
    assert(res_q2.quantum == 2);
    assert(res_q2.cpu_busy_time == 15); /* 5 + 5 + 5 */
    assert(res_q2.total_time >= 15);
    assert(res_q2.cpu_utilization > 0.0 && res_q2.cpu_utilization <= 100.0);
    assert(approx_eq(res_q2.throughput, 3.0 / (double)res_q2.total_time, 1e-6));

    int blocks_q2 = 0, interrupts_q2 = 0;
    for (int i = 0; i < res_q2.io_event_count; i++) {
        if (res_q2.io_events[i].type == IO_EVENT_BLOCK) blocks_q2++;
        else if (res_q2.io_events[i].type == IO_EVENT_INTERRUPT) interrupts_q2++;
    }
    assert(blocks_q2 == 3 && interrupts_q2 == 3);
    free_schedule_result(&res_q2);

    /* RR q=4 */
    ScheduleResult res_q4;
    schedule_rr(procs, 3, 4, &res_q4);
    assert_valid_timeline(&res_q4);
    assert(res_q4.quantum == 4);
    assert(res_q4.cpu_busy_time == 15);
    assert(res_q4.total_time >= 15);
    assert(res_q4.cpu_utilization > 0.0 && res_q4.cpu_utilization <= 100.0);
    assert(approx_eq(res_q4.throughput, 3.0 / (double)res_q4.total_time, 1e-6));

    int blocks_q4 = 0, interrupts_q4 = 0;
    for (int i = 0; i < res_q4.io_event_count; i++) {
        if (res_q4.io_events[i].type == IO_EVENT_BLOCK) blocks_q4++;
        else if (res_q4.io_events[i].type == IO_EVENT_INTERRUPT) interrupts_q4++;
    }
    assert(blocks_q4 == 3 && interrupts_q4 == 3);
    free_schedule_result(&res_q4);

    puts("[PASS] Multiples procesos con E/S en RR (q=2 y q=4, IO_BLOCK/IO_INTERRUPT, metricas)");
}

/* 4. Caso de CPU ociosa legitima: todos los procesos activos en BLOCKED */
static void test_legitimate_cpu_idle_all_blocked(void) {
    BurstPhase p1_bursts[] = {
        {BURST_CPU, 2},
        {BURST_IO, 5},
        {BURST_CPU, 2}
    };
    BurstPhase p2_bursts[] = {
        {BURST_CPU, 1},
        {BURST_IO, 6},
        {BURST_CPU, 1}
    };
    Process procs[2] = {
        make_proc_bursts(1, "P1", 0, 1, p1_bursts, 3),
        make_proc_bursts(2, "P2", 0, 2, p2_bursts, 3)
    };

    /* FCFS: P1 [0,2] -> bloquea [2,7]; P2 [2,3] -> bloquea [3,9];
     *       CPU ociosa [3,7]; P1 [7,9]; P2 [9,10]. Total=10, busy=6, util=60%. */
    ScheduleResult res;
    schedule_fcfs(procs, 2, &res);
    assert_valid_timeline(&res);
    assert(res.total_time == 10);
    assert(res.cpu_busy_time == 6);
    assert(approx_eq(res.cpu_utilization, 60.0, 1e-6));
    assert(approx_eq(res.throughput, 0.2, 1e-6));
    assert(res.segment_count == 4);
    assert(res.segments[1].end_time == 3 && res.segments[2].start_time == 7);
    assert(res.io_event_count == 4);
    free_schedule_result(&res);

    /* Verificar tambien en RR y Prioridad Apropiativa sin bucles infinitos */
    schedule_rr(procs, 2, 2, &res);
    assert_valid_timeline(&res);
    assert(res.cpu_busy_time == 6 && res.total_time == 10);
    assert(approx_eq(res.cpu_utilization, 60.0, 1e-6));
    free_schedule_result(&res);

    schedule_priority_preemptive(procs, 2, 2, &res);
    assert_valid_timeline(&res);
    assert(res.cpu_busy_time == 6 && res.total_time == 10);
    assert(approx_eq(res.cpu_utilization, 60.0, 1e-6));
    free_schedule_result(&res);

    puts("[PASS] CPU ociosa legitima con todos los procesos en BLOCKED (avance de reloj exacto)");
}

/* 5. Desalojo al finalizar E/S en Prioridad Apropiativa */
static void test_priority_preemptive_io_interrupt_preemption(void) {
    BurstPhase p1_bursts[] = {
        {BURST_CPU, 2},
        {BURST_IO, 3},
        {BURST_CPU, 2}
    };
    BurstPhase p2_bursts[] = {
        {BURST_CPU, 6}
    };
    Process procs[2] = {
        make_proc_bursts(1, "HighPrio", 0, 1, p1_bursts, 3),
        make_proc_bursts(2, "LowPrio", 0, 3, p2_bursts, 1)
    };

    ScheduleResult res;
    schedule_priority_preemptive(procs, 2, 0, &res);
    assert_valid_timeline(&res);

    /* P1 [0,2], P2 [2,5], P1 desaloja en t=5 -> [5,7], P2 retoma [7,10] */
    assert(res.segment_count == 4);
    assert(res.segments[0].pid == 1 && res.segments[0].start_time == 0 && res.segments[0].end_time == 2);
    assert(res.segments[1].pid == 2 && res.segments[1].start_time == 2 && res.segments[1].end_time == 5);
    assert(res.segments[2].pid == 1 && res.segments[2].start_time == 5 && res.segments[2].end_time == 7);
    assert(res.segments[3].pid == 2 && res.segments[3].start_time == 7 && res.segments[3].end_time == 10);
    assert(res.io_event_count == 2);
    assert(res.io_events[1].time == 5 && res.io_events[1].type == IO_EVENT_INTERRUPT);
    assert(approx_eq(res.cpu_utilization, 100.0, 1e-6));
    free_schedule_result(&res);

    puts("[PASS] Prioridad apropiativa: interrupcion de fin de E/S desaloja proceso de menor prioridad");
}

/* 6. Parser JSON con arreglo bursts y formato simplificado io_start/io_duration */
static void test_json_parser_io_formats(void) {
    const char *tmp_json = "/tmp/yacheos_test_io_bursts.json";
    FILE *fp = fopen(tmp_json, "w");
    assert(fp != NULL);
    fprintf(fp,
            "[\n"
            "  {\n"
            "    \"pid\": 1,\n"
            "    \"name\": \"P1\",\n"
            "    \"arrival_time\": 0,\n"
            "    \"priority\": 1,\n"
            "    \"memory_kb\": 128,\n"
            "    \"bursts\": [\n"
            "      {\"type\": \"CPU\", \"duration\": 3},\n"
            "      {\"type\": \"IO\", \"duration\": 4},\n"
            "      {\"type\": \"CPU\", \"duration\": 2}\n"
            "    ]\n"
            "  },\n"
            "  {\n"
            "    \"pid\": 2,\n"
            "    \"name\": \"P2\",\n"
            "    \"arrival_time\": 0,\n"
            "    \"burst_time\": 5,\n"
            "    \"io_start\": 2,\n"
            "    \"io_duration\": 3,\n"
            "    \"priority\": 2\n"
            "  },\n"
            "  {\n"
            "    \"pid\": 3,\n"
            "    \"name\": \"P3\",\n"
            "    \"arrival_time\": 1,\n"
            "    \"burst_time\": 4,\n"
            "    \"priority\": 3\n"
            "  }\n"
            "]\n");
    fclose(fp);

    Process procs[MAX_PROCESSES];
    int n = load_processes_from_json(tmp_json, procs, MAX_PROCESSES);
    remove(tmp_json);

    assert(n == 3);
    assert(procs[0].burst_count == 3 && procs[0].burst_time == 5 && procs[0].total_io_time == 4);
    assert(procs[1].burst_count == 3 && procs[1].burst_time == 5 && procs[1].total_io_time == 3);
    assert(procs[1].bursts[0].type == BURST_CPU && procs[1].bursts[0].duration == 2);
    assert(procs[1].bursts[1].type == BURST_IO && procs[1].bursts[1].duration == 3);
    assert(procs[1].bursts[2].type == BURST_CPU && procs[1].bursts[2].duration == 3);
    assert(procs[2].burst_count == 1 && procs[2].burst_time == 4 && procs[2].total_io_time == 0);

    ScheduleResult res;
    schedule_rr(procs, n, 2, &res);
    assert_valid_timeline(&res);
    assert(res.cpu_busy_time == 14);
    assert(res.io_event_count == 4);
    free_schedule_result(&res);

    puts("[PASS] Parser JSON retrocompatible (bursts[], io_start/io_duration y burst_time)");
}

int main(void) {
    test_phase1_regression();
    test_no_idle_during_io();
    test_rr_multiple_io_processes();
    test_legitimate_cpu_idle_all_blocked();
    test_priority_preemptive_io_interrupt_preemption();
    test_json_parser_io_formats();
    puts("All I/O scheduler unit tests PASSED.");
    return 0;
}
