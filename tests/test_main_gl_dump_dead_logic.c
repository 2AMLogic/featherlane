#define _POSIX_C_SOURCE 200809L

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define main fl_main_under_test
#include "../main.c"
#undef main

#ifdef VERILOG_DUMPS
static const char* DEAD_LOGIC_DESIGN =
    "input clk;\n"
    "input clk_n;\n"
    "input en;\n"
    "input dead_in;\n"
    "output [2] y = cnt[1:0];\n"
    "reg [5] cnt;\n"
    "reg dead_r;\n"
    "clocked clk,clk_n;\n"
    "cnt <= en ? cnt + 1 : cnt;\n"
    "dead_r <= dead_in ^ dead_r ^ cnt[4];\n";

static const char* LIVE_ONLY_DESIGN =
    "input clk;\n"
    "input clk_n;\n"
    "input a;\n"
    "output y = a ^ r;\n"
    "reg r;\n"
    "clocked clk,clk_n;\n"
    "r <= a;\n";

static int remove_children(int dirfd) {
    int rc = 0;
    if (fchmod(dirfd, 0755) != 0) {
    }
    DIR* dir = fdopendir(dirfd);
    if (!dir) {
        close(dirfd);
        return -1;
    }
    struct dirent* ent;
    while (rc == 0 && (ent = readdir(dir)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        struct stat st;
        if (fstatat(dirfd, ent->d_name, &st, AT_SYMLINK_NOFOLLOW) != 0) {
            rc = -1;
        } else if (S_ISDIR(st.st_mode)) {
            int child = openat(dirfd, ent->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
            if (child < 0 || remove_children(child) != 0 ||
                unlinkat(dirfd, ent->d_name, AT_REMOVEDIR) != 0) {
                rc = -1;
            }
        } else if (unlinkat(dirfd, ent->d_name, 0) != 0) {
            rc = -1;
        }
    }
    closedir(dir);
    return rc;
}

static int remove_tree(const char* path) {
    int fd = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (fd < 0) {
        if (errno == ENOENT) return 0;
        if (errno == ENOTDIR || errno == ELOOP) return unlink(path);
        return -1;
    }
    if (remove_children(fd) != 0) return -1;
    return rmdir(path);
}

static int copy_file(const char* src_path, const char* dst_path) {
    FILE* in = fopen(src_path, "rb");
    if (!in) return -1;
    FILE* out = fopen(dst_path, "wb");
    if (!out) {
        fclose(in);
        return -1;
    }
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) {
            fclose(in);
            fclose(out);
            return -1;
        }
    }
    int err = ferror(in);
    fclose(in);
    if (fclose(out) != 0 || err) return -1;
    return 0;
}

static int write_text_file(const char* path, const char* text) {
    FILE* f = fopen(path, "wb");
    if (!f) return -1;
    size_t len = strlen(text);
    size_t written = fwrite(text, 1, len, f);
    if (fclose(f) != 0 || written != len) return -1;
    return 0;
}

typedef struct {
    char name[128];
    uint32_t count;
} CellCount;

typedef struct {
    CellCount items[256];
    size_t len;
} CellCountTable;

static int count_table_inc(CellCountTable* tbl, const char* name) {
    for (size_t i = 0; i < tbl->len; i++) {
        if (strcmp(tbl->items[i].name, name) == 0) {
            tbl->items[i].count++;
            return 0;
        }
    }
    if (tbl->len >= 256) return -1;
    snprintf(tbl->items[tbl->len].name, sizeof(tbl->items[tbl->len].name), "%s", name);
    tbl->items[tbl->len].count = 1;
    tbl->len++;
    return 0;
}

static uint32_t count_table_get(const CellCountTable* tbl, const char* name) {
    for (size_t i = 0; i < tbl->len; i++) {
        if (strcmp(tbl->items[i].name, name) == 0) {
            return tbl->items[i].count;
        }
    }
    return 0;
}

static int is_excluded_mag_cell(const char* cell_type) {
    if (strncmp(cell_type, "io_", 3) == 0) return 1;
    if (strstr(cell_type, "__tap_") != NULL) return 1;
    if (strstr(cell_type, "__fill") != NULL) return 1;
    return 0;
}

