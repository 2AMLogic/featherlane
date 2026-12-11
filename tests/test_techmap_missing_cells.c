#define _POSIX_C_SOURCE 200809L

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../logger.h"
#include "../dynmem.h"
#include "../logic.h"
#include "../techmap.h"
#include "../stdbridge.h"

static int32_t g_live_allocs = 0;
static int32_t g_total_allocs = 0;

void* malloc_c(uint32_t size) {
    void* p = malloc(size ? size : 1);
    if (p) {
        g_live_allocs++;
        g_total_allocs++;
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

static int test_missing_cell_def_relative(void) {
    char orig_cwd[4096];
    if (!getcwd(orig_cwd, sizeof(orig_cwd))) return 1;

    char tmpdir[] = "/tmp/fl-techmap-missing-rel-XXXXXX";
    if (!mkdtemp(tmpdir)) return 1;
    if (chdir(tmpdir) != 0) {
        rmdir(tmpdir);
        return 1;
    }

    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[4096];
    if (begin_capture(&saved_out, &tmp_out) != 0) {
        if (chdir(orig_cwd) != 0) {
            fprintf(stderr, "FAIL test_missing_cell_def_relative: failed to restore cwd\n");
        }
        rmdir(tmpdir);
        return 1;
    }

    SCL* scl = NULL;
    g_live_allocs = 0;
    g_total_allocs = 0;
    uint8_t rc = t_load_cell_def("cells.txt", &scl);
    int32_t leaks = g_live_allocs;
    int32_t allocs = g_total_allocs;

    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));

    int restore_rc = chdir(orig_cwd);
    int rmdir_rc = rmdir(tmpdir);
    if (restore_rc != 0 || rmdir_rc != 0) return 1;

    int failed = 0;
    if (rc == 0) {
        fprintf(stderr, "FAIL test_missing_cell_def_relative: expected non-zero return, got 0\n");
        failed = 1;
    }
    if (scl != NULL) {
        fprintf(stderr, "FAIL test_missing_cell_def_relative: expected scl to remain NULL\n");
        failed = 1;
    }
    if (leaks != 0 || allocs != 0) {
        fprintf(stderr, "FAIL test_missing_cell_def_relative: expected 0 allocations/leaks, got allocs=%d leaks=%d\n", allocs, leaks);
        failed = 1;
    }
    if (strstr(outbuf, "[ERROR") == NULL || strstr(outbuf, "cells.txt") == NULL) {
        fprintf(stderr, "FAIL test_missing_cell_def_relative: log missing ERROR or filename:\n%s\n", outbuf);
        failed = 1;
    }
    if (failed) return 1;

    printf("PASS test_missing_cell_def_relative\n");
    return 0;
}

static int test_missing_cell_def_path(void) {
    char tmpdir[] = "/tmp/fl-techmap-missing-path-XXXXXX";
    if (!mkdtemp(tmpdir)) return 1;

    char missing_path[512];
    snprintf(missing_path, sizeof(missing_path), "%s/no_such_cells.txt", tmpdir);

    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[4096];
    if (begin_capture(&saved_out, &tmp_out) != 0) {
        rmdir(tmpdir);
        return 1;
    }

    SCL* scl = NULL;
    g_live_allocs = 0;
    g_total_allocs = 0;
    uint8_t rc = t_load_cell_def(missing_path, &scl);
    int32_t leaks = g_live_allocs;
    int32_t allocs = g_total_allocs;

    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));
    if (rmdir(tmpdir) != 0) return 1;

    int failed = 0;
    if (rc == 0) {
        fprintf(stderr, "FAIL test_missing_cell_def_path: expected non-zero return, got 0\n");
        failed = 1;
    }
    if (scl != NULL) {
        fprintf(stderr, "FAIL test_missing_cell_def_path: expected scl to remain NULL\n");
        failed = 1;
    }
    if (leaks != 0 || allocs != 0) {
        fprintf(stderr, "FAIL test_missing_cell_def_path: expected 0 allocations/leaks, got allocs=%d leaks=%d\n", allocs, leaks);
        failed = 1;
    }
    if (strstr(outbuf, "[ERROR") == NULL || strstr(outbuf, missing_path) == NULL) {
        fprintf(stderr, "FAIL test_missing_cell_def_path: log missing ERROR or filename:\n%s\n", outbuf);
        failed = 1;
    }
    if (failed) return 1;

    printf("PASS test_missing_cell_def_path\n");
    return 0;
}

static int test_valid_cell_def_file(void) {
    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[16384];
    if (begin_capture(&saved_out, &tmp_out) != 0) return 1;

    SCL* scl = NULL;
    uint8_t rc = t_load_cell_def("cells.txt", &scl);

    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));

    int failed = 0;
    if (rc != 0) {
        fprintf(stderr, "FAIL test_valid_cell_def_file: expected rc=0, got %u:\n%s\n", rc, outbuf);
        failed = 1;
    }
    if (scl == NULL) {
        fprintf(stderr, "FAIL test_valid_cell_def_file: expected non-NULL scl\n");
        failed = 1;
    } else {
        if (scl->num_cells == 0 || scl->cells == NULL || scl->cell_height == 0 || scl->cell_width == 0) {
            fprintf(stderr, "FAIL test_valid_cell_def_file: incomplete SCL (num_cells=%u, h=%u, w=%u)\n",
                    scl->num_cells, scl->cell_height, scl->cell_width);
            failed = 1;
        }
        t_free_scl(scl);
    }
    if (strstr(outbuf, "[ERROR") != NULL) {
        fprintf(stderr, "FAIL test_valid_cell_def_file: unexpected ERROR in output:\n%s\n", outbuf);
        failed = 1;
    }
    if (failed) return 1;

    printf("PASS test_valid_cell_def_file\n");
    return 0;
}

int main(void) {
    int failures = 0;
    failures += test_missing_cell_def_relative();
    failures += test_missing_cell_def_path();
    failures += test_valid_cell_def_file();

    if (failures == 0) {
        printf("ALL TESTS PASSED\n");
    } else {
        printf("%d TEST(S) FAILED\n", failures);
    }
    return failures ? 1 : 0;
}
