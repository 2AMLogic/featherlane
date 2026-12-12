#define _POSIX_C_SOURCE 200809L

#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../logger.h"
#include "../dynmem.h"
#include "../logic.h"
#include "../techmap.h"
#include "../utils.h"
#include "../stdbridge.h"
#include "../pdn.h"
#include "../placer.h"

typedef struct AllocRecord {
    void* ptr;
    uint32_t size;
    uint32_t place_call_idx;
    int active;
} AllocRecord;

static AllocRecord* g_records = NULL;
static size_t g_record_count = 0;
static size_t g_record_cap = 0;

static int g_tracking_place = 0;
static uint32_t g_place_alloc_call = 0;
static uint32_t g_fail_at_call = 0;
static uint32_t g_fail_on_size = 0;
static uint32_t g_fail_size_hits = 0;
static uint32_t g_fail_size_nth = 0;
static int g_poison_allocs = 0;

static int32_t g_live_allocs = 0;
static int32_t g_double_frees = 0;
static int32_t g_invalid_frees = 0;

static void tracker_reset(void) {
    free(g_records);
    g_records = NULL;
    g_record_count = 0;
    g_record_cap = 0;
    g_tracking_place = 0;
    g_place_alloc_call = 0;
    g_fail_at_call = 0;
    g_fail_on_size = 0;
    g_fail_size_hits = 0;
    g_fail_size_nth = 0;
    g_poison_allocs = 0;
    g_live_allocs = 0;
    g_double_frees = 0;
    g_invalid_frees = 0;
}

static void tracker_record_alloc(void* ptr, uint32_t size, uint32_t place_call_idx) {
    if (g_record_count == g_record_cap) {
        size_t new_cap = g_record_cap ? g_record_cap * 2 : 256;
        AllocRecord* next = (AllocRecord*)realloc(g_records, new_cap * sizeof(AllocRecord));
        if (!next) {
            fprintf(stderr, "FATAL: tracker realloc failed\n");
            abort();
        }
        g_records = next;
        g_record_cap = new_cap;
    }
    g_records[g_record_count].ptr = ptr;
    g_records[g_record_count].size = size;
    g_records[g_record_count].place_call_idx = place_call_idx;
    g_records[g_record_count].active = 1;
    g_record_count++;
    g_live_allocs++;
}

static int tracker_call_was_freed(uint32_t call_idx) {
    for (size_t i = 0; i < g_record_count; i++) {
        if (g_records[i].place_call_idx == call_idx) {
            return g_records[i].active == 0;
        }
    }
    return 0;
}

static int tracker_ptr_was_freed(const void* ptr) {
    for (size_t i = g_record_count; i > 0; i--) {
        if (g_records[i - 1].ptr == ptr) {
            return g_records[i - 1].active == 0;
        }
    }
    return 0;
}

void* malloc_c(uint32_t size) {
    uint32_t call_idx = 0;
    if (g_tracking_place) {
        g_place_alloc_call++;
        call_idx = g_place_alloc_call;
        if (g_fail_at_call != 0 && call_idx == g_fail_at_call) {
            return NULL;
        }
        if (g_fail_on_size != 0 && size == g_fail_on_size) {
            g_fail_size_hits++;
            if (g_fail_size_hits == g_fail_size_nth) {
                return NULL;
            }
        }
    }
    size_t alloc_size = size ? (size_t)size : 1;
    void* p = malloc(alloc_size);
    if (p) {
        if (g_tracking_place && g_poison_allocs) {
            memset(p, 0x5A, alloc_size);
        }
        tracker_record_alloc(p, size, call_idx);
    }
    return p;
}

void free_c(const void* ptr) {
    if (!ptr) return;
    for (size_t i = g_record_count; i > 0; i--) {
        if (g_records[i - 1].ptr == ptr) {
            if (g_records[i - 1].active) {
                g_records[i - 1].active = 0;
                g_live_allocs--;
                free((void*)ptr);
            } else {
                g_double_frees++;
            }
            return;
        }
    }
    g_invalid_frees++;
}

void dynmem_reset(void) {}
void dynmem_mark(void) {}
void dynmem_clean(void) {}
void dynmem_stat(void) {}