static int parse_mag_counts(const char* path, CellCountTable* tbl) {
    memset(tbl, 0, sizeof(*tbl));
    FILE* f = fopen(path, "r");
    if (!f) return -1;
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        char kw[32];
        char cell_type[128];
        if (sscanf(line, "%31s %127s", kw, cell_type) == 2 && strcmp(kw, "use") == 0) {
            if (is_excluded_mag_cell(cell_type)) continue;
            if (count_table_inc(tbl, cell_type) != 0) {
                fclose(f);
                return -1;
            }
        }
    }
    fclose(f);
    return 0;
}

typedef struct {
    char** items;
    size_t len;
    size_t cap;
} StrList;

static void str_list_free(StrList* list) {
    for (size_t i = 0; i < list->len; i++) free(list->items[i]);
    free(list->items);
    list->items = NULL;
    list->len = 0;
    list->cap = 0;
}

static int str_list_contains(const StrList* list, const char* s) {
    for (size_t i = 0; i < list->len; i++) {
        if (strcmp(list->items[i], s) == 0) return 1;
    }
    return 0;
}

static int str_list_push(StrList* list, const char* s) {
    if (list->len == list->cap) {
        size_t next = list->cap ? list->cap * 2 : 64;
        char** grown = (char**)realloc(list->items, next * sizeof(char*));
        if (!grown) return -1;
        list->items = grown;
        list->cap = next;
    }
    char* copy = strdup(s);
    if (!copy) return -1;
    list->items[list->len++] = copy;
    return 0;
}

static int parse_gl_and_check_integrity(const char* path, CellCountTable* tbl, const char* test_name) {
    memset(tbl, 0, sizeof(*tbl));
    FILE* f = fopen(path, "r");
    if (!f) return -1;

    StrList declared_wires = {0};
    StrList referenced_wires = {0};
    StrList instances = {0};
    int failed = 0;

    char line[512];
    while (fgets(line, sizeof(line), f)) {
        char tok1[128];
        char tok2[128];
        if (strncmp(line, "wire cell_output_", 17) == 0) {
            if (sscanf(line + 5, "%127[^ ;=]", tok1) == 1) {
                if (str_list_contains(&declared_wires, tok1)) {
                    fprintf(stderr, "FAIL %s: duplicate wire declaration %s\n", test_name, tok1);
                    failed = 1;
                } else if (str_list_push(&declared_wires, tok1) != 0) {
                    failed = 1;
                }
            }
            continue;
        }
        if (strncmp(line, "fl_gf180mcu_as_sc_mcu7t3v3__", 28) == 0 ||
            strncmp(line, "io_", 3) == 0) {
            if (sscanf(line, "%127s %127s", tok1, tok2) == 2) {
                if (is_excluded_mag_cell(tok1)) {
                    fprintf(stderr, "FAIL %s: excluded cell %s emitted in module.gl.v\n", test_name, tok1);
                    failed = 1;
                }
                if (str_list_contains(&instances, tok2)) {
                    fprintf(stderr, "FAIL %s: duplicate cell instance %s\n", test_name, tok2);
                    failed = 1;
                } else if (str_list_push(&instances, tok2) != 0) {
                    failed = 1;
                }
                if (count_table_inc(tbl, tok1) != 0) {
                    failed = 1;
                }
            }
            continue;
        }
        const char* p = line;
        while ((p = strstr(p, "cell_output_")) != NULL) {
            size_t len = 0;
            while (p[len] && (isalnum((unsigned char)p[len]) || p[len] == '_')) len++;
            if (len < sizeof(tok1)) {
                memcpy(tok1, p, len);
                tok1[len] = '\0';
                if (!str_list_contains(&referenced_wires, tok1)) {
                    if (str_list_push(&referenced_wires, tok1) != 0) failed = 1;
                }
            }
            p += len;
        }
    }
    fclose(f);

    for (size_t i = 0; i < referenced_wires.len; i++) {
        if (!str_list_contains(&declared_wires, referenced_wires.items[i])) {
            fprintf(stderr, "FAIL %s: referenced wire %s is not declared in module.gl.v\n",
                    test_name, referenced_wires.items[i]);
            failed = 1;
        }
    }

    str_list_free(&declared_wires);
    str_list_free(&referenced_wires);
    str_list_free(&instances);
    return failed ? -1 : 0;
}

