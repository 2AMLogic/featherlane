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

static char* read_entire_file(const char* path, size_t* out_len) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long sz = ftell(f);
    if (sz < 0) {
        fclose(f);
        return NULL;
    }
    rewind(f);
    char* buf = (char*)malloc((size_t)sz + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    size_t rd = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    if (rd != (size_t)sz) {
        free(buf);
        return NULL;
    }
    buf[sz] = '\0';
    if (out_len) *out_len = (size_t)sz;
    return buf;
}

typedef struct {
    char** keys;
    size_t cap;
    size_t count;
} StrSet;

static uint64_t fnv1a_bytes(const char* s, size_t len) {
    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < len; i++) {
        h ^= (uint8_t)s[i];
        h *= 1099511628211ULL;
    }
    return h;
}

static int strset_init(StrSet* set, size_t initial_cap) {
    set->keys = (char**)calloc(initial_cap, sizeof(char*));
    if (!set->keys) return -1;
    set->cap = initial_cap;
    set->count = 0;
    return 0;
}

static void strset_free(StrSet* set) {
    if (!set->keys) return;
    for (size_t i = 0; i < set->cap; i++) {
        free(set->keys[i]);
    }
    free(set->keys);
    set->keys = NULL;
    set->cap = 0;
    set->count = 0;
}

static int strset_grow(StrSet* set) {
    size_t new_cap = set->cap * 2;
    char** new_keys = (char**)calloc(new_cap, sizeof(char*));
    if (!new_keys) return -1;
    for (size_t i = 0; i < set->cap; i++) {
        if (!set->keys[i]) continue;
        size_t len = strlen(set->keys[i]);
        size_t idx = (size_t)(fnv1a_bytes(set->keys[i], len) & (new_cap - 1));
        while (new_keys[idx]) idx = (idx + 1) & (new_cap - 1);
        new_keys[idx] = set->keys[i];
    }
    free(set->keys);
    set->keys = new_keys;
    set->cap = new_cap;
    return 0;
}

static int strset_contains(const StrSet* set, const char* s, size_t len) {
    size_t idx = (size_t)(fnv1a_bytes(s, len) & (set->cap - 1));
    while (set->keys[idx]) {
        if (strlen(set->keys[idx]) == len && memcmp(set->keys[idx], s, len) == 0) {
            return 1;
        }
        idx = (idx + 1) & (set->cap - 1);
    }
    return 0;
}

static int strset_insert(StrSet* set, const char* s, size_t len) {
    if ((set->count + 1) * 2 >= set->cap) {
        if (strset_grow(set) != 0) return -1;
    }
    size_t idx = (size_t)(fnv1a_bytes(s, len) & (set->cap - 1));
    while (set->keys[idx]) {
        if (strlen(set->keys[idx]) == len && memcmp(set->keys[idx], s, len) == 0) {
            return 0;
        }
        idx = (idx + 1) & (set->cap - 1);
    }
    char* copy = (char*)malloc(len + 1);
    if (!copy) return -1;
    memcpy(copy, s, len);
    copy[len] = '\0';
    set->keys[idx] = copy;
    set->count++;
    return 1;
}

static int is_ident_start(char c) {
    return isalpha((unsigned char)c) || c == '_';
}

static int is_ident_char(char c) {
    return isalnum((unsigned char)c) || c == '_' || c == '$';
}

static int check_header_no_trailing_comma(const char* label, const char* path) {
    size_t len = 0;
    char* text = read_entire_file(path, &len);
    if (!text) {
        fprintf(stderr, "FAIL %s: could not read %s\n", label, path);
        return 1;
    }
    const char* mod = strstr(text, "module ");
    if (!mod) {
        fprintf(stderr, "FAIL %s: %s missing 'module ' header\n", label, path);
        free(text);
        return 1;
    }
    const char* close_paren = strstr(mod, ");");
    if (!close_paren) {
        fprintf(stderr, "FAIL %s: %s missing ');' closing port list\n", label, path);
        free(text);
        return 1;
    }
    const char* p = close_paren;
    while (p > mod && isspace((unsigned char)p[-1])) {
        p--;
    }
    if (p > mod && p[-1] == ',') {
        fprintf(stderr, "FAIL %s: %s has trailing comma before ');'\n", label, path);
        free(text);
        return 1;
    }
    free(text);
    return 0;
}