static int begin_capture(int* saved_stdout, FILE** tmp_out) {
    fflush(stdout);
    *tmp_out = tmpfile();
    if (!*tmp_out) return -1;
    *saved_stdout = dup(STDOUT_FILENO);
    if (*saved_stdout < 0) {
        fclose(*tmp_out);
        *tmp_out = NULL;
        return -1;
    }
    if (dup2(fileno(*tmp_out), STDOUT_FILENO) < 0) {
        close(*saved_stdout);
        fclose(*tmp_out);
        *tmp_out = NULL;
        return -1;
    }
    return 0;
}

static void end_capture(int saved_stdout, FILE* tmp_out, char* buf, size_t buf_size) {
    fflush(stdout);
    dup2(saved_stdout, STDOUT_FILENO);
    close(saved_stdout);
    rewind(tmp_out);
    size_t n = fread(buf, 1, buf_size - 1, tmp_out);
    buf[n] = '\0';
    fclose(tmp_out);
}

static void cleanup_renders_dir(const char* tmpdir) {
    char renders_path[512];
    snprintf(renders_path, sizeof(renders_path), "%s/renders", tmpdir);
    DIR* dir = opendir(renders_path);
    if (dir) {
        struct dirent* ent;
        while ((ent = readdir(dir)) != NULL) {
            if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
            char fpath[1024];
            snprintf(fpath, sizeof(fpath), "%s/%s", renders_path, ent->d_name);
            unlink(fpath);
        }
        closedir(dir);
        rmdir(renders_path);
    }
    rmdir(tmpdir);
}

typedef struct TestCells {
    SCL scl;
    StandardCell input_cell;
    StandardCell output_cell;
    StandardCell buffer_cell;
    StandardCell clockbuffer_cell;
    StandardCell tap_cell;
    StandardCell diode_cell;
    StandardCell fill_cell;
    StandardCell inv_cell;
} TestCells;

static void init_stdcell(StandardCell* cell, const char* name, uint8_t width) {
    memset(cell, 0, sizeof(*cell));
    cell->name = (char*)name;
    cell->widths[0] = width;
    cell->size_options[0] = 1;
}

static void init_test_scl(TestCells* tc) {
    memset(tc, 0, sizeof(*tc));
    init_stdcell(&tc->input_cell, "IN", 2);
    init_stdcell(&tc->output_cell, "OUT", 2);
    init_stdcell(&tc->buffer_cell, "BUF", 2);
    init_stdcell(&tc->clockbuffer_cell, "CLKBUF", 2);
    init_stdcell(&tc->tap_cell, "TAP", 1);
    init_stdcell(&tc->diode_cell, "DIODE", 1);
    init_stdcell(&tc->inv_cell, "INV", 2);
    memset(&tc->fill_cell, 0, sizeof(tc->fill_cell));
    tc->fill_cell.name = "FILL";
    tc->fill_cell.widths[0] = 1;
    tc->fill_cell.widths[1] = 2;
    tc->fill_cell.widths[2] = 4;
    tc->fill_cell.widths[3] = 8;
    tc->fill_cell.size_options[0] = 1;
    tc->fill_cell.size_options[1] = 2;
    tc->fill_cell.size_options[2] = 4;
    tc->fill_cell.size_options[3] = 8;

    tc->scl.cell_width = 1;
    tc->scl.cell_height = 1;
    tc->scl.input_cell = &tc->input_cell;
    tc->scl.output_cell = &tc->output_cell;
    tc->scl.buffer_cell = &tc->buffer_cell;
    tc->scl.clockbuffer_cell = &tc->clockbuffer_cell;
    tc->scl.tap_cell = &tc->tap_cell;
    tc->scl.diode_cell = &tc->diode_cell;
    tc->scl.fill_cell = &tc->fill_cell;
    tc->scl.cells = &tc->inv_cell;
    tc->scl.num_cells = 1;
}

typedef struct TestCircuit {
    CellMapping* in_map;
    CellMapping* inv_map;
    CellMapping* out_map;
    CellMapping** in_outputs;
    CellMapping** inv_outputs;
    NetlistEntry in_entry;
    NetlistEntry out_entry;
} TestCircuit;

