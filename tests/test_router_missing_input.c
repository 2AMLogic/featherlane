#define _POSIX_C_SOURCE 200809L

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
#include "../router.h"

#ifdef VISUALIZE
uint32_t p_get_color(float temperature) {
    (void)temperature;
    return 0x008080;
}
#endif

static int32_t g_live_allocs = 0;

void* malloc_c(uint32_t size) {
    void* p = malloc(size ? size : 1);
    if (p) {
        g_live_allocs++;
    }
    return p;
}

void free_c(const void* ptr) {
    if (ptr) {
        g_live_allocs--;
        free((void*)ptr);
    }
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

static void init_cell(StandardCell* cell, const char* name, uint8_t width) {
    memset(cell, 0, sizeof(*cell));
    cell->name = (char*)name;
    cell->widths[0] = width;
    cell->size_options[0] = 1;
    cell->input_locs[0][0] = (Point){.x = 1, .y = 3};
    cell->output_locs[0] = (Point){.x = 3, .y = 3};
}

static int test_missing_driver_single_target(void) {
    SCL scl;
    memset(&scl, 0, sizeof(scl));
    scl.cell_width = 1;
    scl.cell_height = 7;

    StandardCell drv_cell, tgt_cell;
    init_cell(&drv_cell, "drv_cell_", 4);
    init_cell(&tgt_cell, "tgt_cell_", 4);
    scl.cells = &drv_cell;
    scl.num_cells = 1;

    CellMapping head, src, dst;
    memset(&head, 0, sizeof(head));
    memset(&src, 0, sizeof(src));
    memset(&dst, 0, sizeof(dst));

    head.cell = &drv_cell;
    head.x = 0;
    head.y = 0;
    head.next_node = &src;

    src.cell = &drv_cell;
    src.x = 1;
    src.y = 1;
    src.prev_node = &head;
    src.next_node = &dst;
    CellMapping* src_outs[1] = {&dst};
    src.cell_outputs = src_outs;
    src.num_outputs = 1;

    dst.cell = &tgt_cell;
    dst.x = 8;
    dst.y = 1;
    dst.prev_node = &src;

    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    Rect core = {.x = 0, .y = 0, .width = 20, .height = 4};

    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[16384];
    if (begin_capture(&saved_out, &tmp_out) != 0) return 1;

    g_live_allocs = 0;
    uint8_t rc = route(&head, &scl, core, 3, 35, 18, 200, 30, 1, 0, &pdn);
    int32_t leaks = g_live_allocs;

    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));

    int failed = 0;
    if (rc != 1) {
        fprintf(stderr, "FAIL test_missing_driver_single_target: expected rc=1, got %u\n", rc);
        failed = 1;
    }
    if (leaks != 0) {
        fprintf(stderr, "FAIL test_missing_driver_single_target: leaked %d allocation(s)\n", leaks);
        failed = 1;
    }
    if (strstr(outbuf, "drv_cell_") == NULL || strstr(outbuf, "tgt_cell_") == NULL) {
        fprintf(stderr, "FAIL test_missing_driver_single_target: log missing driver/target cell names:\n%s\n", outbuf);
        failed = 1;
    }
    if (strstr(outbuf, "cell_inputs[]") == NULL) {
        fprintf(stderr, "FAIL test_missing_driver_single_target: log missing cell_inputs[] explanation:\n%s\n", outbuf);
        failed = 1;
    }
    if (strstr(outbuf, "Failed to allocate") != NULL) {
        fprintf(stderr, "FAIL test_missing_driver_single_target: unexpected allocation failure message:\n%s\n", outbuf);
        failed = 1;
    }
    if (failed) return 1;

    printf("PASS test_missing_driver_single_target\n");
    return 0;
}