static int check_refs_declared(const char* label, const char* path, size_t lineno,
                               const char* start, const char* end,
                               const char* net_prefix, size_t prefix_len,
                               const StrSet* declared) {
    const char* p = start;
    while (p < end) {
        if (is_ident_start(*p)) {
            const char* tok = p;
            p++;
            while (p < end && is_ident_char(*p)) p++;
            size_t tlen = (size_t)(p - tok);
            if (tlen > prefix_len && memcmp(tok, net_prefix, prefix_len) == 0) {
                if (!strset_contains(declared, tok, tlen)) {
                    fprintf(stderr, "FAIL %s: %s:%zu uses undeclared wire '%.*s'\n",
                            label, path, lineno, (int)tlen, tok);
                    return 1;
                }
            }
        } else {
            p++;
        }
    }
    return 0;
}

static int validate_verilog_dump(const char* label, const char* path, const char* net_prefix) {
    int failed = 0;
    if (check_header_no_trailing_comma(label, path) != 0) failed = 1;

    size_t len = 0;
    char* text = read_entire_file(path, &len);
    if (!text) {
        fprintf(stderr, "FAIL %s: could not read %s\n", label, path);
        return 1;
    }
    if (!strstr(text, "endmodule")) {
        fprintf(stderr, "FAIL %s: %s missing endmodule\n", label, path);
        free(text);
        return 1;
    }

    StrSet declared;
    if (strset_init(&declared, 1024) != 0) {
        free(text);
        return 1;
    }

    size_t prefix_len = strlen(net_prefix);
    size_t lineno = 1;
    int in_header = 1;
    int wire_failed = 0;
    const char* cur = text;

    while (*cur && !wire_failed) {
        const char* nl = strchr(cur, '\n');
        const char* line_end = nl ? nl : (text + len);
        const char* p = cur;
        while (p < line_end && (*p == ' ' || *p == '\t' || *p == '\r')) p++;

        if (in_header) {
            if (line_end - p >= 2 && memcmp(p, ");", 2) == 0) {
                in_header = 0;
            }
        } else if (line_end - p > 5 && memcmp(p, "wire ", 5) == 0) {
            const char* name_start = p + 5;
            while (name_start < line_end && (*name_start == ' ' || *name_start == '\t')) {
                name_start++;
            }
            const char* name_end = name_start;
            while (name_end < line_end && is_ident_char(*name_end)) {
                name_end++;
            }
            size_t name_len = (size_t)(name_end - name_start);
            if (name_len == 0) {
                fprintf(stderr, "FAIL %s: %s:%zu malformed wire declaration\n", label, path, lineno);
                wire_failed = 1;
            } else {
                const char* eq = memchr(name_end, '=', (size_t)(line_end - name_end));
                if (eq) {
                    if (check_refs_declared(label, path, lineno, eq + 1, line_end,
                                            net_prefix, prefix_len, &declared) != 0) {
                        wire_failed = 1;
                    }
                }
                if (!wire_failed) {
                    int ins = strset_insert(&declared, name_start, name_len);
                    if (ins == 0) {
                        fprintf(stderr, "FAIL %s: %s:%zu duplicate wire declaration '%.*s'\n",
                                label, path, lineno, (int)name_len, name_start);
                        wire_failed = 1;
                    } else if (ins < 0) {
                        wire_failed = 1;
                    }
                }
            }
        } else {
            if (check_refs_declared(label, path, lineno, p, line_end,
                                    net_prefix, prefix_len, &declared) != 0) {
                wire_failed = 1;
            }
        }

        cur = nl ? (nl + 1) : line_end;
        lineno++;
    }

    if (wire_failed) failed = 1;
    if (!wire_failed && declared.count == 0) {
        fprintf(stderr, "FAIL %s: %s declared 0 wires\n", label, path);
        failed = 1;
    }

    strset_free(&declared);
    free(text);
    return failed;
}