static void init_test_circuit(TestCells* tc, TestCircuit* circ) {
    memset(circ, 0, sizeof(*circ));
    circ->in_map = (CellMapping*)malloc_c(sizeof(CellMapping));
    circ->inv_map = (CellMapping*)malloc_c(sizeof(CellMapping));
    circ->out_map = (CellMapping*)malloc_c(sizeof(CellMapping));
    memset(circ->in_map, 0, sizeof(CellMapping));
    memset(circ->inv_map, 0, sizeof(CellMapping));
    memset(circ->out_map, 0, sizeof(CellMapping));

    circ->in_map->cell = tc->scl.input_cell;
    circ->inv_map->cell = &tc->inv_cell;
    circ->out_map->cell = tc->scl.output_cell;

    circ->in_outputs = (CellMapping**)malloc_c(sizeof(CellMapping*));
    circ->in_outputs[0] = circ->inv_map;
    circ->in_map->cell_outputs = circ->in_outputs;
    circ->in_map->num_outputs = 1;

    circ->inv_map->cell_inputs[0] = circ->in_map;
    circ->inv_outputs = (CellMapping**)malloc_c(sizeof(CellMapping*));
    circ->inv_outputs[0] = circ->out_map;
    circ->inv_map->cell_outputs = circ->inv_outputs;
    circ->inv_map->num_outputs = 1;

    circ->out_map->cell_inputs[0] = circ->inv_map;

    circ->in_entry.value = circ->in_map;
    circ->out_entry.value = circ->out_map;
}

static int test_oom_row_buffers_frees_temps_and_clears_output(void) {
    tracker_reset();
    TestCells tc;
    init_test_scl(&tc);
    TestCircuit circ;
    init_test_circuit(&tc, &circ);

    Rect core_area = {.x = 0, .y = 0, .width = 50, .height = 50};
    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    CellMapping* placements = (CellMapping*)0x1;

    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[4096];
    if (begin_capture(&saved_out, &tmp_out) != 0) {
        tracker_reset();
        return 1;
    }

    g_tracking_place = 1;
    g_fail_at_call = 1;
    g_poison_allocs = 1;
    uint8_t rc = place(&tc.scl, &pdn, core_area, 100000, 80, 100000, 49, 1, 14,
                       &circ.in_entry, &circ.out_entry, NULL, 0, &placements, 0x12345678UL);
    g_tracking_place = 0;

    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));

    int failed = 0;
    if (rc != 1) {
        fprintf(stderr, "FAIL test_oom_row_buffers: expected rc=1, got %u\n", rc);
        failed = 1;
    }
    if (placements != NULL) {
        fprintf(stderr, "FAIL test_oom_row_buffers: expected *f_placements==NULL, got %p\n", (void*)placements);
        failed = 1;
    }
    if (!tracker_call_was_freed(2)) {
        fprintf(stderr, "FAIL test_oom_row_buffers: row_buffer_temps (alloc call #2) leaked\n");
        failed = 1;
    }
    if (!tracker_ptr_was_freed(circ.in_map) || !tracker_ptr_was_freed(circ.inv_map) || !tracker_ptr_was_freed(circ.out_map)) {
        fprintf(stderr, "FAIL test_oom_row_buffers: placement nodes not freed\n");
        failed = 1;
    }
    free_c(circ.in_outputs);
    free_c(circ.inv_outputs);
    if (g_live_allocs != 0 || g_double_frees != 0 || g_invalid_frees != 0) {
        fprintf(stderr, "FAIL test_oom_row_buffers: live=%d double_frees=%d invalid_frees=%d\n",
                g_live_allocs, g_double_frees, g_invalid_frees);
        failed = 1;
    }

    tracker_reset();
    if (failed) return 1;
    printf("PASS test_oom_row_buffers_frees_temps_and_clears_output\n");
    return 0;
}

