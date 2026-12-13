#include "pcb.h"
#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

TimelineSegment *append_timeline_segment(ScheduleResult *res) {
    if (res->timeline_failed) return NULL;
    if (res->segment_count == res->segment_capacity) {
        const int max_capacity = INT_MAX / (int)sizeof(TimelineSegment);
        int capacity = res->segment_capacity == 0 ? INITIAL_TIMELINE_CAPACITY :
            (res->segment_capacity > max_capacity / 2 ? max_capacity : res->segment_capacity * 2);
        if (capacity <= res->segment_capacity) {
            res->timeline_failed = true;
            return NULL;
        }
        TimelineSegment *segments = realloc(res->segments, (size_t)capacity * sizeof(*segments));
        if (!segments) {
            res->timeline_failed = true;
            return NULL;
        }
        res->segments = segments;
        res->segment_capacity = capacity;
    }
    return &res->segments[res->segment_count++];
}

IOEvent *append_io_event(ScheduleResult *res) {
    if (res->timeline_failed) return NULL;
    if (res->io_event_count == res->io_event_capacity) {
        const int max_capacity = INT_MAX / (int)sizeof(IOEvent);
        int capacity = res->io_event_capacity == 0 ? INITIAL_IO_EVENTS_CAPACITY :
            (res->io_event_capacity > max_capacity / 2 ? max_capacity : res->io_event_capacity * 2);
        if (capacity <= res->io_event_capacity) {
            res->timeline_failed = true;
            return NULL;
        }
        IOEvent *events = realloc(res->io_events, (size_t)capacity * sizeof(*events));
        if (!events) {
            res->timeline_failed = true;
            return NULL;
        }
        res->io_events = events;
        res->io_event_capacity = capacity;
    }
    return &res->io_events[res->io_event_count++];
}

void record_cpu_tick(ScheduleResult *res, const Process *p, int start, int end) {
    if (start >= end) return;
    if (res->segment_count > 0) {
        TimelineSegment *last = &res->segments[res->segment_count - 1];
        if (last->pid == p->pid && last->end_time == start) {
            last->end_time = end;
            return;
        }
    }
    TimelineSegment *seg = append_timeline_segment(res);
    if (!seg) return;
    seg->pid = p->pid;
    memcpy(seg->name, p->name, sizeof(seg->name));
    seg->name[sizeof(seg->name) - 1] = '\0';
    seg->start_time = start;
    seg->end_time = end;
}

void record_io_event(ScheduleResult *res, const Process *p, int time, IOEventType type, int duration) {
    IOEvent *ev = append_io_event(res);
    if (!ev) return;
    ev->time = time;
    ev->pid = p->pid;
    memcpy(ev->name, p->name, sizeof(ev->name));
    ev->name[sizeof(ev->name) - 1] = '\0';
    ev->type = type;
    ev->duration = duration;
}

void init_schedule_result(ScheduleResult *out, const char *algo, int quantum,
                          int aging_interval, const Process *input, int n) {
    memset(out, 0, sizeof(ScheduleResult));
    snprintf(out->algorithm, sizeof(out->algorithm), "%s", algo ? algo : "");
    out->quantum = quantum;
    out->aging_interval = aging_interval;
    if (n < 0) n = 0;
    if (n > MAX_PROCESSES) n = MAX_PROCESSES;
    out->process_count = n;

    for (int i = 0; i < n; i++) {
        Process *p = &out->processes[i];
        *p = input[i];
        if (p->name[0] == '\0') {
            snprintf(p->name, sizeof(p->name), "P%d", p->pid);
        }
        if (p->burst_count <= 0) {
            p->burst_count = 1;
            p->bursts[0].type = BURST_CPU;
            p->bursts[0].duration = p->burst_time;
        }
        if (p->burst_count > MAX_BURSTS) {
            p->burst_count = MAX_BURSTS;
        }
        int total_cpu = 0;
        int total_io = 0;
        for (int b = 0; b < p->burst_count; b++) {
            if (p->bursts[b].type == BURST_IO) {
                total_io += p->bursts[b].duration;
            } else {
                total_cpu += p->bursts[b].duration;
            }
        }
        p->burst_time = total_cpu;
        p->total_io_time = total_io;
        p->remaining_time = total_cpu;
        p->current_burst_index = 0;
        p->current_burst_remaining = (p->burst_count > 0) ? p->bursts[0].duration : 0;
        p->effective_priority = p->priority;
        p->state = STATE_NEW;
        p->ready_since = p->arrival_time;
        p->start_time = -1;
        p->completion_time = 0;
        p->waiting_time = 0;
        p->turnaround_time = 0;
        p->response_time = 0;
        p->wait_ticks_since_boost = 0;
    }
}