static int run_external_tool(const char* label, const char* workdir, char* const argv[]) {
    FILE* tmp_out = tmpfile();
    if (!tmp_out) return 1;

    int errpipe[2];
    if (pipe(errpipe) != 0) {
        fclose(tmp_out);
        return 1;
    }
    if (fcntl(errpipe[1], F_SETFD, FD_CLOEXEC) != 0) {
        close(errpipe[0]);
        close(errpipe[1]);
        fclose(tmp_out);
        return 1;
    }

    fflush(stdout);
    fflush(stderr);
    pid_t pid = fork();
    if (pid < 0) {
        close(errpipe[0]);
        close(errpipe[1]);
        fclose(tmp_out);
        return 1;
    }
    if (pid == 0) {
        close(errpipe[0]);
        int out_fd = fileno(tmp_out);
        if (dup2(out_fd, STDOUT_FILENO) < 0 || dup2(out_fd, STDERR_FILENO) < 0) {
            int e = errno;
            ssize_t wr = write(errpipe[1], &e, sizeof(e));
            (void)wr;
            _exit(126);
        }
        if (chdir(workdir) != 0) {
            int e = errno;
            ssize_t wr = write(errpipe[1], &e, sizeof(e));
            (void)wr;
            _exit(125);
        }
        execvp(argv[0], argv);
        int e = errno;
        ssize_t wr = write(errpipe[1], &e, sizeof(e));
        (void)wr;
        _exit(127);
    }

    close(errpipe[1]);
    int exec_errno = 0;
    ssize_t nread = read(errpipe[0], &exec_errno, sizeof(exec_errno));
    close(errpipe[0]);

    int status = 0;
    if (waitpid(pid, &status, 0) < 0) {
        fclose(tmp_out);
        return 1;
    }

    if (nread == (ssize_t)sizeof(exec_errno)) {
        fclose(tmp_out);
        if (exec_errno == ENOENT) {
            printf("SKIP %s: %s not on PATH\n", label, argv[0]);
            return 0;
        }
        fprintf(stderr, "FAIL %s: execvp(%s) failed: %s\n", label, argv[0], strerror(exec_errno));
        return 1;
    }

    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        char buf[4096];
        rewind(tmp_out);
        size_t n = fread(buf, 1, sizeof(buf) - 1, tmp_out);
        buf[n] = '\0';
        fclose(tmp_out);
        fprintf(stderr, "FAIL %s: %s failed (status=%d):\n%s\n", label, argv[0], status, buf);
        return 1;
    }

    fclose(tmp_out);
    return 0;
}

static int run_external_parsers(const char* label, const char* workdir) {
    char* iv_rtl_2005[] = {"iverilog", "-g2005", "-o", "/dev/null", "module.v", NULL};
    char* iv_gl_2005[] = {"iverilog", "-g2005", "-o", "/dev/null", "module.gl.v", "cell_models.v", NULL};
    char* iv_rtl_2012[] = {"iverilog", "-g2012", "-o", "/dev/null", "module.v", NULL};
    char* iv_gl_2012[] = {"iverilog", "-g2012", "-o", "/dev/null", "module.gl.v", "cell_models.v", NULL};
    char* ys_rtl[] = {"yosys", "-q", "-p", "read_verilog module.v; hierarchy -top design_trtl", NULL};
    char* ys_gl[] = {"yosys", "-q", "-p", "read_verilog module.gl.v cell_models.v; hierarchy -top design_trtl", NULL};

    char step[128];
    snprintf(step, sizeof(step), "%s (iverilog -g2005 module.v)", label);
    if (run_external_tool(step, workdir, iv_rtl_2005) != 0) return 1;

    snprintf(step, sizeof(step), "%s (iverilog -g2005 module.gl.v)", label);
    if (run_external_tool(step, workdir, iv_gl_2005) != 0) return 1;

    snprintf(step, sizeof(step), "%s (iverilog -g2012 module.v)", label);
    if (run_external_tool(step, workdir, iv_rtl_2012) != 0) return 1;

    snprintf(step, sizeof(step), "%s (iverilog -g2012 module.gl.v)", label);
    if (run_external_tool(step, workdir, iv_gl_2012) != 0) return 1;

    snprintf(step, sizeof(step), "%s (yosys module.v)", label);
    if (run_external_tool(step, workdir, ys_rtl) != 0) return 1;

    snprintf(step, sizeof(step), "%s (yosys module.gl.v)", label);
    if (run_external_tool(step, workdir, ys_gl) != 0) return 1;

    return 0;
}

struct dump_ctx {
    const char* design_path;
    int run_place;
};