static int test_oom_row_buffer_temps_skips_unallocated_heads(void) {
    tracker_reset();
    TestCells tc;
    init_test_scl(&tc);
    TestCircuit circ;
    init_test_circuit(&tc, &circ);

    Rect core_area = {.x = 0, .y = 0, .width = 50, .height = 50};
    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    CellMapping* placements = (CellMapping*)0x1;

    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[4096];
    if (begin_capture(&saved_out, &tmp_out) != 0) {
        tracker_reset();
        return 1;
    }

    g_tracking_place = 1;
    g_fail_at_call = 2;
    g_poison_allocs = 1;
    uint8_t rc = place(&tc.scl, &pdn, core_area, 100000, 80, 100000, 49, 1, 14,
                       &circ.in_entry, &circ.out_entry, NULL, 0, &placements, 0x12345678UL);
    g_tracking_place = 0;

    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));

    int failed = 0;
    if (rc != 1) {
        fprintf(stderr, "FAIL test_oom_row_buffer_temps: expected rc=1, got %u\n", rc);
        failed = 1;
    }
    if (placements != NULL) {
        fprintf(stderr, "FAIL test_oom_row_buffer_temps: expected *f_placements==NULL, got %p\n", (void*)placements);
        failed = 1;
    }
    if (!tracker_call_was_freed(1)) {
        fprintf(stderr, "FAIL test_oom_row_buffer_temps: row_buffers (alloc call #1) leaked\n");
        failed = 1;
    }
    if (!tracker_ptr_was_freed(circ.in_map) || !tracker_ptr_was_freed(circ.inv_map) || !tracker_ptr_was_freed(circ.out_map)) {
        fprintf(stderr, "FAIL test_oom_row_buffer_temps: placement nodes not freed\n");
        failed = 1;
    }
    free_c(circ.in_outputs);
    free_c(circ.inv_outputs);
    if (g_live_allocs != 0 || g_double_frees != 0 || g_invalid_frees != 0) {
        fprintf(stderr, "FAIL test_oom_row_buffer_temps: live=%d double_frees=%d invalid_frees=%d\n",
                g_live_allocs, g_double_frees, g_invalid_frees);
        failed = 1;
    }

    tracker_reset();
    if (failed) return 1;
    printf("PASS test_oom_row_buffer_temps_skips_unallocated_heads\n");
    return 0;
}

static int test_oom_both_row_buffers_clears_output(void) {
    tracker_reset();
    TestCells tc;
    init_test_scl(&tc);
    TestCircuit circ;
    init_test_circuit(&tc, &circ);

    Rect core_area = {.x = 0, .y = 0, .width = 50, .height = 50};
    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    CellMapping* placements = (CellMapping*)0x1;

    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[4096];
    if (begin_capture(&saved_out, &tmp_out) != 0) {
        tracker_reset();
        return 1;
    }

    g_tracking_place = 1;
    g_fail_on_size = (uint32_t)(sizeof(RowBufferHead*) * (core_area.height + 1));
    g_fail_size_nth = 1;
    g_fail_at_call = 2;
    uint8_t rc = place(&tc.scl, &pdn, core_area, 100000, 80, 100000, 49, 1, 14,
                       &circ.in_entry, &circ.out_entry, NULL, 0, &placements, 0x12345678UL);
    g_tracking_place = 0;

    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));

    int failed = 0;
    if (rc != 1) {
        fprintf(stderr, "FAIL test_oom_both_row_buffers: expected rc=1, got %u\n", rc);
        failed = 1;
    }
    if (placements != NULL) {
        fprintf(stderr, "FAIL test_oom_both_row_buffers: expected *f_placements==NULL, got %p\n", (void*)placements);
        failed = 1;
    }
    free_c(circ.in_outputs);
    free_c(circ.inv_outputs);
    if (g_live_allocs != 0 || g_double_frees != 0 || g_invalid_frees != 0) {
        fprintf(stderr, "FAIL test_oom_both_row_buffers: live=%d double_frees=%d invalid_frees=%d\n",
                g_live_allocs, g_double_frees, g_invalid_frees);
        failed = 1;
    }

    tracker_reset();
    if (failed) return 1;
    printf("PASS test_oom_both_row_buffers_clears_output\n");
    return 0;
}