void finalize_schedule_metrics(ScheduleResult *out) {
    double total_wait = 0.0, total_turn = 0.0, total_resp = 0.0;
    int max_completion = 0;
    for (int i = 0; i < out->process_count; i++) {
        Process *p = &out->processes[i];
        p->turnaround_time = p->completion_time - p->arrival_time;
        p->waiting_time = p->turnaround_time - p->burst_time - p->total_io_time;
        if (p->waiting_time < 0) p->waiting_time = 0;
        p->response_time = (p->start_time >= 0) ? (p->start_time - p->arrival_time) : 0;
        total_wait += p->waiting_time;
        total_turn += p->turnaround_time;
        total_resp += p->response_time;
        if (p->completion_time > max_completion) {
            max_completion = p->completion_time;
        }
    }
    out->total_time = max_completion;
    if (out->process_count > 0) {
        out->avg_waiting_time = total_wait / out->process_count;
        out->avg_turnaround_time = total_turn / out->process_count;
        out->avg_response_time = total_resp / out->process_count;
    }
    if (out->total_time > 0) {
        out->cpu_utilization = ((double)out->cpu_busy_time * 100.0) / (double)out->total_time;
        out->throughput = (double)out->process_count / (double)out->total_time;
    } else {
        out->cpu_utilization = 0.0;
        out->throughput = 0.0;
    }
}

int advance_idle_to_next_event(Process *processes, int n, int current_time) {
    int next_time = INT_MAX;
    for (int i = 0; i < n; i++) {
        const Process *p = &processes[i];
        if (p->state == STATE_NEW) {
            if (p->arrival_time < next_time) {
                next_time = p->arrival_time;
            }
        } else if (p->state == STATE_BLOCKED) {
            int wake_time = current_time + p->current_burst_remaining;
            if (wake_time < next_time) {
                next_time = wake_time;
            }
        }
    }
    if (next_time == INT_MAX) {
        return current_time;
    }
    int delta = next_time - current_time;
    if (delta < 1) delta = 1;
    for (int i = 0; i < n; i++) {
        if (processes[i].state == STATE_BLOCKED) {
            processes[i].current_burst_remaining -= delta;
            if (processes[i].current_burst_remaining < 0) {
                processes[i].current_burst_remaining = 0;
            }
        }
    }
    return current_time + delta;
}

bool advance_process_after_burst(ScheduleResult *out, Process *p, int current_time,
                                 int *completed, bool from_io) {
    if (from_io) {
        int io_dur = p->bursts[p->current_burst_index].duration;
        record_io_event(out, p, current_time, IO_EVENT_INTERRUPT, io_dur);
    }
    p->current_burst_index++;
    if (p->current_burst_index >= p->burst_count) {
        p->state = STATE_TERMINATED;
        p->completion_time = current_time;
        (*completed)++;
        return false;
    }
    p->current_burst_remaining = p->bursts[p->current_burst_index].duration;
    if (p->bursts[p->current_burst_index].type == BURST_IO) {
        p->state = STATE_BLOCKED;
        record_io_event(out, p, current_time, IO_EVENT_BLOCK, p->current_burst_remaining);
        return false;
    }
    p->state = STATE_READY;
    if (from_io) {
        p->ready_since = current_time;
        p->wait_ticks_since_boost = 0;
    }
    return true;
}

void process_io_completions(ScheduleResult *out, int current_time, int *completed, Queue *ready_queue) {
    for (;;) {
        int next = -1;
        for (int i = 0; i < out->process_count; i++) {
            Process *p = &out->processes[i];
            if (p->state == STATE_BLOCKED && p->current_burst_remaining == 0) {
                if (next == -1 || p->pid < out->processes[next].pid) {
                    next = i;
                }
            }
        }
        if (next == -1) break;
        Process *p = &out->processes[next];
        if (advance_process_after_burst(out, p, current_time, completed, true)) {
            if (ready_queue) {
                queue_enqueue(ready_queue, p);
            }
        }
    }
}