static int child_dump_design(void* raw) {
    struct dump_ctx* ctx = (struct dump_ctx*)raw;
    log_reset_time();
    dynmem_reset();

    uint32_t last_line;
    Node* pgm_comb = NULL;
    Node* pgm_seq = NULL;
    char* cn1 = NULL;
    char* cn2 = NULL;
    uint8_t res = t_parse((char*)ctx->design_path, &last_line, &pgm_comb, &pgm_seq, &cn1, &cn2);
    if (res || !cn1 || !cn2) return 1;

    LogicGenRet* conv_res = NULL;
    res = logic_node_from_ast(pgm_comb, pgm_seq, &conv_res);
    if (res) return 2;

    lg_nand_transform(conv_res->signals_list, 0);
    lg_nand_transform(conv_res->reg_signals_list, 1);
    remove_all_dangling_nodes(conv_res->signals_list);

    if (gen_verilog_headers("design_trtl", conv_res)) return 3;
    if (debug_dump_verilog("design_trtl", conv_res)) return 4;

    dynmem_mark();
    SCL* scl = NULL;
    if (t_load_cell_def("cells.txt", &scl)) return 5;

    LogicNode* clock_1_node = NULL;
    LogicNode* clock_2_node = NULL;
    for (uint32_t i = 0; i < conv_res->num_inputs; i++) {
        LogicNode* l = conv_res->input_nodes + i;
        if (strcmp_c(l->printable_name, cn1) == 0) clock_1_node = l;
        if (strcmp_c(l->printable_name, cn2) == 0) clock_2_node = l;
    }
    if (!clock_1_node || !clock_2_node) return 6;

    if (techmap_all(conv_res->signals_list, scl)) return 7;
    if (techmap_all(conv_res->reg_signals_list, scl)) return 8;
    if (connect_all_mappings(conv_res->signals_list, scl)) return 9;
    if (connect_all_mappings(conv_res->reg_signals_list, scl)) return 10;
    if (!clock_1_node->mapping || !clock_2_node->mapping) return 11;

    for (uint32_t i = 0; i < conv_res->num_regs; i++) {
        LogicNode l = conv_res->reg_output_nodes[i];
        l.mapping->cell_inputs[1] = clock_1_node->mapping;
        l.mapping->cell_inputs[2] = clock_2_node->mapping;
        if (l.mapping->cell_inputs[0] != clock_1_node->mapping) clock_1_node->mapping->num_outputs++;
        if (l.mapping->cell_inputs[0] != clock_2_node->mapping && clock_1_node->mapping != clock_2_node->mapping) {
            clock_2_node->mapping->num_outputs++;
        }
    }
    if (allocate_all_outputs(conv_res->signals_list)) return 12;
    if (allocate_all_outputs(conv_res->reg_signals_list)) return 13;

    uint32_t fanout_buff_count = 0;
    if (generate_all_fanout_buffers(scl, conv_res->signals_list, clock_1_node, clock_2_node, &fanout_buff_count)) return 14;
    if (generate_all_fanout_buffers(scl, conv_res->reg_signals_list, clock_1_node, clock_2_node, &fanout_buff_count)) return 15;

    GroupedNode* giter = conv_res->signals_list;
    while (giter) {
        if (giter->is_reg && giter->is_input) {
            for (uint32_t j = 0; j < giter->num_bits; j++) {
                LogicNode* found = NULL;
                for (uint32_t i = 0; i < conv_res->num_regs; i++) {
                    LogicNode* l = conv_res->reg_output_nodes + i;
                    if (l->bit_no == j && strcmp_c(l->printable_name, giter->signal_name) == 0) {
                        found = l;
                        break;
                    }
                }
                if (!found) return 16;
                CellMapping* m = giter->nodes[j]->mapping;
                found->mapping->num_outputs = m->num_outputs;
                found->mapping->cell_outputs = m->cell_outputs;
                for (uint32_t i = 0; i < m->num_outputs; i++) {
                    CellMapping* m2 = m->cell_outputs[i];
                    for (uint8_t k = 0; k < CELL_MAX_INPUTS; k++) {
                        if (m2->cell_inputs[k] == m) m2->cell_inputs[k] = found->mapping;
                    }
                }
                free_c(m);
                giter->nodes[j]->mapping = NULL;
            }
        }
        giter = giter->next_node;
    }

    NetlistEntry* circuit_inputs = NULL;
    NetlistEntry* circuit_outputs = NULL;
    for (uint8_t j = 0; j < 2; j++) {
        uint32_t end = j == 0 ? conv_res->num_inputs : conv_res->num_outputs;
        NetlistEntry* list_head = NULL;
        NetlistEntry* targ = NULL;
        for (uint32_t i = 0; i < end; i++) {
            if (j == 0 && conv_res->input_nodes[i].mapping == NULL) continue;
            NetlistEntry* new_entry = (NetlistEntry*)malloc_c(sizeof(NetlistEntry));
            new_entry->prev_node = NULL;
            new_entry->next_node = NULL;
            new_entry->value = j == 0 ? conv_res->input_nodes[i].mapping : conv_res->output_nodes[i].mapping;
            if (targ == NULL) targ = list_head = new_entry;
            else {
                new_entry->prev_node = targ;
                targ->next_node = new_entry;
                targ = new_entry;
            }
        }
        if (j == 0) circuit_inputs = list_head;
        else circuit_outputs = list_head;
    }

    NetlistEntry* iter = circuit_inputs;
    while (iter) {
        CellMapping* input = iter->value;
        if (input->num_outputs != 0 && input != clock_1_node->mapping && input != clock_2_node->mapping) {
            CellMapping* buffer = (CellMapping*)malloc_c(sizeof(CellMapping));
            memset_c((char*)buffer, 0, sizeof(CellMapping));
            buffer->cell = scl->buffer_cell;
            if (scl->buffer_cell->size_options[1]) buffer->size_idx++;
            buffer->num_outputs = input->num_outputs;
            buffer->cell_outputs = input->cell_outputs;
            buffer->cell_inputs[0] = input;
            for (uint32_t j = 0; j < input->num_outputs; j++) {
                CellMapping* input_dest = input->cell_outputs[j];
                for (uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
                    if (input_dest->cell_inputs[i] == input) input_dest->cell_inputs[i] = buffer;
                }
            }
            input->cell_outputs = (CellMapping**)malloc_c(sizeof(CellMapping*));
            input->num_outputs = 1;
            input->cell_outputs[0] = buffer;
        }
        iter = iter->next_node;
    }
    iter = circuit_outputs;
    while (iter) {
        CellMapping* output = iter->value;
        CellMapping* output_source = output->cell_inputs[0];
        CellMapping* buffer = (CellMapping*)malloc_c(sizeof(CellMapping));
        memset_c((char*)buffer, 0, sizeof(CellMapping));
        buffer->cell = scl->buffer_cell;
        for (uint8_t i = 1; i < 3; i++) if (scl->buffer_cell->size_options[i]) buffer->size_idx++;
        buffer->num_outputs = 1;
        buffer->cell_outputs = (CellMapping**)malloc_c(sizeof(CellMapping*));
        buffer->cell_outputs[0] = output;
        buffer->cell_inputs[0] = output_source;
        for (uint32_t i = 0; i < output_source->num_outputs; i++) {
            if (output_source->cell_outputs[i] == output) {
                output_source->cell_outputs[i] = buffer;
                break;
            }
        }
        iter = iter->next_node;
        output->cell_inputs[0] = buffer;
    }

    CellMapping* clock_1_mapping = clock_1_node->mapping;
    CellMapping* clock_2_mapping = clock_2_node->mapping;
    lg_free_ret(conv_res);
    free_pgms(pgm_comb, pgm_seq);
    dynmem_clean();

    if (debug_dump_gl(scl, "design_trtl", circuit_outputs, NULL)) return 17;

    if (ctx->run_place) {
        Rect small_core = {.x = 0, .y = 0, .width = 400, .height = 60};
        PDN pdn = {.num_stripes = 0, .stripes = NULL};
        CellMapping* placements = NULL;
        if (pdn_gen(scl, small_core, 100, 150, 3, &pdn)) return 18;
        CellMapping* clock_mappings[2] = {clock_1_mapping, clock_2_mapping};
        if (place(scl, &pdn, small_core, 500, 80, 50, 49, 1, 14,
                  circuit_inputs, circuit_outputs, clock_mappings, 2, &placements, placer_seed)) {
            return 19;
        }
        if (debug_dump_gl(scl, "design_trtl", circuit_outputs, placements)) return 20;
        if (debug_dump_gl(scl, "design_trtl", circuit_outputs, placements)) return 21;
    }

    return 0;
}