static int test_late_failure_clears_output_no_double_free(void) {
    char orig_cwd[4096];
    if (!getcwd(orig_cwd, sizeof(orig_cwd))) return 1;
    char tmpdir[] = "/tmp/fl-placer-cleanup-late-XXXXXX";
    if (!mkdtemp(tmpdir)) return 1;
    char renders_dir[512];
    snprintf(renders_dir, sizeof(renders_dir), "%s/renders", tmpdir);
    if (mkdir(renders_dir, 0700) != 0) {
        rmdir(tmpdir);
        return 1;
    }
    if (chdir(tmpdir) != 0) {
        cleanup_renders_dir(tmpdir);
        return 1;
    }

    tracker_reset();
    TestCells tc;
    init_test_scl(&tc);
    TestCircuit circ;
    init_test_circuit(&tc, &circ);

    Rect core_area = {.x = 0, .y = 0, .width = 50, .height = 50};
    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    CellMapping* placements = (CellMapping*)0x1;

    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[16384];
    if (begin_capture(&saved_out, &tmp_out) != 0) {
        if (chdir(orig_cwd) != 0) {
            fprintf(stderr, "FAIL test_late_failure: failed to restore cwd\n");
        }
        cleanup_renders_dir(tmpdir);
        tracker_reset();
        return 1;
    }

    g_tracking_place = 1;
    g_fail_on_size = (uint32_t)sizeof(CellMapping);
    g_fail_size_nth = 1;
    uint8_t rc = place(&tc.scl, &pdn, core_area, 100000, 80, 100000, 49, 1, 14,
                       &circ.in_entry, &circ.out_entry, NULL, 0, &placements, 0x12345678UL);
    g_tracking_place = 0;

    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));
    int chdir_rc = chdir(orig_cwd);
    cleanup_renders_dir(tmpdir);

    int failed = 0;
    if (chdir_rc != 0) {
        fprintf(stderr, "FAIL test_late_failure: failed to restore cwd\n");
        failed = 1;
    }
    if (rc != 1) {
        fprintf(stderr, "FAIL test_late_failure: expected rc=1, got %u\n", rc);
        failed = 1;
    }
    if (placements != NULL) {
        fprintf(stderr, "FAIL test_late_failure: expected *f_placements==NULL, got %p\n", (void*)placements);
        failed = 1;
    }
    if (g_double_frees != 0) {
        fprintf(stderr, "FAIL test_late_failure: detected %d double-free(s) (row_buffer_temps not cleared after free?)\n", g_double_frees);
        failed = 1;
    }
    if (g_invalid_frees != 0) {
        fprintf(stderr, "FAIL test_late_failure: detected %d invalid free(s)\n", g_invalid_frees);
        failed = 1;
    }
    if (!tracker_call_was_freed(1) || !tracker_call_was_freed(2)) {
        fprintf(stderr, "FAIL test_late_failure: row_buffers or row_buffer_temps not freed\n");
        failed = 1;
    }
    for (uint32_t i = 0; i < core_area.height + 1; i++) {
        if (!tracker_call_was_freed(3 + i)) {
            fprintf(stderr, "FAIL test_late_failure: RowBufferHead[%u] (alloc call #%u) leaked\n", i, 3 + i);
            failed = 1;
            break;
        }
    }
    if (!tracker_ptr_was_freed(circ.in_map) || !tracker_ptr_was_freed(circ.inv_map) || !tracker_ptr_was_freed(circ.out_map)) {
        fprintf(stderr, "FAIL test_late_failure: placement nodes not freed\n");
        failed = 1;
    }
    free_c(circ.in_outputs);
    free_c(circ.inv_outputs);
    if (g_live_allocs != 0) {
        fprintf(stderr, "FAIL test_late_failure: %d allocation(s) still live (row buffer heads / io_cells entries leaked)\n", g_live_allocs);
        failed = 1;
    }

    for (size_t i = 0; i < g_record_count; i++) {
        if (g_records[i].active) {
            free(g_records[i].ptr);
            g_records[i].active = 0;
        }
    }
    tracker_reset();
    if (failed) return 1;
    printf("PASS test_late_failure_clears_output_no_double_free\n");
    return 0;
}

