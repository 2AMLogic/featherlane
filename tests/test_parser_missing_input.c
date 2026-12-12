#define _POSIX_C_SOURCE 200809L

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../logger.h"
#include "../dynmem.h"
#include "../node.h"
#include "../parser.h"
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

static int test_missing_input_relative(void) {
    char orig_cwd[4096];
    if (!getcwd(orig_cwd, sizeof(orig_cwd))) return 1;

    char tmpdir[] = "/tmp/fl-parser-missing-rel-XXXXXX";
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
            fprintf(stderr, "FAIL test_missing_input_relative: failed to restore cwd\n");
        }
        rmdir(tmpdir);
        return 1;
    }

    char missing_rel[] = "no_such_design.txt";
    uint32_t last_line = 0;
    Node* pgm_comb = NULL;
    Node* pgm_seq = NULL;
    char* cn1 = NULL;
    char* cn2 = NULL;
    g_live_allocs = 0;
    g_total_allocs = 0;
    uint8_t rc = t_parse(missing_rel, &last_line, &pgm_comb, &pgm_seq, &cn1, &cn2);
    int32_t leaks = g_live_allocs;
    int32_t allocs = g_total_allocs;

    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));

    int restore_rc = chdir(orig_cwd);
    int rmdir_rc = rmdir(tmpdir);
    if (restore_rc != 0 || rmdir_rc != 0) return 1;

    int failed = 0;
    if (rc != IO_ERROR) {
        fprintf(stderr, "FAIL test_missing_input_relative: expected IO_ERROR (%u), got %u\n", IO_ERROR, rc);
        failed = 1;
    }
    if (pgm_comb != NULL || pgm_seq != NULL || cn1 != NULL || cn2 != NULL) {
        fprintf(stderr, "FAIL test_missing_input_relative: expected output pointers to remain NULL\n");
        failed = 1;
    }
    if (leaks != 0 || allocs != 0) {
        fprintf(stderr, "FAIL test_missing_input_relative: expected 0 allocations/leaks, got allocs=%d leaks=%d\n", allocs, leaks);
        failed = 1;
    }
    if (strstr(outbuf, "[ERROR") == NULL || strstr(outbuf, missing_rel) == NULL) {
        fprintf(stderr, "FAIL test_missing_input_relative: log missing ERROR or filename:\n%s\n", outbuf);
        failed = 1;
    }
    if (failed) return 1;

    printf("PASS test_missing_input_relative\n");
    return 0;
}

static int test_missing_input_path(void) {
    char tmpdir[] = "/tmp/fl-parser-missing-path-XXXXXX";
    if (!mkdtemp(tmpdir)) return 1;

    char missing_path[512];
    snprintf(missing_path, sizeof(missing_path), "%s/definitely-not-a-file.txt", tmpdir);

    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[4096];
    if (begin_capture(&saved_out, &tmp_out) != 0) {
        rmdir(tmpdir);
        return 1;
    }

    uint32_t last_line = 0;
    Node* pgm_comb = NULL;
    Node* pgm_seq = NULL;
    char* cn1 = NULL;
    char* cn2 = NULL;
    g_live_allocs = 0;
    g_total_allocs = 0;
    uint8_t rc = t_parse(missing_path, &last_line, &pgm_comb, &pgm_seq, &cn1, &cn2);
    int32_t leaks = g_live_allocs;
    int32_t allocs = g_total_allocs;

    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));
    if (rmdir(tmpdir) != 0) return 1;

    int failed = 0;
    if (rc != IO_ERROR) {
        fprintf(stderr, "FAIL test_missing_input_path: expected IO_ERROR (%u), got %u\n", IO_ERROR, rc);
        failed = 1;
    }
    if (pgm_comb != NULL || pgm_seq != NULL || cn1 != NULL || cn2 != NULL) {
        fprintf(stderr, "FAIL test_missing_input_path: expected output pointers to remain NULL\n");
        failed = 1;
    }
    if (leaks != 0 || allocs != 0) {
        fprintf(stderr, "FAIL test_missing_input_path: expected 0 allocations/leaks, got allocs=%d leaks=%d\n", allocs, leaks);
        failed = 1;
    }
    if (strstr(outbuf, "[ERROR") == NULL || strstr(outbuf, missing_path) == NULL) {
        fprintf(stderr, "FAIL test_missing_input_path: log missing ERROR or filename:\n%s\n", outbuf);
        failed = 1;
    }
    if (failed) return 1;

    printf("PASS test_missing_input_path\n");
    return 0;
}