static int run_in_child(const char* workdir, int (*fn)(void*), void* ctx) {
    fflush(stdout);
    fflush(stderr);
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            close(devnull);
        }
        if (chdir(workdir) != 0) _exit(125);
        int rc = fn(ctx);
        _exit(rc & 0xff);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return -1;
    if (!WIFEXITED(status)) return -1;
    return WEXITSTATUS(status);
}

static int verify_design(const char* label, const char* repo_dir,
                         const char* design_path, int run_place, int require_diode) {
    char tmpdir[] = "/tmp/fl-vparse-XXXXXX";
    if (!mkdtemp(tmpdir)) return 1;

    char src[4096];
    char dst[4096];
    snprintf(src, sizeof(src), "%s/cells.txt", repo_dir);
    snprintf(dst, sizeof(dst), "%s/cells.txt", tmpdir);
    if (copy_file(src, dst) != 0) {
        remove_tree(tmpdir);
        return 1;
    }
    snprintf(src, sizeof(src), "%s/cell_models.v", repo_dir);
    snprintf(dst, sizeof(dst), "%s/cell_models.v", tmpdir);
    if (copy_file(src, dst) != 0) {
        remove_tree(tmpdir);
        return 1;
    }
    if (run_place) {
        snprintf(dst, sizeof(dst), "%s/renders", tmpdir);
        if (mkdir(dst, 0755) != 0) {
            remove_tree(tmpdir);
            return 1;
        }
    }

    struct dump_ctx ctx = {design_path, run_place};
    int rc = run_in_child(tmpdir, child_dump_design, &ctx);
    if (rc != 0) {
        fprintf(stderr, "FAIL %s: dump pipeline exited %d\n", label, rc);
        remove_tree(tmpdir);
        return 1;
    }

    int failed = 0;
    char p_hdr[4096], p_hdr_gl[4096], p_rtl[4096], p_gl[4096];
    snprintf(p_hdr, sizeof(p_hdr), "%s/header.v", tmpdir);
    snprintf(p_hdr_gl, sizeof(p_hdr_gl), "%s/header.gl.v", tmpdir);
    snprintf(p_rtl, sizeof(p_rtl), "%s/module.v", tmpdir);
    snprintf(p_gl, sizeof(p_gl), "%s/module.gl.v", tmpdir);

    if (check_header_no_trailing_comma(label, p_hdr) != 0) failed = 1;
    if (check_header_no_trailing_comma(label, p_hdr_gl) != 0) failed = 1;
    if (validate_verilog_dump(label, p_rtl, "gate_") != 0) failed = 1;
    if (validate_verilog_dump(label, p_gl, "cell_output_") != 0) failed = 1;

    if (!failed && require_diode) {
        char* gl_text = read_entire_file(p_gl, NULL);
        if (!gl_text || strstr(gl_text, "__diode_") == NULL) {
            fprintf(stderr, "FAIL %s: expected post-place module.gl.v to contain diode cells\n", label);
            failed = 1;
        }
        free(gl_text);
    }

    if (!failed && run_external_parsers(label, tmpdir) != 0) failed = 1;

    remove_tree(tmpdir);
    if (!failed) {
        printf("PASS %s\n", label);
    }
    return failed;
}