static int compare_cell_counts(const CellCountTable* mag, const CellCountTable* gl, const char* test_name) {
    int mismatches = 0;
    for (size_t i = 0; i < mag->len; i++) {
        uint32_t gl_cnt = count_table_get(gl, mag->items[i].name);
        if (gl_cnt != mag->items[i].count) {
            fprintf(stderr, "FAIL %s: %s count mismatch: layout=%u module.gl.v=%u\n",
                    test_name, mag->items[i].name, mag->items[i].count, gl_cnt);
            mismatches++;
        }
    }
    for (size_t i = 0; i < gl->len; i++) {
        uint32_t mag_cnt = count_table_get(mag, gl->items[i].name);
        if (mag_cnt == 0) {
            fprintf(stderr, "FAIL %s: %s present in module.gl.v (%u) but absent in layout\n",
                    test_name, gl->items[i].name, gl->items[i].count);
            mismatches++;
        }
    }
    return mismatches == 0 ? 0 : -1;
}

static int run_fl_in_child(const char* workdir, const char* design_path,
                           int* exited_cleanly, int* exit_code, int* term_sig,
                           char* outbuf, size_t outbuf_size) {
    FILE* tmp_out = tmpfile();
    if (!tmp_out) return -1;

    fflush(stdout);
    fflush(stderr);
    pid_t pid = fork();
    if (pid < 0) {
        fclose(tmp_out);
        return -1;
    }
    if (pid == 0) {
        int out_fd = fileno(tmp_out);
        if (dup2(out_fd, STDOUT_FILENO) < 0) _exit(126);
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDERR_FILENO);
            close(devnull);
        }
        if (chdir(workdir) != 0) _exit(125);
        char prog[] = "fl";
        char* argv[3] = {prog, (char*)design_path, NULL};
        int rc = fl_main_under_test(2, argv);
        fflush(stdout);
        _exit(rc & 0xff);
    }

    int status = 0;
    if (waitpid(pid, &status, 0) < 0) {
        fclose(tmp_out);
        return -1;
    }
    rewind(tmp_out);
    size_t n = fread(outbuf, 1, outbuf_size - 1, tmp_out);
    outbuf[n] = '\0';
    fclose(tmp_out);

    if (WIFEXITED(status)) {
        *exited_cleanly = 1;
        *exit_code = WEXITSTATUS(status);
        *term_sig = 0;
    } else if (WIFSIGNALED(status)) {
        *exited_cleanly = 0;
        *exit_code = -1;
        *term_sig = WTERMSIG(status);
    } else {
        *exited_cleanly = 0;
        *exit_code = -1;
        *term_sig = -1;
    }
    return 0;
}