static int test_null_input(void) {
    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[4096];
    if (begin_capture(&saved_out, &tmp_out) != 0) return 1;

    uint32_t last_line = 0;
    Node* pgm_comb = NULL;
    Node* pgm_seq = NULL;
    char* cn1 = NULL;
    char* cn2 = NULL;
    g_live_allocs = 0;
    g_total_allocs = 0;
    uint8_t rc = t_parse(NULL, &last_line, &pgm_comb, &pgm_seq, &cn1, &cn2);
    int32_t leaks = g_live_allocs;
    int32_t allocs = g_total_allocs;

    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));

    int failed = 0;
    if (rc != IO_ERROR) {
        fprintf(stderr, "FAIL test_null_input: expected IO_ERROR (%u), got %u\n", IO_ERROR, rc);
        failed = 1;
    }
    if (pgm_comb != NULL || pgm_seq != NULL || cn1 != NULL || cn2 != NULL) {
        fprintf(stderr, "FAIL test_null_input: expected output pointers to remain NULL\n");
        failed = 1;
    }
    if (leaks != 0 || allocs != 0) {
        fprintf(stderr, "FAIL test_null_input: expected 0 allocations/leaks, got allocs=%d leaks=%d\n", allocs, leaks);
        failed = 1;
    }
    if (strstr(outbuf, "[ERROR") == NULL || strstr(outbuf, "(null)") == NULL) {
        fprintf(stderr, "FAIL test_null_input: log missing ERROR or (null):\n%s\n", outbuf);
        failed = 1;
    }
    if (failed) return 1;

    printf("PASS test_null_input\n");
    return 0;
}

static int test_prerror_io_error(void) {
    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[256];
    if (begin_capture(&saved_out, &tmp_out) != 0) return 1;

    t_prerror(IO_ERROR);

    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));

    if (strcmp(outbuf, "I/O Error") != 0) {
        fprintf(stderr, "FAIL test_prerror_io_error: expected \"I/O Error\", got \"%s\"\n", outbuf);
        return 1;
    }

    printf("PASS test_prerror_io_error\n");
    return 0;
}

static int test_valid_input_file(void) {
    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[32768];
    if (begin_capture(&saved_out, &tmp_out) != 0) return 1;

    char valid_path[] = "samples/mcpu.txt";
    uint32_t last_line = 0;
    Node* pgm_comb = NULL;
    Node* pgm_seq = NULL;
    char* cn1 = NULL;
    char* cn2 = NULL;
    uint8_t rc = t_parse(valid_path, &last_line, &pgm_comb, &pgm_seq, &cn1, &cn2);

    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));

    int failed = 0;
    if (rc != NO_ERROR) {
        fprintf(stderr, "FAIL test_valid_input_file: expected NO_ERROR, got %u:\n%s\n", rc, outbuf);
        failed = 1;
    }
    if (pgm_comb == NULL || pgm_comb->next_node == NULL || pgm_seq == NULL || pgm_seq->next_node == NULL) {
        fprintf(stderr, "FAIL test_valid_input_file: expected non-empty ASTs\n");
        failed = 1;
    }
    if (cn1 == NULL || strcmp(cn1, "clk") != 0 || cn2 == NULL || strcmp(cn2, "clk_n") != 0) {
        fprintf(stderr, "FAIL test_valid_input_file: unexpected clocks (%s, %s)\n",
                cn1 ? cn1 : "(null)", cn2 ? cn2 : "(null)");
        failed = 1;
    }
    if (strstr(outbuf, "[ERROR") != NULL) {
        fprintf(stderr, "FAIL test_valid_input_file: unexpected ERROR in output:\n%s\n", outbuf);
        failed = 1;
    }
    if (pgm_comb != NULL || pgm_seq != NULL) {
        free_pgms(pgm_comb, pgm_seq);
    }
    if (cn1 != NULL) free_c(cn1);
    if (cn2 != NULL) free_c(cn2);
    if (failed) return 1;

    printf("PASS test_valid_input_file\n");
    return 0;
}

int main(void) {
    int failures = 0;
    failures += test_missing_input_relative();
    failures += test_missing_input_path();
    failures += test_null_input();
    failures += test_prerror_io_error();
    failures += test_valid_input_file();

    if (failures == 0) {
        printf("ALL TESTS PASSED\n");
    } else {
        printf("%d TEST(S) FAILED\n", failures);
    }
    return failures ? 1 : 0;
}