static int test_header_edge_cases(void) {
    char tmpdir[] = "/tmp/fl-vhdr-XXXXXX";
    if (!mkdtemp(tmpdir)) return 1;

    char path[4096];
    snprintf(path, sizeof(path), "%s/single.v", tmpdir);

    LogicNode single_in;
    memset(&single_in, 0, sizeof(single_in));
    single_in.type = LOGIC_INPUT;
    LogicNode* single_in_arr[1] = {&single_in};

    LogicNode trailing_wire;
    memset(&trailing_wire, 0, sizeof(trailing_wire));
    trailing_wire.type = LOGIC_WIRE;
    LogicNode* trailing_wire_arr[1] = {&trailing_wire};

    GroupedNode dummy_head;
    GroupedNode port_node;
    GroupedNode wire_node;
    GroupedNode reg_head;
    memset(&dummy_head, 0, sizeof(dummy_head));
    memset(&port_node, 0, sizeof(port_node));
    memset(&wire_node, 0, sizeof(wire_node));
    memset(&reg_head, 0, sizeof(reg_head));

    port_node.is_input = 1;
    port_node.num_bits = 1;
    port_node.signal_name = "only_in";
    port_node.nodes = single_in_arr;
    port_node.next_node = &wire_node;

    wire_node.is_input = 0;
    wire_node.num_bits = 1;
    wire_node.signal_name = "internal_w";
    wire_node.nodes = trailing_wire_arr;

    dummy_head.next_node = &port_node;

    LogicGenRet fake;
    memset(&fake, 0, sizeof(fake));
    fake.signals_list = &dummy_head;
    fake.reg_signals_list = &reg_head;

    ftype out = b_fopen(path, FILE_DIR_WRITE);
    if (out == FOPEN_BAD_RES) {
        remove_tree(tmpdir);
        return 1;
    }
    write_verilog_header("single_port_mod", &fake, &out, 0);
    b_fclose(&out);

    int failed = check_header_no_trailing_comma("single_port_header", path);
    if (!failed) {
        char* txt = read_entire_file(path, NULL);
        if (!txt || strstr(txt, "\tinput only_in\n);") == NULL) {
            fprintf(stderr, "FAIL single_port_header: unexpected header:\n%s\n", txt ? txt : "(null)");
            failed = 1;
        }
        free(txt);
    }

    char empty_path[4096];
    snprintf(empty_path, sizeof(empty_path), "%s/empty.v", tmpdir);
    dummy_head.next_node = &wire_node;
    out = b_fopen(empty_path, FILE_DIR_WRITE);
    if (out == FOPEN_BAD_RES) {
        remove_tree(tmpdir);
        return 1;
    }
    write_verilog_header("zero_port_mod", &fake, &out, 0);
    b_fclose(&out);

    if (!failed) {
        failed = check_header_no_trailing_comma("zero_port_header", empty_path);
        char* txt = read_entire_file(empty_path, NULL);
        if (!txt || strstr(txt, "module zero_port_mod(\n);") == NULL) {
            fprintf(stderr, "FAIL zero_port_header: unexpected header:\n%s\n", txt ? txt : "(null)");
            failed = 1;
        }
        free(txt);
    }

    remove_tree(tmpdir);
    if (!failed) printf("PASS header_edge_cases\n");
    return failed;
}