void process_new_arrivals(ScheduleResult *out, int current_time, Queue *ready_queue) {
    for (;;) {
        int next = -1;
        for (int i = 0; i < out->process_count; i++) {
            Process *p = &out->processes[i];
            if (p->state == STATE_NEW && p->arrival_time <= current_time) {
                if (next == -1 ||
                    p->arrival_time < out->processes[next].arrival_time ||
                    (p->arrival_time == out->processes[next].arrival_time &&
                     p->pid < out->processes[next].pid)) {
                    next = i;
                }
            }
        }
        if (next == -1) break;
        Process *p = &out->processes[next];
        if (p->burst_count > 0 && p->bursts[0].type == BURST_IO) {
            p->state = STATE_BLOCKED;
            record_io_event(out, p, current_time, IO_EVENT_BLOCK, p->current_burst_remaining);
        } else {
            p->state = STATE_READY;
            p->ready_since = p->arrival_time;
            if (ready_queue) {
                queue_enqueue(ready_queue, p);
            }
        }
    }
}

void free_schedule_result(ScheduleResult *res) {
    free(res->segments);
    res->segments = NULL;
    res->segment_count = 0;
    res->segment_capacity = 0;
    free(res->io_events);
    res->io_events = NULL;
    res->io_event_count = 0;
    res->io_event_capacity = 0;
}

static const char *find_top_level_key(const char *obj, const char *key) {
    size_t key_len = strlen(key);
    int brace_depth = 0;
    int bracket_depth = 0;
    bool in_string = false;
    bool escaped = false;

    for (const char *p = obj; *p != '\0'; p++) {
        if (in_string) {
            if (escaped) {
                escaped = false;
            } else if (*p == '\\') {
                escaped = true;
            } else if (*p == '"') {
                in_string = false;
            }
            continue;
        }
        if (*p == '{') {
            brace_depth++;
        } else if (*p == '}') {
            brace_depth--;
        } else if (*p == '[') {
            bracket_depth++;
        } else if (*p == ']') {
            bracket_depth--;
        } else if (*p == '"') {
            if (brace_depth == 1 && bracket_depth == 0 && strncmp(p, key, key_len) == 0) {
                const char *after = p + key_len;
                while (*after && isspace((unsigned char)*after)) after++;
                if (*after == ':') {
                    after++;
                    while (*after && isspace((unsigned char)*after)) after++;
                    return after;
                }
            }
            in_string = true;
        }
    }
    return NULL;
}

static bool extract_int_field(const char *obj, const char *key, int *out_val) {
    const char *val = find_top_level_key(obj, key);
    if (!val) return false;
    char *end = NULL;
    long parsed = strtol(val, &end, 10);
    if (end == val) return false;
    *out_val = (int)parsed;
    return true;
}

static bool extract_str_field(const char *obj, const char *key, char *out_str, size_t max_len) {
    const char *val = find_top_level_key(obj, key);
    if (!val || *val != '"') return false;
    val++;
    const char *end = val;
    while (*end && *end != '"') {
        if (*end == '\\' && end[1] != '\0') end++;
        end++;
    }
    if (*end != '"') return false;
    size_t len = (size_t)(end - val);
    if (len >= max_len) len = max_len - 1;
    memcpy(out_str, val, len);
    out_str[len] = '\0';
    return true;
}