static int test_oom_row_buffer_head_at(uint32_t fail_row, const char* name) {
    tracker_reset();
    TestCells tc;
    init_test_scl(&tc);
    TestCircuit circ;
    init_test_circuit(&tc, &circ);

    Rect core_area = {.x = 0, .y = 0, .width = 50, .height = 50};
    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    CellMapping* placements = (CellMapping*)0x1;

    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[4096];
    if (begin_capture(&saved_out, &tmp_out) != 0) {
        tracker_reset();
        return 1;
    }

    g_tracking_place = 1;
    g_fail_on_size = (uint32_t)sizeof(RowBufferHead);
    g_fail_size_nth = fail_row + 1;
    g_poison_allocs = 1;
    uint8_t rc = place(&tc.scl, &pdn, core_area, 100000, 80, 100000, 49, 1, 14,
                       &circ.in_entry, &circ.out_entry, NULL, 0, &placements, 0x12345678UL);
    g_tracking_place = 0;

    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));

    int failed = 0;
    if (rc != 1) {
        fprintf(stderr, "FAIL %s: expected rc=1, got %u\n", name, rc);
        failed = 1;
    }
    if (placements != NULL) {
        fprintf(stderr, "FAIL %s: expected *f_placements==NULL, got %p\n", name, (void*)placements);
        failed = 1;
    }
    if (strstr(outbuf, "ERROR") == NULL) {
        fprintf(stderr, "FAIL %s: expected error log on head OOM, got:\n%s\n", name, outbuf);
        failed = 1;
    }
    if (!tracker_call_was_freed(1) || !tracker_call_was_freed(2)) {
        fprintf(stderr, "FAIL %s: row_buffers or row_buffer_temps leaked\n", name);
        failed = 1;
    }
    for (uint32_t i = 0; i < fail_row; i++) {
        if (!tracker_call_was_freed(3 + i)) {
            fprintf(stderr, "FAIL %s: previously allocated RowBufferHead[%u] leaked\n", name, i);
            failed = 1;
            break;
        }
    }
    if (!tracker_ptr_was_freed(circ.in_map) || !tracker_ptr_was_freed(circ.inv_map) || !tracker_ptr_was_freed(circ.out_map)) {
        fprintf(stderr, "FAIL %s: placement nodes not freed\n", name);
        failed = 1;
    }
    free_c(circ.in_outputs);
    free_c(circ.inv_outputs);
    if (g_live_allocs != 0 || g_double_frees != 0 || g_invalid_frees != 0) {
        fprintf(stderr, "FAIL %s: live=%d double_frees=%d invalid_frees=%d\n",
                name, g_live_allocs, g_double_frees, g_invalid_frees);
        failed = 1;
    }

    for (size_t i = 0; i < g_record_count; i++) {
        if (g_records[i].active) {
            free(g_records[i].ptr);
            g_records[i].active = 0;
        }
    }
    tracker_reset();
    if (failed) return 1;
    printf("PASS %s\n", name);
    return 0;
}