int main(void) {
    char repo_dir[4096];
    if (!getcwd(repo_dir, sizeof(repo_dir))) return 1;

    int failed = 0;

    if (test_header_edge_cases() != 0) failed = 1;

    char sample_path[4160];
    snprintf(sample_path, sizeof(sample_path), "%s/samples/mcpu32.txt", repo_dir);
    if (verify_design("mcpu32", repo_dir, sample_path, 0, 0) != 0) failed = 1;

    snprintf(sample_path, sizeof(sample_path), "%s/samples/vga3.txt", repo_dir);
    if (verify_design("vga3", repo_dir, sample_path, 0, 0) != 0) failed = 1;

    char small_dir[] = "/tmp/fl-vsmall-XXXXXX";
    if (!mkdtemp(small_dir)) return 1;
    char small_design[4160];
    snprintf(small_design, sizeof(small_design), "%s/small.txt", small_dir);
    const char* small_src =
        "input clk;\n"
        "input clk_n;\n"
        "input a;\n"
        "input [4] bus_in;\n"
        "output [4] bus_out = (bus_in ^ r) | {1b0, 1b1, a, !a};\n"
        "output passthrough = a;\n"
        "reg [4] r;\n"
        "wire trailing_internal = a & r[0];\n"
        "clocked clk, clk_n;\n"
        "r <= bus_in ^ {trailing_internal, r[2:0]};\n";
    if (write_text_file(small_design, small_src) != 0) {
        remove_tree(small_dir);
        return 1;
    }
    if (verify_design("small_post_place_diodes", repo_dir, small_design, 1, 1) != 0) failed = 1;
    remove_tree(small_dir);

    if (failed) return 1;
    printf("ALL VERILOG DUMP TESTS PASSED\n");
    return 0;
}

#else

int main(void) {
    printf("SKIP test_verilog_dumps (built without VERILOG_DUMPS)\n");
    return 0;
}

#endif
