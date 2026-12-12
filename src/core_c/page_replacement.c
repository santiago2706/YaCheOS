#include "page_replacement.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

const char *replacement_algo_name(ReplacementAlgo algo) {
    switch (algo) {
        case PR_FIFO: return "FIFO";
        case PR_LRU: return "LRU";
        case PR_OPTIMAL: return "OPTIMAL";
    }
    return "UNKNOWN";
}

void replacement_free(ReplacementResult *res) {
    if (!res) return;
    free(res->trace);
    free(res->frame_pool);
    res->trace = NULL;
    res->frame_pool = NULL;
    res->trace_len = 0;
}

/*
 * Semantica identica al oraculo Python (tests_python/page_replacement.py):
 * - FIFO: victima = marco con menor instante de carga.
 * - LRU: victima = marco con menor ultimo uso.
 * - OPTIMAL: victima = marco cuyo proximo uso es mas lejano (nunca = infinito);
 *   los empates se resuelven por el primer marco en orden de ranura.
 * Los marcos se rellenan en orden y la victima se reemplaza en su misma ranura.
 */
int replacement_simulate(ReplacementAlgo algo, const int *refs, int n,
                         int frame_count, ReplacementResult *out) {
    if (!out) return -1;
    memset(out, 0, sizeof(*out));
    if (!refs || n < 1 || n > PR_MAX_REFERENCES ||
        frame_count < 1 || frame_count > PR_MAX_FRAMES) return -1;
    if (algo != PR_FIFO && algo != PR_LRU && algo != PR_OPTIMAL) return -1;
    for (int i = 0; i < n; i++) {
        if (refs[i] < 0) return -1;
    }

    int frames[PR_MAX_FRAMES];
    int loaded[PR_MAX_FRAMES];
    int last_used[PR_MAX_FRAMES];
    int next_use[PR_MAX_FRAMES];
    int *next_occ = NULL;

    out->trace = calloc((size_t)n, sizeof(ReplacementStep));
    out->frame_pool = calloc((size_t)n * (size_t)frame_count, sizeof(int));
    if (algo == PR_OPTIMAL) next_occ = malloc((size_t)n * sizeof(int));
    if (!out->trace || !out->frame_pool || (algo == PR_OPTIMAL && !next_occ)) {
        free(next_occ);
        replacement_free(out);
        return -1;
    }

    if (algo == PR_OPTIMAL) {
        /* next_occ[i]: siguiente posicion > i con la misma pagina (INT_MAX si no hay). */
        for (int i = n - 1; i >= 0; i--) {
            next_occ[i] = INT_MAX;
            for (int j = i + 1; j < n; j++) {
                if (refs[j] == refs[i]) { next_occ[i] = j; break; }
            }
        }
    }

    snprintf(out->algorithm, sizeof(out->algorithm), "%s", replacement_algo_name(algo));
    out->frame_count = frame_count;
    out->trace_len = n;

    int used = 0;
    for (int i = 0; i < n; i++) {
        int page = refs[i];
        int slot = -1;
        for (int k = 0; k < used; k++) {
            if (frames[k] == page) { slot = k; break; }
        }
        bool hit = slot >= 0;
        bool evicted_set = false;
        int victim = 0;

        if (hit) {
            out->hits++;
        } else {
            out->faults++;
            if (used < frame_count) {
                slot = used++;
            } else {
                int best = 0;
                for (int k = 1; k < frame_count; k++) {
                    if (algo == PR_FIFO) {
                        if (loaded[k] < loaded[best]) best = k;
                    } else if (algo == PR_LRU) {
                        if (last_used[k] < last_used[best]) best = k;
                    } else {
                        if (next_use[k] > next_use[best]) best = k;
                    }
                }
                slot = best;
                victim = frames[slot];
                evicted_set = true;
            }
            frames[slot] = page;
            loaded[slot] = i;
        }
        last_used[slot] = i;
        if (algo == PR_OPTIMAL) next_use[slot] = next_occ[i];

        ReplacementStep *step = &out->trace[i];
        step->index = i;
        step->page = page;
        step->frames = out->frame_pool + (size_t)i * (size_t)frame_count;
        memcpy(step->frames, frames, (size_t)used * sizeof(int));
        step->frame_len = used;
        step->hit = hit;
        step->fault = !hit;
        step->has_evicted = evicted_set;
        step->evicted = victim;
    }
    free(next_occ);
    return 0;
}

