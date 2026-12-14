#ifndef YACHEOS_PAGE_REPLACEMENT_H
#define YACHEOS_PAGE_REPLACEMENT_H

#include <stdbool.h>
#include <stdio.h>

#define PR_MAX_FRAMES 256
#define PR_MAX_REFERENCES 10000

typedef enum {
    PR_FIFO = 0,
    PR_LRU,
    PR_OPTIMAL
} ReplacementAlgo;

typedef struct ReplacementStep {
    int index;
    int page;
    int *frames;       /* apunta a un pool propiedad de ReplacementResult */
    int frame_len;     /* marcos ocupados tras esta referencia */
    bool hit;
    bool fault;
    bool has_evicted;
    int evicted;
} ReplacementStep;

typedef struct ReplacementResult {
    char algorithm[16];
    int frame_count;
    int hits;
    int faults;
    ReplacementStep *trace;
    int trace_len;
    int *frame_pool;
} ReplacementResult;

const char *replacement_algo_name(ReplacementAlgo algo);

/* Devuelve 0 en exito; -1 si los parametros son invalidos o falta memoria. */
int replacement_simulate(ReplacementAlgo algo, const int *refs, int n,
                         int frame_count, ReplacementResult *out);
void replacement_free(ReplacementResult *res);

/* Escribe el objeto JSON de un resultado (sin salto de linea final). */
void replacement_write_result_json(FILE *fp, const ReplacementResult *res);

#endif /* YACHEOS_PAGE_REPLACEMENT_H */