static int test_missing_driver_second_target(void) {
    SCL scl;
    memset(&scl, 0, sizeof(scl));
    scl.cell_width = 1;
    scl.cell_height = 7;

    StandardCell drv_cell, ok_cell, bad_cell, other_cell;
    init_cell(&drv_cell, "inv_drv_", 4);
    init_cell(&ok_cell, "buf_ok_", 4);
    init_cell(&bad_cell, "nand_bad_", 4);
    init_cell(&other_cell, "other_", 4);
    scl.cells = &drv_cell;
    scl.num_cells = 1;

    CellMapping head, src, ok_dst, bad_dst, other;
    memset(&head, 0, sizeof(head));
    memset(&src, 0, sizeof(src));
    memset(&ok_dst, 0, sizeof(ok_dst));
    memset(&bad_dst, 0, sizeof(bad_dst));
    memset(&other, 0, sizeof(other));

    head.cell = &other_cell;
    head.x = 0;
    head.y = 0;
    head.next_node = &src;

    src.cell = &drv_cell;
    src.x = 1;
    src.y = 1;
    src.prev_node = &head;
    src.next_node = &ok_dst;
    CellMapping* src_outs[2] = {&ok_dst, &bad_dst};
    src.cell_outputs = src_outs;
    src.num_outputs = 2;

    ok_dst.cell = &ok_cell;
    ok_dst.x = 6;
    ok_dst.y = 1;
    ok_dst.prev_node = &src;
    ok_dst.next_node = &bad_dst;
    ok_dst.cell_inputs[0] = &src;

    bad_dst.cell = &bad_cell;
    bad_dst.x = 12;
    bad_dst.y = 1;
    bad_dst.prev_node = &ok_dst;
    bad_dst.next_node = &other;
    for (uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
        bad_dst.cell_inputs[i] = &other;
    }

    other.cell = &other_cell;
    other.x = 1;
    other.y = 2;
    other.prev_node = &bad_dst;

    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    Rect core = {.x = 0, .y = 0, .width = 24, .height = 4};

    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[16384];
    if (begin_capture(&saved_out, &tmp_out) != 0) return 1;

    g_live_allocs = 0;
    uint8_t rc = route(&head, &scl, core, 3, 35, 18, 200, 30, 1, 0, &pdn);
    int32_t leaks = g_live_allocs;

    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));

    int failed = 0;
    if (rc != 1) {
        fprintf(stderr, "FAIL test_missing_driver_second_target: expected rc=1, got %u\n", rc);
        failed = 1;
    }
    if (leaks != 0) {
        fprintf(stderr, "FAIL test_missing_driver_second_target: leaked %d allocation(s)\n", leaks);
        failed = 1;
    }
    if (strstr(outbuf, "inv_drv_") == NULL || strstr(outbuf, "nand_bad_") == NULL) {
        fprintf(stderr, "FAIL test_missing_driver_second_target: log missing driver/target cell names:\n%s\n", outbuf);
        failed = 1;
    }
    if (strstr(outbuf, "buf_ok_") != NULL) {
        fprintf(stderr, "FAIL test_missing_driver_second_target: log unexpectedly named valid target:\n%s\n", outbuf);
        failed = 1;
    }
    if (strstr(outbuf, "cell_inputs[]") == NULL) {
        fprintf(stderr, "FAIL test_missing_driver_second_target: log missing cell_inputs[] explanation:\n%s\n", outbuf);
        failed = 1;
    }
    if (failed) return 1;

    printf("PASS test_missing_driver_second_target\n");
    return 0;
}

int main(void) {
    char orig_cwd[4096];
    if (!getcwd(orig_cwd, sizeof(orig_cwd))) return 1;

    char tmpdir[] = "/tmp/fl-router-missing-input-XXXXXX";
    if (!mkdtemp(tmpdir)) return 1;
    if (chdir(tmpdir) != 0) return 1;
    if (mkdir("renders", 0755) != 0) return 1;

    int failures = 0;
    failures += test_missing_driver_single_target();
    failures += test_missing_driver_second_target();

    if (chdir(orig_cwd) != 0) return 1;
    char cmd[512];
    snprintf(cmd, sizeof(cmd), "rm -rf %s", tmpdir);
    if (system(cmd) != 0) return 1;

    if (failures == 0) {
        printf("ALL TESTS PASSED\n");
    } else {
        printf("%d TEST(S) FAILED\n", failures);
    }
    return failures ? 1 : 0;
}