static int test_success_path_frees_row_buffers_keeps_placements(void) {
    char orig_cwd[4096];
    if (!getcwd(orig_cwd, sizeof(orig_cwd))) return 1;
    char tmpdir[] = "/tmp/fl-placer-cleanup-rb-XXXXXX";
    if (!mkdtemp(tmpdir)) return 1;
    char renders_dir[512];
    snprintf(renders_dir, sizeof(renders_dir), "%s/renders", tmpdir);
    if (mkdir(renders_dir, 0700) != 0) {
        rmdir(tmpdir);
        return 1;
    }
    if (chdir(tmpdir) != 0) {
        cleanup_renders_dir(tmpdir);
        return 1;
    }

    tracker_reset();
    TestCells tc;
    init_test_scl(&tc);
    TestCircuit circ;
    init_test_circuit(&tc, &circ);

    Rect core_area = {.x = 0, .y = 0, .width = 50, .height = 50};
    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    CellMapping* placements = NULL;

    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[16384];
    if (begin_capture(&saved_out, &tmp_out) != 0) {
        if (chdir(orig_cwd) != 0) {
            fprintf(stderr, "FAIL test_success_path_frees_row_buffers: failed to restore cwd\n");
        }
        cleanup_renders_dir(tmpdir);
        tracker_reset();
        return 1;
    }

    g_tracking_place = 1;
    uint8_t rc = place(&tc.scl, &pdn, core_area, 100000, 80, 100000, 49, 1, 14,
                       &circ.in_entry, &circ.out_entry, NULL, 0, &placements, 0x69141FB62169694UL);
    g_tracking_place = 0;

    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));
    int chdir_rc = chdir(orig_cwd);
    cleanup_renders_dir(tmpdir);

    int failed = 0;
    if (chdir_rc != 0 || rc != 0 || placements == NULL) {
        fprintf(stderr, "FAIL test_success_path_frees_row_buffers: chdir=%d rc=%u placements=%p\n%s\n",
                chdir_rc, rc, (void*)placements, outbuf);
        failed = 1;
    }
    if (g_double_frees != 0 || g_invalid_frees != 0) {
        fprintf(stderr, "FAIL test_success_path_frees_row_buffers: double=%d invalid=%d\n",
                g_double_frees, g_invalid_frees);
        failed = 1;
    }
    if (!tracker_call_was_freed(1) || !tracker_call_was_freed(2)) {
        fprintf(stderr, "FAIL test_success_path_frees_row_buffers: row_buffers or row_buffer_temps leaked on success\n");
        failed = 1;
    }
    for (uint32_t i = 0; i < core_area.height + 1; i++) {
        if (!tracker_call_was_freed(3 + i)) {
            fprintf(stderr, "FAIL test_success_path_frees_row_buffers: RowBufferHead[%u] leaked on success\n", i);
            failed = 1;
            break;
        }
    }
    for (uint32_t i = 0; i < 5; i++) {
        uint32_t call_idx = 3 + core_area.height + 1 + i;
        if (!tracker_call_was_freed(call_idx)) {
            fprintf(stderr, "FAIL test_success_path_frees_row_buffers: initial RowBufferEntry (alloc call #%u) leaked on success\n", call_idx);
            failed = 1;
            break;
        }
    }

    if (placements != NULL) {
        if (placements->prev_node != NULL) {
            fprintf(stderr, "FAIL test_success_path_frees_row_buffers: placements head has non-NULL prev_node\n");
            failed = 1;
        }
        int seen_in = 0, seen_inv = 0, seen_out = 0;
        CellMapping* prev = NULL;
        CellMapping* cur = placements;
        while (cur) {
            if (cur->prev_node != prev) {
                fprintf(stderr, "FAIL test_success_path_frees_row_buffers: broken prev_node link in placements\n");
                failed = 1;
                break;
            }
            if (cur == circ.in_map) seen_in = 1;
            if (cur == circ.inv_map) seen_inv = 1;
            if (cur == circ.out_map) seen_out = 1;
            if (cur->cell == NULL || cur->x >= core_area.width || cur->y >= core_area.height) {
                fprintf(stderr, "FAIL test_success_path_frees_row_buffers: corrupted CellMapping in placements\n");
                failed = 1;
                break;
            }
            for (uint16_t k = 0; k < cur->num_outputs; k++) {
                if (cur->cell_outputs == NULL || cur->cell_outputs[k] == NULL) {
                    fprintf(stderr, "FAIL test_success_path_frees_row_buffers: corrupted cell_outputs in placements\n");
                    failed = 1;
                    break;
                }
            }
            prev = cur;
            cur = cur->next_node;
        }
        if (!seen_in || !seen_inv || !seen_out) {
            fprintf(stderr, "FAIL test_success_path_frees_row_buffers: missing original cells in placements (%d,%d,%d)\n",
                    seen_in, seen_inv, seen_out);
            failed = 1;
        }
        cur = placements;
        while (cur) {
            CellMapping* next = cur->next_node;
            if (cur->cell_outputs) free_c(cur->cell_outputs);
            free_c(cur);
            cur = next;
        }
    }

    if (g_live_allocs != 0 || g_double_frees != 0 || g_invalid_frees != 0) {
        fprintf(stderr, "FAIL test_success_path_frees_row_buffers: live=%d double_frees=%d invalid_frees=%d after freeing placements\n",
                g_live_allocs, g_double_frees, g_invalid_frees);
        failed = 1;
    }

    tracker_reset();
    if (failed) return 1;
    printf("PASS test_success_path_frees_row_buffers_keeps_placements\n");
    return 0;
}

