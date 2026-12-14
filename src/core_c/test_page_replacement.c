#include "page_replacement.h"

#include <assert.h>
#include <stdio.h>

static int faults(ReplacementAlgo algo, const int *refs, int n, int frames) {
    ReplacementResult r;
    assert(replacement_simulate(algo, refs, n, frames, &r) == 0);
    assert(r.hits + r.faults == n && r.trace_len == n);
    int f = r.faults;
    replacement_free(&r);
    return f;
}

static void check_optimal_best(const int *refs, int n, int frames) {
    int opt = faults(PR_OPTIMAL, refs, n, frames);
    assert(opt <= faults(PR_FIFO, refs, n, frames));
    assert(opt <= faults(PR_LRU, refs, n, frames));
}

int main(void) {
    const int belady[12] = {1, 2, 3, 4, 1, 2, 5, 1, 2, 3, 4, 5};

    /* Anomalia de Belady en FIFO */
    assert(faults(PR_FIFO, belady, 12, 3) == 9);
    assert(faults(PR_FIFO, belady, 12, 4) == 10);
    /* Valores de referencia de LRU y OPTIMAL */
    assert(faults(PR_LRU, belady, 12, 3) == 10);
    assert(faults(PR_LRU, belady, 12, 4) == 8);
    assert(faults(PR_OPTIMAL, belady, 12, 3) == 7);
    assert(faults(PR_OPTIMAL, belady, 12, 4) == 6);

    /* OPTIMAL <= FIFO y LRU */
    for (int f = 1; f <= 6; f++) check_optimal_best(belady, 12, f);
    const int other[10] = {7, 0, 1, 2, 0, 3, 0, 4, 2, 3};
    for (int f = 1; f <= 5; f++) check_optimal_best(other, 10, f);

    /* Borde: 1 marco -> solo hay hit en repeticiones consecutivas */
    const int one[6] = {1, 1, 2, 2, 1, 3};
    for (int a = 0; a < 3; a++) assert(faults((ReplacementAlgo)a, one, 6, 1) == 4);

    /* Borde: todos hits tras la primera carga */
    const int same[5] = {4, 4, 4, 4, 4};
    for (int a = 0; a < 3; a++) {
        ReplacementResult r;
        assert(replacement_simulate((ReplacementAlgo)a, same, 5, 2, &r) == 0);
        assert(r.faults == 1 && r.hits == 4);
        assert(!r.trace[0].has_evicted && r.trace[0].frame_len == 1);
        replacement_free(&r);
    }

    /* Borde: marcos > paginas unicas -> solo fallos compulsorios, sin desalojos */
    for (int a = 0; a < 3; a++) {
        ReplacementResult r;
        assert(replacement_simulate((ReplacementAlgo)a, belady, 12, 10, &r) == 0);
        assert(r.faults == 5);
        for (int i = 0; i < r.trace_len; i++) assert(!r.trace[i].has_evicted);
        replacement_free(&r);
    }

    /* Traza concreta FIFO 3 marcos: paso 3 (pagina 4) desaloja la 1 en la ranura 0 */
    {
        ReplacementResult r;
        assert(replacement_simulate(PR_FIFO, belady, 12, 3, &r) == 0);
        assert(r.trace[3].fault && r.trace[3].has_evicted && r.trace[3].evicted == 1);
        assert(r.trace[3].frames[0] == 4 && r.trace[3].frames[1] == 2 && r.trace[3].frames[2] == 3);
        replacement_free(&r);
    }

    /* Entradas invalidas */
    {
        ReplacementResult r;
        assert(replacement_simulate(PR_FIFO, belady, 12, 0, &r) != 0);
        assert(replacement_simulate(PR_FIFO, belady, 0, 3, &r) != 0);
        assert(replacement_simulate(PR_FIFO, NULL, 12, 3, &r) != 0);
        const int neg[2] = {1, -1};
        assert(replacement_simulate(PR_LRU, neg, 2, 2, &r) != 0);
    }

    puts("page replacement (FIFO/LRU/OPTIMAL, Belady 9->10): OK");
    return 0;
}
