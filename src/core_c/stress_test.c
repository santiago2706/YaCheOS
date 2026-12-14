#include "pcb.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static double elapsed_ms(clock_t start, clock_t end) {
    return ((double)(end - start) * 1000.0) / (double)CLOCKS_PER_SEC;
}

static void verify_schedule_result(const ScheduleResult *res, int expected_n, int expected_total_burst) {
    assert(!res->timeline_failed);
    assert(res->process_count == expected_n);
    assert(res->segment_count > 0);
    assert(res->segments != NULL);

    int timeline_busy = 0;
    int prev_end = 0;
    for (int i = 0; i < res->segment_count; i++) {
        const TimelineSegment *s = &res->segments[i];
        assert(s->pid >= 1 && s->pid <= expected_n);
        assert(s->start_time >= prev_end);
        assert(s->end_time > s->start_time);
        timeline_busy += (s->end_time - s->start_time);
        prev_end = s->end_time;
    }
    assert(timeline_busy == expected_total_burst);

    for (int i = 0; i < expected_n; i++) {
        const Process *p = &res->processes[i];
        assert(p->state == STATE_TERMINATED);
        assert(p->remaining_time == 0);
        assert(p->completion_time > 0);
        assert(p->start_time >= p->arrival_time);
        assert(p->waiting_time >= 0);
        assert(p->response_time >= 0);
        assert(p->turnaround_time == p->completion_time - p->arrival_time);
        assert(p->waiting_time == p->turnaround_time - p->burst_time);
        assert(p->response_time == p->start_time - p->arrival_time);
    }
}

/* Estrés 1: Planificación de 50 procesos simultáneos en todos los algoritmos */
static void stress_scheduler_50_processes(void) {
    clock_t t0 = clock();
    const int N = 50;
    Process procs[50];
    int total_burst = 0;

    for (int i = 0; i < N; i++) {
        memset(&procs[i], 0, sizeof(Process));
        procs[i].pid = i + 1;
        snprintf(procs[i].name, sizeof(procs[i].name), "P%d", i + 1);
        /* 10 procesos simultáneos en t=0 y el resto en oleadas escalonadas */
        procs[i].arrival_time = (i < 10) ? 0 : (((i - 10) / 4) * 3);
        procs[i].burst_time = ((i * 7 + 3) % 15) + 1;
        procs[i].remaining_time = procs[i].burst_time;
        procs[i].priority = ((i * 3) % 5) + 1;
        procs[i].effective_priority = procs[i].priority;
        procs[i].memory_kb = ((i % 8) + 1) * 16;
        total_burst += procs[i].burst_time;
    }

    ScheduleResult res;

    schedule_fcfs(procs, N, &res);
    verify_schedule_result(&res, N, total_burst);
    free_schedule_result(&res);

    schedule_sjf(procs, N, &res);
    verify_schedule_result(&res, N, total_burst);
    free_schedule_result(&res);

    schedule_rr(procs, N, 2, &res);
    verify_schedule_result(&res, N, total_burst);
    free_schedule_result(&res);

    schedule_rr(procs, N, 4, &res);
    verify_schedule_result(&res, N, total_burst);
    free_schedule_result(&res);

    schedule_priority_nonpreemptive(procs, N, &res);
    verify_schedule_result(&res, N, total_burst);
    free_schedule_result(&res);

    schedule_priority_preemptive(procs, N, 5, &res);
    verify_schedule_result(&res, N, total_burst);
    free_schedule_result(&res);

    clock_t t1 = clock();
    printf("[PASS] Estres 1 - Planificador (50 procesos x 6 algoritmos, total CPU=%d ticks, %.2f ms)\n",
           total_burst, elapsed_ms(t0, t1));
}