static bool equals_ci(const char *a, const char *b) {
    while (*a && *b) {
        if (toupper((unsigned char)*a) != toupper((unsigned char)*b)) return false;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static int parse_bursts_array(const char *val, Process *p) {
    if (!val || *val != '[') return -1;
    const char *cursor = val + 1;
    p->burst_count = 0;

    while (*cursor) {
        while (*cursor && (isspace((unsigned char)*cursor) || *cursor == ',')) cursor++;
        if (*cursor == ']') break;
        if (*cursor != '{') return -1;

        const char *obj_start = cursor;
        int depth = 0;
        bool in_str = false;
        bool esc = false;
        while (*cursor) {
            if (in_str) {
                if (esc) esc = false;
                else if (*cursor == '\\') esc = true;
                else if (*cursor == '"') in_str = false;
            } else {
                if (*cursor == '"') in_str = true;
                else if (*cursor == '{') depth++;
                else if (*cursor == '}') {
                    depth--;
                    if (depth == 0) {
                        cursor++;
                        break;
                    }
                }
            }
            cursor++;
        }
        if (depth != 0) return -1;

        size_t obj_len = (size_t)(cursor - obj_start);
        if (obj_len >= 512) return -1;
        char sub[512];
        memcpy(sub, obj_start, obj_len);
        sub[obj_len] = '\0';

        char type_str[32] = {0};
        int duration = 0;
        bool has_type = extract_str_field(sub, "\"type\"", type_str, sizeof(type_str)) ||
                        extract_str_field(sub, "\"tipo\"", type_str, sizeof(type_str));
        bool has_dur = extract_int_field(sub, "\"duration\"", &duration) ||
                       extract_int_field(sub, "\"duracion\"", &duration);
        if (!has_type || !has_dur || duration <= 0) return -1;

        BurstType btype;
        if (equals_ci(type_str, "CPU")) {
            btype = BURST_CPU;
        } else if (equals_ci(type_str, "IO") || equals_ci(type_str, "E/S") || equals_ci(type_str, "ES")) {
            btype = BURST_IO;
        } else {
            return -1;
        }

        if (p->burst_count >= MAX_BURSTS) return -1;
        p->bursts[p->burst_count].type = btype;
        p->bursts[p->burst_count].duration = duration;
        p->burst_count++;
    }

    if (*cursor != ']' || p->burst_count == 0) return -1;

    int total_cpu = 0;
    int total_io = 0;
    for (int i = 0; i < p->burst_count; i++) {
        if (p->bursts[i].type == BURST_IO) {
            total_io += p->bursts[i].duration;
        } else {
            total_cpu += p->bursts[i].duration;
        }
    }
    if (total_cpu <= 0) return -1;
    p->burst_time = total_cpu;
    p->total_io_time = total_io;
    return 0;
}

int load_processes_from_json(const char *filepath, Process *out_procs, int max_procs) {
    FILE *fp = fopen(filepath, "r");
    if (!fp) return -1;

    char line[16384];
    size_t used = 0;
    int ch;
    int brace_depth = 0;
    bool in_string = false, escaped = false;
    int count = 0;

    while ((ch = fgetc(fp)) != EOF) {
        if (brace_depth == 0) {
            if (in_string) {
                if (escaped) escaped = false;
                else if (ch == '\\') escaped = true;
                else if (ch == '"') in_string = false;
                continue;
            }
            if (ch == '"') {
                in_string = true;
                continue;
            }
            if (ch != '{') continue;
            brace_depth = 1;
            used = 0;
            line[used++] = (char)ch;
            continue;
        }

        if (used + 1 >= sizeof(line)) {
            fclose(fp);
            return -1;
        }
        line[used++] = (char)ch;

        if (in_string) {
            if (escaped) escaped = false;
            else if (ch == '\\') escaped = true;
            else if (ch == '"') in_string = false;
            continue;
        }
        if (ch == '"') {
            in_string = true;
            continue;
        }
        if (ch == '{') {
            brace_depth++;
            continue;
        }
        if (ch == '}') {
            brace_depth--;
            if (brace_depth > 0) continue;
        } else {
            continue;
        }

        line[used] = '\0';
        if (find_top_level_key(line, "\"pid\"")) {
            if (count >= max_procs) {
                fclose(fp);
                return -1;
            }
            Process p;
            memset(&p, 0, sizeof(Process));
            p.priority = 1;
            p.memory_kb = 64;
            extract_str_field(line, "\"nombre\"", p.name, sizeof(p.name));
            extract_int_field(line, "\"llegada\"", &p.arrival_time);
            extract_int_field(line, "\"rafaga\"", &p.burst_time);
            extract_int_field(line, "\"prioridad\"", &p.priority);
            extract_int_field(line, "\"memoria\"", &p.memory_kb);
            extract_int_field(line, "\"pid\"", &p.pid);
            extract_str_field(line, "\"name\"", p.name, sizeof(p.name));
            extract_int_field(line, "\"arrival_time\"", &p.arrival_time);
            extract_int_field(line, "\"burst_time\"", &p.burst_time);
            extract_int_field(line, "\"priority\"", &p.priority);
            extract_int_field(line, "\"memory_kb\"", &p.memory_kb);

            const char *bursts_val = find_top_level_key(line, "\"bursts\"");
            if (!bursts_val) bursts_val = find_top_level_key(line, "\"rafagas\"");

            if (bursts_val) {
                if (parse_bursts_array(bursts_val, &p) != 0) {
                    fclose(fp);
                    return -1;
                }
            } else {
                int io_start = -1;
                int io_duration = 0;
                bool has_io_start = extract_int_field(line, "\"io_start\"", &io_start) ||
                                    extract_int_field(line, "\"io_inicio\"", &io_start);
                bool has_io_dur = extract_int_field(line, "\"io_duration\"", &io_duration) ||
                                  extract_int_field(line, "\"io_duracion\"", &io_duration);

                if (p.burst_time <= 0) {
                    fclose(fp);
                    return -1;
                }
                if (has_io_dur && io_duration < 0) {
                    fclose(fp);
                    return -1;
                }
                if (has_io_start && (io_start < 0 || io_start > p.burst_time)) {
                    fclose(fp);
                    return -1;
                }
                if (has_io_dur && io_duration > 0) {
                    if (!has_io_start) io_start = p.burst_time;
                    p.burst_count = 0;
                    if (io_start > 0) {
                        p.bursts[p.burst_count].type = BURST_CPU;
                        p.bursts[p.burst_count].duration = io_start;
                        p.burst_count++;
                    }
                    p.bursts[p.burst_count].type = BURST_IO;
                    p.bursts[p.burst_count].duration = io_duration;
                    p.burst_count++;
                    if (p.burst_time - io_start > 0) {
                        p.bursts[p.burst_count].type = BURST_CPU;
                        p.bursts[p.burst_count].duration = p.burst_time - io_start;
                        p.burst_count++;
                    }
                    p.total_io_time = io_duration;
                } else {
                    p.burst_count = 1;
                    p.bursts[0].type = BURST_CPU;
                    p.bursts[0].duration = p.burst_time;
                    p.total_io_time = 0;
                }
            }

            if (p.pid <= 0 || p.arrival_time < 0 || p.burst_time <= 0 || p.priority <= 0) {
                fclose(fp);
                return -1;
            }
            for (int i = 0; i < count; i++) {
                if (out_procs[i].pid == p.pid) {
                    fclose(fp);
                    return -1;
                }
            }
            p.remaining_time = p.burst_time;
            p.current_burst_index = 0;
            p.current_burst_remaining = (p.burst_count > 0) ? p.bursts[0].duration : 0;
            p.effective_priority = p.priority;
            if (p.name[0] == '\0') {
                snprintf(p.name, sizeof(p.name), "P%d", p.pid);
            }
            out_procs[count++] = p;
        }
    }
    fclose(fp);
    return (brace_depth != 0 || in_string) ? -1 : count;
}

static void write_schedule_stream(FILE *fp, const ScheduleResult *res) {
    fprintf(fp, "{\n");
    fprintf(fp, "  \"algorithm\": \"%s\",\n", res->algorithm);
    int total_time = res->total_time;
    if (total_time == 0) {
        for (int i = 0; i < res->process_count; i++) {
            if (res->processes[i].completion_time > total_time)
                total_time = res->processes[i].completion_time;
        }
    }
    fprintf(fp, "  \"total_time\": %d,\n", total_time);
    fprintf(fp, "  \"average_waiting_time\": %.2f,\n", res->avg_waiting_time);
    fprintf(fp, "  \"average_turnaround_time\": %.2f,\n", res->avg_turnaround_time);
    fprintf(fp, "  \"average_response_time\": %.2f,\n", res->avg_response_time);
    fprintf(fp, "  \"cpu_utilization\": %.2f,\n", res->cpu_utilization);
    fprintf(fp, "  \"throughput\": %.4f,\n", res->throughput);
    if (res->quantum > 0) {
        fprintf(fp, "  \"quantum\": %d,\n", res->quantum);
    }
    if (res->aging_interval > 0) {
        fprintf(fp, "  \"aging_interval\": %d,\n", res->aging_interval);
    }
    fprintf(fp, "  \"timeline\": [\n");
    for (int i = 0; i < res->segment_count; i++) {
        const TimelineSegment *s = &res->segments[i];
        fprintf(fp, "    {\"pid\": %d, \"name\": \"%s\", \"start\": %d, \"end\": %d, \"duration\": %d}%s\n",
                s->pid, s->name, s->start_time, s->end_time, s->end_time - s->start_time,
                (i + 1 < res->segment_count) ? "," : "");
    }
    fprintf(fp, "  ],\n");
    fprintf(fp, "  \"io_events\": [\n");
    for (int i = 0; i < res->io_event_count; i++) {
        const IOEvent *ev = &res->io_events[i];
        const char *ev_name = (ev->type == IO_EVENT_BLOCK) ? "IO_BLOCK" : "IO_INTERRUPT";
        fprintf(fp, "    {\"time\": %d, \"pid\": %d, \"name\": \"%s\", \"event\": \"%s\", \"duration\": %d}%s\n",
                ev->time, ev->pid, ev->name, ev_name, ev->duration,
                (i + 1 < res->io_event_count) ? "," : "");
    }
    fprintf(fp, "  ],\n");
    fprintf(fp, "  \"processes\": [\n");
    for (int i = 0; i < res->process_count; i++) {
        const Process *p = &res->processes[i];
        fprintf(fp,
                "    {\"pid\": %d, \"name\": \"%s\", \"arrival_time\": %d, \"burst_time\": %d, "
                "\"arrival\": %d, \"burst\": %d, \"io_time\": %d, \"memory_kb\": %d, "
                "\"priority\": %d, \"start_time\": %d, \"completion_time\": %d, "
                "\"waiting_time\": %d, \"turnaround_time\": %d, \"response_time\": %d}%s\n",
                p->pid, p->name, p->arrival_time, p->burst_time,
                p->arrival_time, p->burst_time, p->total_io_time, p->memory_kb, p->priority,
                p->start_time, p->completion_time, p->waiting_time,
                p->turnaround_time, p->response_time,
                (i + 1 < res->process_count) ? "," : "");
    }
    fprintf(fp, "  ],\n");
    fprintf(fp, "  \"metrics\": {\n");
    fprintf(fp, "    \"avg_waiting_time\": %.2f,\n", res->avg_waiting_time);
    fprintf(fp, "    \"avg_turnaround_time\": %.2f,\n", res->avg_turnaround_time);
    fprintf(fp, "    \"avg_response_time\": %.2f,\n", res->avg_response_time);
    fprintf(fp, "    \"cpu_utilization\": %.2f,\n", res->cpu_utilization);
    fprintf(fp, "    \"throughput\": %.4f\n", res->throughput);
    fprintf(fp, "  }\n");
    fprintf(fp, "}\n");
}

void print_schedule_json(const ScheduleResult *res, const char *out_filepath) {
    write_schedule_stream(stdout, res);
    if (out_filepath && out_filepath[0] != '\0') {
        FILE *fp = fopen(out_filepath, "w");
        if (fp) {
            write_schedule_stream(fp, res);
            fclose(fp);
        }
    }
}

#ifndef CORE_ENGINE_UNIFIED
int main(int argc, char *argv[]) {
    const char *algo = "FCFS";
    const char *filepath = "data/procesos_semana4.json";
    const char *outpath = "cpu_timeline.json";
    int quantum = 4;
    int aging = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--algo") == 0 && i + 1 < argc) {
            algo = argv[++i];
        } else if (strcmp(argv[i], "--file") == 0 && i + 1 < argc) {
            filepath = argv[++i];
        } else if (strcmp(argv[i], "--quantum") == 0 && i + 1 < argc) {
            quantum = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--aging") == 0 && i + 1 < argc) {
            aging = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) {
            outpath = argv[++i];
        }
    }

    Process procs[MAX_PROCESSES];
    int n = load_processes_from_json(filepath, procs, MAX_PROCESSES);
    if (n <= 0) {
        fprintf(stderr, "{\"error\": \"No se pudo cargar el archivo %s\"}\n", filepath);
        return EXIT_FAILURE;
    }

    ScheduleResult result;
    if (strcmp(algo, "FCFS") == 0) {
        schedule_fcfs(procs, n, &result);
    } else if (strcmp(algo, "SJF") == 0) {
        schedule_sjf(procs, n, &result);
    } else if (strcmp(algo, "RR") == 0 || strcmp(algo, "ROUNDROBIN") == 0) {
        schedule_rr(procs, n, quantum, &result);
    } else if (strcmp(algo, "PRIORITY") == 0 || strcmp(algo, "PRIORIDAD") == 0) {
        schedule_priority_nonpreemptive(procs, n, &result);
    } else if (strcmp(algo, "PRIORITY_PREEMPTIVE") == 0) {
        schedule_priority_preemptive(procs, n, aging, &result);
    } else {
        fprintf(stderr, "{\"error\": \"Algoritmo no soportado: %s\"}\n", algo);
        return EXIT_FAILURE;
    }

    if (result.timeline_failed) {
        fprintf(stderr, "{\"error\": \"No se pudo reservar memoria para la traza CPU\"}\n");
        free_schedule_result(&result);
        return EXIT_FAILURE;
    }
    print_schedule_json(&result, outpath);
    free_schedule_result(&result);
    return EXIT_SUCCESS;
}
#endif