static int run_success_snapshot(uint64_t seed, uint32_t out_coords[3][2]) {
    char orig_cwd[4096];
    if (!getcwd(orig_cwd, sizeof(orig_cwd))) return 1;
    char tmpdir[] = "/tmp/fl-placer-cleanup-ok-XXXXXX";
    if (!mkdtemp(tmpdir)) return 1;
    char renders_dir[512];
    snprintf(renders_dir, sizeof(renders_dir), "%s/renders", tmpdir);
    if (mkdir(renders_dir, 0700) != 0) {
        rmdir(tmpdir);
        return 1;
    }
    if (chdir(tmpdir) != 0) {
        cleanup_renders_dir(tmpdir);
        return 1;
    }

    tracker_reset();
    TestCells tc;
    init_test_scl(&tc);
    TestCircuit circ;
    init_test_circuit(&tc, &circ);

    Rect core_area = {.x = 0, .y = 0, .width = 50, .height = 50};
    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    CellMapping* placements = NULL;

    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[16384];
    if (begin_capture(&saved_out, &tmp_out) != 0) {
        if (chdir(orig_cwd) != 0) {
            fprintf(stderr, "FAIL test_success_path: failed to restore cwd\n");
        }
        cleanup_renders_dir(tmpdir);
        tracker_reset();
        return 1;
    }

    g_tracking_place = 1;
    uint8_t rc = place(&tc.scl, &pdn, core_area, 100000, 80, 100000, 49, 1, 14,
                       &circ.in_entry, &circ.out_entry, NULL, 0, &placements, seed);
    g_tracking_place = 0;

    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));
    int chdir_rc = chdir(orig_cwd);
    cleanup_renders_dir(tmpdir);

    int failed = 0;
    if (chdir_rc != 0 || rc != 0 || placements == NULL || g_double_frees != 0 || g_invalid_frees != 0) {
        fprintf(stderr, "FAIL test_success_path: chdir=%d rc=%u placements=%p double=%d invalid=%d\n%s\n",
                chdir_rc, rc, (void*)placements, g_double_frees, g_invalid_frees, outbuf);
        failed = 1;
    } else {
        out_coords[0][0] = circ.in_map->x;
        out_coords[0][1] = circ.in_map->y;
        out_coords[1][0] = circ.inv_map->x;
        out_coords[1][1] = circ.inv_map->y;
        out_coords[2][0] = circ.out_map->x;
        out_coords[2][1] = circ.out_map->y;
    }

    for (size_t i = 0; i < g_record_count; i++) {
        if (g_records[i].active) {
            free(g_records[i].ptr);
            g_records[i].active = 0;
        }
    }
    tracker_reset();
    return failed;
}

static int test_success_path_deterministic(void) {
    uint32_t coords_a[3][2];
    uint32_t coords_b[3][2];
    if (run_success_snapshot(0x69141FB62169694UL, coords_a) != 0) return 1;
    if (run_success_snapshot(0x69141FB62169694UL, coords_b) != 0) return 1;
    for (int i = 0; i < 3; i++) {
        if (coords_a[i][0] != coords_b[i][0] || coords_a[i][1] != coords_b[i][1]) {
            fprintf(stderr, "FAIL test_success_path_deterministic: cell %d moved (%u,%u) vs (%u,%u)\n",
                    i, coords_a[i][0], coords_a[i][1], coords_b[i][0], coords_b[i][1]);
            return 1;
        }
    }
    printf("PASS test_success_path_deterministic\n");
    return 0;
}

int main(void) {
    int failed = 0;
    failed |= test_oom_row_buffers_frees_temps_and_clears_output();
    failed |= test_late_failure_clears_output_no_double_free();
    failed |= test_oom_both_row_buffers_clears_output();
    failed |= test_oom_row_buffer_temps_skips_unallocated_heads();
    failed |= test_success_path_deterministic();
    failed |= test_success_path_frees_row_buffers_keeps_placements();
    failed |= test_oom_row_buffer_head_at(0, "test_oom_row_buffer_head_row0");
    failed |= test_oom_row_buffer_head_at(25, "test_oom_row_buffer_head_middle");
    failed |= test_oom_row_buffer_head_at(50, "test_oom_row_buffer_head_io_cells");
    if (failed) {
        fprintf(stderr, "SOME TESTS FAILED\n");
        return 1;
    }
    printf("ALL TESTS PASSED\n");
    return 0;
}