/* Estrés 2: Memoria contigua al 99% de ocupación, fragmentación externa y coalescing */
static void stress_contiguous_memory_99pct(void) {
    clock_t t0 = clock();
    const int TOTAL_KB = 1024;
    const int NUM_PROCS = 50;
    ContiguousMemory mem;
    mem_init(&mem, TOTAL_KB);

    int active_pids[50];
    int sizes[50];

    /* 40 bloques de 20 KB (800 KB) + 10 bloques de 22 KB (220 KB) = 1020 KB (99.61% ocupación) */
    for (int i = 0; i < NUM_PROCS; i++) {
        active_pids[i] = i + 1;
        sizes[i] = (i < 40) ? 20 : 22;
        bool ok = (i % 2 == 0)
            ? alloc_first_fit(&mem, active_pids[i], sizes[i])
            : alloc_best_fit(&mem, active_pids[i], sizes[i]);
        assert(ok);
    }

    int occupied_kb = TOTAL_KB - mem.total_free_kb;
    assert(occupied_kb == 1020);
    assert(occupied_kb >= 1014); /* >= 99% de 1024 KB */

    /* 5 ciclos de liberación parcial no adyacente, fragmentación externa y reasignación */
    const int CYCLES = 5;
    int next_pid = 100;
    int frag_rejections = 0;
    for (int c = 0; c < CYCLES; c++) {
        /* Liberar 10 bloques no adyacentes de 20 KB -> 200 KB en 10 huecos + 4 KB al final */
        for (int idx = 1; idx < 40; idx += 4) {
            assert(free_memory(&mem, active_pids[idx]));
        }
        assert(mem.total_free_kb == 204);

        /* Solicitudes mayores al hueco máximo (20 KB) deben fallar con alerta de fragmentación */
        assert(!alloc_first_fit(&mem, 9000 + c, 40));
        assert(mem.external_fragmentation_alert);
        assert(mem.last_failed_req_size == 40);
        frag_rejections++;

        assert(!alloc_best_fit(&mem, 9500 + c, 30));
        assert(mem.external_fragmentation_alert);
        assert(mem.last_failed_req_size == 30);
        frag_rejections++;

        /* Reasignar los 10 huecos alternando best-fit y first-fit para volver al 99.61% */
        int slot = 0;
        for (int idx = 1; idx < 40; idx += 4) {
            active_pids[idx] = next_pid++;
            bool ok = ((c + slot) % 2 == 0)
                ? alloc_best_fit(&mem, active_pids[idx], sizes[idx])
                : alloc_first_fit(&mem, active_pids[idx], sizes[idx]);
            assert(ok);
            slot++;
        }
        assert(!mem.external_fragmentation_alert);
        assert(TOTAL_KB - mem.total_free_kb == 1020);
    }

    /* Liberar todos los PIDs activos y verificar coalescing completo */
    for (int i = 0; i < NUM_PROCS; i++) {
        assert(free_memory(&mem, active_pids[i]));
    }
    assert(mem.total_free_kb == TOTAL_KB);
    assert(mem.block_count == 1);
    assert(mem.blocks[0].free);
    assert(mem.blocks[0].start == 0);
    assert(mem.blocks[0].size == TOTAL_KB);

    clock_t t1 = clock();
    printf("[PASS] Estres 2 - Memoria contigua (1020/1024 KB = 99.61%%, %d ciclos, %d rechazos frag., coalescing OK, %.2f ms)\n",
           CYCLES, frag_rejections, elapsed_ms(t0, t1));
}