static int run_design_parity_test(const char* test_name, const char* cells_src,
                                  const char* design_src, uint32_t expected_dffs) {
    char tmpdir[] = "/tmp/fl-gl-dead-XXXXXX";
    if (!mkdtemp(tmpdir)) return 1;

    char cells_dst[4096];
    char design_path[4096];
    char mag_path[4096];
    char gl_path[4096];
    snprintf(cells_dst, sizeof(cells_dst), "%s/cells.txt", tmpdir);
    snprintf(design_path, sizeof(design_path), "%s/design.shdl", tmpdir);
    snprintf(mag_path, sizeof(mag_path), "%s/design_trtl.mag", tmpdir);
    snprintf(gl_path, sizeof(gl_path), "%s/module.gl.v", tmpdir);

    if (copy_file(cells_src, cells_dst) != 0 || write_text_file(design_path, design_src) != 0) {
        remove_tree(tmpdir);
        return 1;
    }

    int clean = 0, code = 0, sig = 0;
    char outbuf[65536];
    if (run_fl_in_child(tmpdir, design_path, &clean, &code, &sig, outbuf, sizeof(outbuf)) != 0) {
        remove_tree(tmpdir);
        return 1;
    }

    int failed = 0;
    if (!clean || code != 0 || strstr(outbuf, "Flow complete") == NULL) {
        fprintf(stderr, "FAIL %s: flow did not complete cleanly (clean=%d code=%d sig=%d)\n%s\n",
                test_name, clean, code, sig, outbuf);
        failed = 1;
    } else {
        CellCountTable mag_counts;
        CellCountTable gl_counts;
        if (parse_mag_counts(mag_path, &mag_counts) != 0) {
            fprintf(stderr, "FAIL %s: could not parse %s\n", test_name, mag_path);
            failed = 1;
        } else if (parse_gl_and_check_integrity(gl_path, &gl_counts, test_name) != 0) {
            failed = 1;
        } else {
            if (compare_cell_counts(&mag_counts, &gl_counts, test_name) != 0) {
                failed = 1;
            }
            uint32_t dff_count = count_table_get(&gl_counts, "fl_gf180mcu_as_sc_mcu7t3v3__dfxtpd_2");
            if (dff_count != expected_dffs) {
                fprintf(stderr, "FAIL %s: expected %u dfxtpd_2 cells in module.gl.v, got %u\n",
                        test_name, expected_dffs, dff_count);
                failed = 1;
            }
        }
    }

    remove_tree(tmpdir);
    if (failed) return 1;
    printf("PASS %s\n", test_name);
    return 0;
}