void replacement_write_result_json(FILE *fp, const ReplacementResult *res) {
    fprintf(fp, "{\"algorithm\": \"%s\", \"frame_count\": %d, \"hits\": %d, \"faults\": %d, \"trace\": [",
            res->algorithm, res->frame_count, res->hits, res->faults);
    for (int i = 0; i < res->trace_len; i++) {
        const ReplacementStep *s = &res->trace[i];
        fprintf(fp, "%s{\"index\": %d, \"page\": %d, \"frames\": [", i ? ", " : "", s->index, s->page);
        for (int k = 0; k < s->frame_len; k++) {
            fprintf(fp, "%s%d", k ? ", " : "", s->frames[k]);
        }
        fprintf(fp, "], \"hit\": %s, \"fault\": %s, \"evicted\": ",
                s->hit ? "true" : "false", s->fault ? "true" : "false");
        if (s->has_evicted) fprintf(fp, "%d}", s->evicted);
        else fprintf(fp, "null}");
    }
    fprintf(fp, "]}");
}

#ifndef PAGE_REPLACEMENT_NO_MAIN

static int fail(const char *msg) {
    fprintf(stderr, "{\"error\": \"%s\"}\n", msg);
    return 2;
}

/* Lee todo un stream en un buffer NUL-terminado (propiedad del llamador). */
static char *read_all(FILE *fp) {
    size_t cap = 4096, len = 0;
    char *buf = malloc(cap);
    if (!buf) return NULL;
    size_t got;
    while ((got = fread(buf + len, 1, cap - len - 1, fp)) > 0) {
        len += got;
        if (len + 1 >= cap) {
            if (cap > (size_t)1 << 24) { free(buf); return NULL; }
            char *bigger = realloc(buf, cap * 2);
            if (!bigger) { free(buf); return NULL; }
            buf = bigger;
            cap *= 2;
        }
    }
    buf[len] = '\0';
    return buf;
}

/* Parsea "[1, 2, 3]" a partir del '[' ; devuelve cantidad o -1. */
static int parse_int_array(const char *p, int *out, int max) {
    if (*p != '[') return -1;
    p++;
    int count = 0;
    for (;;) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (*p == ']') return count;
        char *end = NULL;
        long v = strtol(p, &end, 10);
        if (end == p || v < 0 || v > INT_MAX) return -1;
        if (count >= max) return -1;
        out[count++] = (int)v;
        p = end;
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (*p == ',') p++;
        else if (*p != ']') return -1;
    }
}

static const char *find_value(const char *json, const char *key) {
    char needle[32];
    snprintf(needle, sizeof(needle), "\"%s\"", key);
    const char *pos = strstr(json, needle);
    if (!pos) return NULL;
    pos = strchr(pos + strlen(needle), ':');
    if (!pos) return NULL;
    pos++;
    while (*pos == ' ' || *pos == '\t' || *pos == '\r' || *pos == '\n') pos++;
    return pos;
}

static int parse_refs_json(const char *json, int *refs, int *frames, bool *have_frames) {
    const char *v = find_value(json, "references");
    if (!v) v = find_value(json, "referencias");
    if (!v) return -1;
    int n = parse_int_array(v, refs, PR_MAX_REFERENCES);
    const char *f = find_value(json, "frames");
    if (f && (*f == '-' || (*f >= '0' && *f <= '9'))) {
        *frames = atoi(f);
        *have_frames = true;
    }
    return n;
}