/* Estrés 3: 1,000 traducciones de Paginación MMU y 1,000 accesos de Segmentación */
static void stress_mmu_paging_and_segmentation(void) {
    clock_t t0 = clock();

    PageTableEntry page_table[8] = {
        {0, 5, true},
        {1, 2, true},
        {2, 7, true},
        {3, 0, true},
        {4, 9, true},
        {5, 3, true},
        {6, 4, false}, /* Página inválida -> Page Fault controlado */
        {7, 11, true}
    };

    int paging_valid = 0;
    int paging_faults = 0;
    for (int i = 0; i < 1000; i++) {
        int page = -1, frame = -1, offset = -1;
        if (i % 5 == 0) {
            /* Page fault controlado: página 6 inválida, página fuera de rango o dirección negativa */
            int vaddr;
            if (i % 15 == 0) {
                vaddr = -(i + 1);
            } else if (i % 10 == 0) {
                vaddr = 6 * PAGE_SIZE_BYTES + (i % PAGE_SIZE_BYTES);
            } else {
                vaddr = (8 + (i % 4)) * PAGE_SIZE_BYTES + (i % PAGE_SIZE_BYTES);
            }
            int phys = translate_virtual_to_physical(page_table, 8, vaddr, &page, &frame, &offset);
            assert(phys == -1);
            paging_faults++;
        } else {
            /* Traducción válida incluyendo límites de página (offset 0 y PAGE_SIZE_BYTES - 1) */
            const int valid_pages[7] = {0, 1, 2, 3, 4, 5, 7};
            int p_idx = valid_pages[i % 7];
            int exp_offset;
            if (i % 11 == 0) exp_offset = 0;
            else if (i % 13 == 0) exp_offset = PAGE_SIZE_BYTES - 1;
            else exp_offset = (i * 137) % PAGE_SIZE_BYTES;

            int vaddr = p_idx * PAGE_SIZE_BYTES + exp_offset;
            int phys = translate_virtual_to_physical(page_table, 8, vaddr, &page, &frame, &offset);
            int exp_frame = page_table[p_idx].frame_number;
            assert(page == p_idx);
            assert(frame == exp_frame);
            assert(offset == exp_offset);
            assert(phys == exp_frame * PAGE_SIZE_BYTES + exp_offset);
            paging_valid++;
        }
    }
    assert(paging_valid + paging_faults == 1000);

    SegmentEntry seg_table[4] = {
        {0, "Codigo", 1000, 400},
        {1, "Datos",  5200, 800},
        {2, "Pila",   9000, 300},
        {3, "Heap",  12000, 512}
    };

    int seg_valid = 0;
    int seg_traps = 0;
    int seg_invalid_id = 0;
    for (int i = 0; i < 1000; i++) {
        int phys = -1;
        const char *err = NULL;
        if (i % 10 == 0) {
            /* Segmento inexistente */
            int rc = translate_segment_address(seg_table, 4, 10 + (i % 5), 10, &phys, &err);
            assert(rc == -1);
            assert(err != NULL && strcmp(err, "EXCEPTION_INVALID_SEGMENT") == 0);
            seg_invalid_id++;
        } else if (i % 4 == 0) {
            /* Trap de segmentación: offset >= limit o offset < 0 */
            int sid = i % 4;
            int bad_offset = (i % 8 == 0) ? -((i % 50) + 1) : (seg_table[sid].limit + (i % 64));
            int rc = translate_segment_address(seg_table, 4, sid, bad_offset, &phys, &err);
            assert(rc == -1);
            assert(err != NULL && strcmp(err, "EXCEPTION_SEGMENTATION_FAULT") == 0);
            seg_traps++;
        } else {
            /* Acceso válido dentro del límite */
            int sid = i % 4;
            int off;
            if (i % 9 == 0) off = 0;
            else if (i % 11 == 0) off = seg_table[sid].limit - 1;
            else off = (i * 31) % seg_table[sid].limit;
            int rc = translate_segment_address(seg_table, 4, sid, off, &phys, &err);
            assert(rc == 0);
            assert(phys == seg_table[sid].base + off);
            assert(err != NULL && strcmp(err, "OK") == 0);
            seg_valid++;
        }
    }
    assert(seg_valid + seg_traps + seg_invalid_id == 1000);

    clock_t t1 = clock();
    printf("[PASS] Estres 3 - Paginacion y Segmentacion (1000 pag [%d OK/%d PF], 1000 seg [%d OK/%d trap/%d inv], %.2f ms)\n",
           paging_valid, paging_faults, seg_valid, seg_traps, seg_invalid_id, elapsed_ms(t0, t1));
}

/* Estrés 4: Cola FIFO de alta rotación (10,000 operaciones enqueue/dequeue) */
static void stress_fifo_queue_10k(void) {
    clock_t t0 = clock();
    Queue q;
    queue_init(&q);

    Process pool[250];
    for (int i = 0; i < 250; i++) {
        memset(&pool[i], 0, sizeof(Process));
        pool[i].pid = i + 1;
    }

    const int BURSTS = 40;
    const int PER_BURST = 250; /* 40 * 250 = 10,000 elementos */
    int total_ops = 0;

    for (int b = 0; b < BURSTS; b++) {
        for (int i = 0; i < PER_BURST; i++) {
            queue_enqueue(&q, &pool[i]);
            assert(q.size == i + 1);
        }
        if (b == BURSTS - 1) {
            /* En la última ráfaga desencolar la mitad y liberar el resto con queue_clear */
            for (int i = 0; i < PER_BURST / 2; i++) {
                Process *p = queue_dequeue(&q);
                assert(p != NULL && p->pid == i + 1);
                total_ops++;
            }
            queue_clear(&q);
            assert(queue_is_empty(&q) && q.size == 0);
            total_ops += PER_BURST - (PER_BURST / 2);
        } else {
            for (int i = 0; i < PER_BURST; i++) {
                Process *p = queue_dequeue(&q);
                assert(p != NULL && p->pid == i + 1);
                assert(q.size == PER_BURST - 1 - i);
                total_ops++;
            }
            assert(queue_is_empty(&q));
        }
    }

    queue_clear(&q);
    assert(queue_is_empty(&q) && q.size == 0);
    assert(total_ops == 10000);

    clock_t t1 = clock();
    printf("[PASS] Estres 4 - Cola FIFO de alta rotacion (%d elementos en %d rafagas, orden FIFO y queue_clear OK, %.2f ms)\n",
           total_ops, BURSTS, elapsed_ms(t0, t1));
}

int main(void) {
    puts("=== YaCheOS Core C - Bateria de Pruebas de Estres (S5.2) ===");
    stress_scheduler_50_processes();
    stress_contiguous_memory_99pct();
    stress_mmu_paging_and_segmentation();
    stress_fifo_queue_10k();
    puts("=== Todas las pruebas de estres finalizaron con exito (0 errores) ===");
    return 0;
}