static int test_direct_placements_and_idempotence(void) {
    const char* test_name = "test_direct_placements_and_idempotence";
    char tmpdir[] = "/tmp/fl-gl-unit-XXXXXX";
    if (!mkdtemp(tmpdir)) return 1;

    char orig_cwd[4096];
    if (!getcwd(orig_cwd, sizeof(orig_cwd))) {
        remove_tree(tmpdir);
        return 1;
    }

    char hdr_path[4096];
    char gl_path[4096];
    snprintf(hdr_path, sizeof(hdr_path), "%s/header.gl.v", tmpdir);
    snprintf(gl_path, sizeof(gl_path), "%s/module.gl.v", tmpdir);

    const char* hdr =
        "module unit_test(\n"
        "\tinput a,\n"
        "\tinput b,\n"
        "\toutput y\n"
        ");\n\n";
    if (write_text_file(hdr_path, hdr) != 0) {
        remove_tree(tmpdir);
        return 1;
    }

    SCL scl;
    memset(&scl, 0, sizeof(scl));
    StandardCell in_cell, out_cell, inv_cell, diode_cell, tap_cell, fill_cell;
    memset(&in_cell, 0, sizeof(in_cell));
    memset(&out_cell, 0, sizeof(out_cell));
    memset(&inv_cell, 0, sizeof(inv_cell));
    memset(&diode_cell, 0, sizeof(diode_cell));
    memset(&tap_cell, 0, sizeof(tap_cell));
    memset(&fill_cell, 0, sizeof(fill_cell));

    in_cell.name = "input";
    out_cell.name = "output";
    inv_cell.name = "fl_gf180mcu_as_sc_mcu7t3v3__inv_";
    inv_cell.size_options[0] = 2;
    diode_cell.name = "fl_gf180mcu_as_sc_mcu7t3v3__diode_";
    diode_cell.size_options[0] = 2;
    tap_cell.name = "fl_gf180mcu_as_sc_mcu7t3v3__tap_";
    tap_cell.size_options[0] = 2;
    fill_cell.name = "fl_gf180mcu_as_sc_mcu7t3v3__filltype_";
    fill_cell.size_options[0] = 1;

    scl.input_cell = &in_cell;
    scl.output_cell = &out_cell;
    scl.diode_cell = &diode_cell;
    scl.tap_cell = &tap_cell;
    scl.fill_cell = &fill_cell;

    CellMapping m_out, m_live_inv, m_in, m_tap, m_dead_inv, m_dead_diode, m_dead_in, m_fill;
    memset(&m_out, 0, sizeof(m_out));
    memset(&m_live_inv, 0, sizeof(m_live_inv));
    memset(&m_in, 0, sizeof(m_in));
    memset(&m_tap, 0, sizeof(m_tap));
    memset(&m_dead_inv, 0, sizeof(m_dead_inv));
    memset(&m_dead_diode, 0, sizeof(m_dead_diode));
    memset(&m_dead_in, 0, sizeof(m_dead_in));
    memset(&m_fill, 0, sizeof(m_fill));

    m_in.cell = &in_cell;
    m_in.printable_name = "a";
    m_in.total_bits = 1;

    m_live_inv.cell = &inv_cell;
    m_live_inv.cell_inputs[0] = &m_in;

    m_out.cell = &out_cell;
    m_out.printable_name = "y";
    m_out.total_bits = 1;
    m_out.cell_inputs[0] = &m_live_inv;

    m_dead_in.cell = &in_cell;
    m_dead_in.printable_name = "b";
    m_dead_in.total_bits = 1;

    m_dead_inv.cell = &inv_cell;
    m_dead_inv.cell_inputs[0] = &m_dead_in;

    m_dead_diode.cell = &diode_cell;
    m_dead_diode.cell_inputs[0] = &m_dead_inv;

    m_tap.cell = &tap_cell;
    m_fill.cell = &fill_cell;

    m_out.next_node = &m_live_inv;
    m_live_inv.next_node = &m_in;
    m_in.next_node = &m_tap;
    m_tap.next_node = &m_dead_inv;
    m_dead_inv.next_node = &m_dead_diode;
    m_dead_diode.next_node = &m_dead_in;
    m_dead_in.next_node = &m_fill;

    NetlistEntry co;
    memset(&co, 0, sizeof(co));
    co.value = &m_out;

    int failed = 0;
    if (chdir(tmpdir) != 0) {
        remove_tree(tmpdir);
        return 1;
    }

    log_reset_time();
    for (int pass = 0; pass < 2; pass++) {
        if (debug_dump_gl(&scl, "unit_test", &co, &m_out) != 0) {
            fprintf(stderr, "FAIL %s: debug_dump_gl failed on pass %d\n", test_name, pass);
            failed = 1;
            break;
        }
        CellCountTable gl_counts;
        if (parse_gl_and_check_integrity(gl_path, &gl_counts, test_name) != 0) {
            failed = 1;
            break;
        }
        uint32_t inv_cnt = count_table_get(&gl_counts, "fl_gf180mcu_as_sc_mcu7t3v3__inv_2");
        uint32_t diode_cnt = count_table_get(&gl_counts, "fl_gf180mcu_as_sc_mcu7t3v3__diode_2");
        if (inv_cnt != 2 || diode_cnt != 1 || gl_counts.len != 2) {
            fprintf(stderr, "FAIL %s (pass %d): expected inv_2=2 diode_2=1 total_types=2, got inv_2=%u diode_2=%u types=%zu\n",
                    test_name, pass, inv_cnt, diode_cnt, gl_counts.len);
            failed = 1;
            break;
        }
    }

    if (chdir(orig_cwd) != 0) failed = 1;
    remove_tree(tmpdir);
    if (failed) return 1;
    printf("PASS %s\n", test_name);
    return 0;
}
#endif

int main(void) {
#ifndef VERILOG_DUMPS
    printf("SKIP test_main_gl_dump_dead_logic (built without VERILOG_DUMPS)\n");
    return 0;
#else
    char orig_cwd[4096];
    if (!getcwd(orig_cwd, sizeof(orig_cwd))) return 1;

    char cells_src[4128];
    snprintf(cells_src, sizeof(cells_src), "%s/cells.txt", orig_cwd);

    int failures = 0;
    failures += test_direct_placements_and_idempotence();
    failures += run_design_parity_test("test_dead_logic_matches_layout", cells_src, DEAD_LOGIC_DESIGN, 6);
    failures += run_design_parity_test("test_live_only_matches_layout", cells_src, LIVE_ONLY_DESIGN, 1);

    if (failures > 0) {
        fprintf(stderr, "%d test(s) failed\n", failures);
        return 1;
    }
    printf("ALL TESTS PASSED\n");
    return 0;
#endif
}