static int parse_refs_csv(const char *csv, int *refs) {
    int count = 0;
    const char *p = csv;
    while (*p) {
        char *end = NULL;
        long v = strtol(p, &end, 10);
        if (end == p || v < 0 || v > INT_MAX || count >= PR_MAX_REFERENCES) return -1;
        refs[count++] = (int)v;
        p = end;
        if (*p == ',') p++;
        else if (*p != '\0') return -1;
    }
    return count;
}

int main(int argc, char *argv[]) {
    const char *file = NULL, *csv = NULL, *algo_arg = "ALL";
    int frames = 0;
    bool have_frames = false;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--file") == 0 && i + 1 < argc) file = argv[++i];
        else if (strcmp(argv[i], "--refs") == 0 && i + 1 < argc) csv = argv[++i];
        else if (strcmp(argv[i], "--algo") == 0 && i + 1 < argc) algo_arg = argv[++i];
        else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            char *end = NULL;
            long v = strtol(argv[++i], &end, 10);
            if (*end != '\0' || end == argv[i]) return fail("frames debe ser un entero");
            frames = (int)(v > INT_MAX ? INT_MAX : (v < INT_MIN ? INT_MIN : v));
            have_frames = true;
        } else return fail("argumento desconocido o incompleto");
    }

    int *refs = malloc(sizeof(int) * PR_MAX_REFERENCES);
    if (!refs) return fail("sin memoria");
    int n;
    if (csv) {
        n = parse_refs_csv(csv, refs);
    } else {
        FILE *fp = file ? fopen(file, "r") : stdin;
        if (!fp) { free(refs); return fail("no se pudo abrir el archivo de referencias"); }
        char *json = read_all(fp);
        if (file) fclose(fp);
        if (!json) { free(refs); return fail("no se pudo leer la entrada"); }
        bool json_frames = false;
        int jf = 0;
        n = parse_refs_json(json, refs, &jf, &json_frames);
        free(json);
        if (json_frames && !have_frames) { frames = jf; have_frames = true; }
    }
    if (n < 0) { free(refs); return fail("referencias invalidas (enteros no negativos, maximo 10000)"); }
    if (n == 0) { free(refs); return fail("lista de referencias vacia"); }
    if (!have_frames || frames <= 0) { free(refs); return fail("frames debe ser un entero positivo"); }
    if (frames > PR_MAX_FRAMES) { free(refs); return fail("frames excede el maximo de 256"); }

    bool run[3] = {false, false, false};
    if (strcmp(algo_arg, "ALL") == 0) run[0] = run[1] = run[2] = true;
    else if (strcmp(algo_arg, "FIFO") == 0) run[PR_FIFO] = true;
    else if (strcmp(algo_arg, "LRU") == 0) run[PR_LRU] = true;
    else if (strcmp(algo_arg, "OPTIMAL") == 0) run[PR_OPTIMAL] = true;
    else { free(refs); return fail("algoritmo no soportado (FIFO, LRU, OPTIMAL, ALL)"); }

    ReplacementResult results[3];
    memset(results, 0, sizeof(results));
    for (int a = 0; a < 3; a++) {
        if (!run[a]) continue;
        if (replacement_simulate((ReplacementAlgo)a, refs, n, frames, &results[a]) != 0) {
            for (int b = 0; b < a; b++) replacement_free(&results[b]);
            free(refs);
            return fail("fallo la simulacion de reemplazo");
        }
    }

    printf("{");
    bool first = true;
    for (int a = 0; a < 3; a++) {
        if (!run[a]) continue;
        printf("%s\"%s\": ", first ? "" : ", ", replacement_algo_name((ReplacementAlgo)a));
        replacement_write_result_json(stdout, &results[a]);
        first = false;
        replacement_free(&results[a]);
    }
    printf("}\n");
    free(refs);
    return 0;
}

#endif /* PAGE_REPLACEMENT_NO_MAIN */
