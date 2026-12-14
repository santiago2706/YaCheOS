CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -Werror -O2
BUILD_DIR = ../../build
BIN_DIR = ../../bin

ifeq ($(OS),Windows_NT)
EXE = .exe
else
EXE =
POSIX_TARGETS = process_demo
endif

SCHED_SRCS = queue.c scheduler_nonpreemptive.c scheduler_preemptive.c scheduler.c
MEM_SRCS = memory_contigous.c memory_paging.c memory_segmentation.c memory.c
ENGINE_SRCS = $(SCHED_SRCS) $(MEM_SRCS)

.PHONY: all test stress clean

all: $(POSIX_TARGETS) scheduler$(EXE) memory_cli$(EXE) vfs_cli$(EXE) page_replacement$(EXE) $(BUILD_DIR)/core_engine$(EXE) $(BIN_DIR)/scheduler$(EXE) $(BIN_DIR)/memory_translate$(EXE) $(BIN_DIR)/vfs_cli$(EXE) $(BIN_DIR)/page_replacement$(EXE)

$(BIN_DIR) $(BUILD_DIR):
	@mkdir "$@"

$(BIN_DIR)/scheduler$(EXE): $(SCHED_SRCS) pcb.h | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ $(SCHED_SRCS)

$(BIN_DIR)/memory_translate$(EXE): memory_translate.c | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ memory_translate.c

$(BIN_DIR)/vfs_cli$(EXE): vfs_cli.c vfs.c vfs.h | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ vfs_cli.c vfs.c

vfs_cli$(EXE): vfs_cli.c vfs.c vfs.h
	$(CC) $(CFLAGS) -o $@ vfs_cli.c vfs.c

$(BIN_DIR)/page_replacement$(EXE): page_replacement.c page_replacement.h | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ page_replacement.c

page_replacement$(EXE): page_replacement.c page_replacement.h
	$(CC) $(CFLAGS) -o $@ page_replacement.c

process_demo: process_demo.c
	$(CC) $(CFLAGS) -o process_demo process_demo.c

scheduler$(EXE): $(SCHED_SRCS) pcb.h
	$(CC) $(CFLAGS) -o $@ $(SCHED_SRCS)

memory_cli$(EXE): $(ENGINE_SRCS) pcb.h
	$(CC) $(CFLAGS) -DCORE_ENGINE_UNIFIED -o $@ $(ENGINE_SRCS)

$(BUILD_DIR)/core_engine$(EXE): $(ENGINE_SRCS) pcb.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -DCORE_ENGINE_UNIFIED -o $@ $(ENGINE_SRCS)

$(BUILD_DIR)/core_test$(EXE): main_test.c queue.c memory_contigous.c pcb.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -o $@ main_test.c queue.c memory_contigous.c

$(BUILD_DIR)/vfs_test$(EXE): test_vfs.c vfs.c vfs.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -o $@ test_vfs.c vfs.c

$(BUILD_DIR)/io_scheduler_test$(EXE): test_io_scheduler.c $(SCHED_SRCS) pcb.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -DCORE_ENGINE_UNIFIED -o $@ test_io_scheduler.c $(SCHED_SRCS) -lm

$(BUILD_DIR)/page_replacement_test$(EXE): test_page_replacement.c page_replacement.c page_replacement.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -DPAGE_REPLACEMENT_NO_MAIN -o $@ test_page_replacement.c page_replacement.c

$(BUILD_DIR)/stress_test$(EXE): stress_test.c $(SCHED_SRCS) memory_contigous.c memory_paging.c memory_segmentation.c pcb.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -DCORE_ENGINE_UNIFIED -o $@ stress_test.c $(SCHED_SRCS) memory_contigous.c memory_paging.c memory_segmentation.c

test: $(BUILD_DIR)/core_test$(EXE) $(BUILD_DIR)/vfs_test$(EXE) $(BUILD_DIR)/io_scheduler_test$(EXE) $(BUILD_DIR)/page_replacement_test$(EXE)
	$(BUILD_DIR)/core_test$(EXE)
	$(BUILD_DIR)/vfs_test$(EXE)
	$(BUILD_DIR)/io_scheduler_test$(EXE)
	$(BUILD_DIR)/page_replacement_test$(EXE)

stress: $(BUILD_DIR)/stress_test$(EXE)
	$(BUILD_DIR)/stress_test$(EXE)

clean:
	rm -f process_demo scheduler memory_cli vfs_cli page_replacement cpu_timeline.json
	rm -rf $(BUILD_DIR)/core_engine $(BUILD_DIR)/core_test $(BUILD_DIR)/vfs_test $(BUILD_DIR)/io_scheduler_test $(BUILD_DIR)/page_replacement_test $(BUILD_DIR)/stress_test
	rm -f $(BIN_DIR)/scheduler$(EXE) $(BIN_DIR)/memory_translate$(EXE) $(BIN_DIR)/vfs_cli$(EXE) $(BIN_DIR)/page_replacement$(EXE)
