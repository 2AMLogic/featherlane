#define _POSIX_C_SOURCE 200809L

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

static const char* TINY_DESIGN =
    "input clk;\n"
    "input clk_n;\n"
    "input a;\n"
    "output y = a ^ r;\n"
    "reg r;\n"
    "clocked clk,clk_n;\n"
    "r <= a;\n";

/* Remove every entry under dirfd. Works fd-relative (openat/unlinkat) so no
 * path is checked and then acted on by name. Takes ownership of dirfd. */
static int remove_children(int dirfd) {
    int rc = 0;
    if (fchmod(dirfd, 0755) != 0) {
        /* Best effort: only needed for read-only directories. */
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

typedef int (*child_fn_t)(void* ctx);

static int run_in_child(const char* workdir, child_fn_t fn, void* ctx,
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
        int rc = fn(ctx);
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

struct main_ctx {
    char* design_path;
};

static int child_run_fl_main(void* raw) {
    struct main_ctx* ctx = (struct main_ctx*)raw;
    char prog[] = "fl";
    char* argv[3] = {prog, ctx->design_path, NULL};
    return fl_main_under_test(2, argv);
}

#ifdef VERILOG_DUMPS
static int child_run_shdl_begin(void* raw) {
    struct main_ctx* ctx = (struct main_ctx*)raw;
    log_reset_time();
    dynmem_reset();
    return shdl_begin(ctx->design_path, "test_design");
}

static int child_copy_header(void* raw) {
    uint8_t which = *(uint8_t*)raw;
    log_reset_time();
    ftype out = b_fopen("copy_target.v", FILE_DIR_WRITE);
    if (out == FOPEN_BAD_RES) return 124;
    uint8_t rc = copy_verilog_header(&out, which);
    b_fclose(&out);
    return rc;
}

static int child_dump_verilog_missing_hdr(void* raw) {
    (void)raw;
    log_reset_time();
    return debug_dump_verilog("test_design", NULL);
}

static int child_dump_gl_missing_hdr(void* raw) {
    (void)raw;
    log_reset_time();
    return debug_dump_gl(NULL, "test_design", NULL, NULL);
}

static int test_readonly_cwd(const char* cells_src, const char* design_path) {
    if (geteuid() == 0) {
        printf("SKIP test_readonly_cwd (running as root)\n");
        return 0;
    }
    char ro_dir[] = "/tmp/fl-verilog-ro-XXXXXX";
    if (!mkdtemp(ro_dir)) return 1;

    char cells_dst[4096];
    snprintf(cells_dst, sizeof(cells_dst), "%s/cells.txt", ro_dir);
    if (copy_file(cells_src, cells_dst) != 0) {
        remove_tree(ro_dir);
        return 1;
    }
    if (chmod(ro_dir, 0555) != 0) {
        remove_tree(ro_dir);
        return 1;
    }

    struct main_ctx ctx = {(char*)design_path};
    int clean = 0, code = 0, sig = 0;
    char outbuf[32768];
    int rc = run_in_child(ro_dir, child_run_fl_main, &ctx, &clean, &code, &sig, outbuf, sizeof(outbuf));
    chmod(ro_dir, 0755);
    remove_tree(ro_dir);
    if (rc != 0) return 1;

    if (!clean) {
        fprintf(stderr, "FAIL test_readonly_cwd: crashed with signal %d\n", sig);
        return 1;
    }
    if (code == 0) {
        fprintf(stderr, "FAIL test_readonly_cwd: expected non-zero exit, got 0\n");
        return 1;
    }
    if (strstr(outbuf, "[ERROR") == NULL || strstr(outbuf, "header.v") == NULL) {
        fprintf(stderr, "FAIL test_readonly_cwd: expected ERROR naming header.v, got:\n%s\n", outbuf);
        return 1;
    }
    printf("PASS test_readonly_cwd\n");
    return 0;
}

static int test_blocked_output_file(const char* test_name, const char* blocked_name,
                                    const char* cells_src, const char* design_path) {
    char tmpdir[] = "/tmp/fl-verilog-blk-XXXXXX";
    if (!mkdtemp(tmpdir)) return 1;

    char cells_dst[4096];
    char blocked_path[4096];
    snprintf(cells_dst, sizeof(cells_dst), "%s/cells.txt", tmpdir);
    snprintf(blocked_path, sizeof(blocked_path), "%s/%s", tmpdir, blocked_name);

    if (copy_file(cells_src, cells_dst) != 0 || mkdir(blocked_path, 0755) != 0) {
        remove_tree(tmpdir);
        return 1;
    }

    struct main_ctx ctx = {(char*)design_path};
    int clean = 0, code = 0, sig = 0;
    char outbuf[65536];
    int rc = run_in_child(tmpdir, child_run_shdl_begin, &ctx, &clean, &code, &sig, outbuf, sizeof(outbuf));
    remove_tree(tmpdir);
    if (rc != 0) return 1;

    if (!clean) {
        fprintf(stderr, "FAIL %s: crashed with signal %d\n", test_name, sig);
        return 1;
    }
    if (code == 0) {
        fprintf(stderr, "FAIL %s: expected non-zero exit, got 0\n", test_name);
        return 1;
    }
    if (strstr(outbuf, "[ERROR") == NULL || strstr(outbuf, blocked_name) == NULL) {
        fprintf(stderr, "FAIL %s: expected ERROR naming %s, got:\n%s\n", test_name, blocked_name, outbuf);
        return 1;
    }
    printf("PASS %s\n", test_name);
    return 0;
}

static int test_copy_missing_header(const char* test_name, uint8_t which, const char* expected_name) {
    char tmpdir[] = "/tmp/fl-verilog-hdr-XXXXXX";
    if (!mkdtemp(tmpdir)) return 1;

    int clean = 0, code = 0, sig = 0;
    char outbuf[4096];
    int rc = run_in_child(tmpdir, child_copy_header, &which, &clean, &code, &sig, outbuf, sizeof(outbuf));
    remove_tree(tmpdir);
    if (rc != 0) return 1;

    if (!clean) {
        fprintf(stderr, "FAIL %s: crashed with signal %d\n", test_name, sig);
        return 1;
    }
    if (code == 0) {
        fprintf(stderr, "FAIL %s: expected non-zero return, got 0\n", test_name);
        return 1;
    }
    if (strstr(outbuf, "[ERROR") == NULL || strstr(outbuf, expected_name) == NULL) {
        fprintf(stderr, "FAIL %s: expected ERROR naming %s, got:\n%s\n", test_name, expected_name, outbuf);
        return 1;
    }
    printf("PASS %s\n", test_name);
    return 0;
}

static int test_dump_missing_header(const char* test_name, child_fn_t fn, const char* expected_name) {
    char tmpdir[] = "/tmp/fl-verilog-dhdr-XXXXXX";
    if (!mkdtemp(tmpdir)) return 1;

    int clean = 0, code = 0, sig = 0;
    char outbuf[4096];
    int rc = run_in_child(tmpdir, fn, NULL, &clean, &code, &sig, outbuf, sizeof(outbuf));
    remove_tree(tmpdir);
    if (rc != 0) return 1;

    if (!clean) {
        fprintf(stderr, "FAIL %s: crashed with signal %d\n", test_name, sig);
        return 1;
    }
    if (code == 0) {
        fprintf(stderr, "FAIL %s: expected non-zero return, got 0\n", test_name);
        return 1;
    }
    if (strstr(outbuf, "[ERROR") == NULL || strstr(outbuf, expected_name) == NULL) {
        fprintf(stderr, "FAIL %s: expected ERROR naming %s, got:\n%s\n", test_name, expected_name, outbuf);
        return 1;
    }
    printf("PASS %s\n", test_name);
    return 0;
}
#endif

#ifdef VERILOG_DUMPS
static int file_is_nonempty(const char* dir, const char* name) {
    char path[4096];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0;
}
#endif

static int test_writable_cwd_succeeds(const char* cells_src, const char* design_path) {
    char tmpdir[] = "/tmp/fl-verilog-ok-XXXXXX";
    if (!mkdtemp(tmpdir)) return 1;

    char cells_dst[4096];
    snprintf(cells_dst, sizeof(cells_dst), "%s/cells.txt", tmpdir);
    if (copy_file(cells_src, cells_dst) != 0) {
        remove_tree(tmpdir);
        return 1;
    }

    struct main_ctx ctx = {(char*)design_path};
    int clean = 0, code = 0, sig = 0;
    char outbuf[65536];
    int rc = run_in_child(tmpdir, child_run_fl_main, &ctx, &clean, &code, &sig, outbuf, sizeof(outbuf));
    if (rc != 0) {
        remove_tree(tmpdir);
        return 1;
    }

    int failed = 0;
    if (!clean || code != 0) {
        fprintf(stderr, "FAIL test_writable_cwd_succeeds: clean=%d code=%d sig=%d\n%s\n", clean, code, sig, outbuf);
        failed = 1;
    }
    if (strstr(outbuf, "Flow complete") == NULL) {
        fprintf(stderr, "FAIL test_writable_cwd_succeeds: missing 'Flow complete'\n");
        failed = 1;
    }
    if (strstr(outbuf, "[ERROR") != NULL) {
        fprintf(stderr, "FAIL test_writable_cwd_succeeds: unexpected ERROR:\n%s\n", outbuf);
        failed = 1;
    }
#ifdef VERILOG_DUMPS
    if (!file_is_nonempty(tmpdir, "header.v") ||
        !file_is_nonempty(tmpdir, "header.gl.v") ||
        !file_is_nonempty(tmpdir, "module.v") ||
        !file_is_nonempty(tmpdir, "module.gl.v")) {
        fprintf(stderr, "FAIL test_writable_cwd_succeeds: missing or empty verilog dump files\n");
        failed = 1;
    }
#endif
    remove_tree(tmpdir);
    if (failed) return 1;

    printf("PASS test_writable_cwd_succeeds\n");
    return 0;
}

int main(void) {
    char orig_cwd[4096];
    if (!getcwd(orig_cwd, sizeof(orig_cwd))) return 1;

    char cells_src[4128];
    snprintf(cells_src, sizeof(cells_src), "%s/cells.txt", orig_cwd);

    char design_dir[] = "/tmp/fl-verilog-src-XXXXXX";
    if (!mkdtemp(design_dir)) return 1;
    char design_path[4096];
    snprintf(design_path, sizeof(design_path), "%s/tiny.txt", design_dir);
    if (write_text_file(design_path, TINY_DESIGN) != 0) {
        remove_tree(design_dir);
        return 1;
    }

    int failures = 0;
#ifdef VERILOG_DUMPS
    failures += test_readonly_cwd(cells_src, design_path);
    failures += test_blocked_output_file("test_header_v_unwritable", "header.v", cells_src, design_path);
    failures += test_blocked_output_file("test_header_gl_v_unwritable", "header.gl.v", cells_src, design_path);
    failures += test_blocked_output_file("test_module_v_unwritable", "module.v", cells_src, design_path);
    failures += test_blocked_output_file("test_module_gl_v_unwritable", "module.gl.v", cells_src, design_path);
    failures += test_copy_missing_header("test_copy_missing_header_v", 1, "header.v");
    failures += test_copy_missing_header("test_copy_missing_header_gl_v", 0, "header.gl.v");
    failures += test_dump_missing_header("test_debug_dump_verilog_missing_header", child_dump_verilog_missing_hdr, "header.v");
    failures += test_dump_missing_header("test_debug_dump_gl_missing_header", child_dump_gl_missing_hdr, "header.gl.v");
#endif
    failures += test_writable_cwd_succeeds(cells_src, design_path);

    remove_tree(design_dir);

    if (failures == 0) {
        printf("ALL TESTS PASSED\n");
    } else {
        printf("%d TEST(S) FAILED\n", failures);
    }
    return failures ? 1 : 0;
}
