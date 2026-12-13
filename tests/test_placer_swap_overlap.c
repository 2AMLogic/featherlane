#define _POSIX_C_SOURCE 200809L

#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../xorshift.h"
#include "../logger.h"
#include "../dynmem.h"
#include "../logic.h"
#include "../techmap.h"
#include "../utils.h"
#include "../stdbridge.h"
#include "../pdn.h"
#include "../placer.h"

extern int32_t p_overlap_dist(CellMapping* mapping, CellMapping* cell);
extern int32_t p_check_overlap_exhaustive(CellMapping* mapping, RowBufferHead* row_buffer);
extern uint8_t p_append_cell_to_buffers(CellMapping* placements, CellMapping* m, RowBufferHead** row_buffers);
extern void p_optimization_iterations(const uint64_t initial_temperature, CellMapping* placements, RowBufferHead** row_buffers, uint32_t total_gates, RowBufferHead* io_cells, uint32_t total_ios, const uint32_t x_limit, const SCL* scl, Rect core_area, Xoshiro256ppState* xorshift_state, uint16_t effort, uint8_t inv_temp_decay_rate);

typedef struct TestSCL {
    SCL scl;
    StandardCell input_cell;
    StandardCell output_cell;
    StandardCell buffer_cell;
    StandardCell clockbuffer_cell;
    StandardCell tap_cell;
    StandardCell diode_cell;
    StandardCell fill_cell;
    StandardCell narrow_cell;
    StandardCell medium_cell;
    StandardCell wide_cell;
} TestSCL;

static void init_stdcell(StandardCell* cell, const char* name, uint8_t width) {
    memset(cell, 0, sizeof(*cell));
    cell->name = (char*)name;
    cell->widths[0] = width;
    cell->size_options[0] = 1;
}

static void init_test_scl(TestSCL* ts) {
    memset(ts, 0, sizeof(*ts));
    init_stdcell(&ts->input_cell, "IN", 2);
    init_stdcell(&ts->output_cell, "OUT", 2);
    init_stdcell(&ts->buffer_cell, "BUF", 9);
    init_stdcell(&ts->clockbuffer_cell, "CLKBUF", 18);
    init_stdcell(&ts->tap_cell, "TAP", 2);
    init_stdcell(&ts->diode_cell, "DIODE", 2);
    init_stdcell(&ts->narrow_cell, "INV", 4);
    init_stdcell(&ts->medium_cell, "XOR2", 14);
    init_stdcell(&ts->wide_cell, "DFF", 34);

    ts->fill_cell.name = "FILL";
    ts->fill_cell.widths[0] = 1;
    ts->fill_cell.widths[1] = 2;
    ts->fill_cell.widths[2] = 4;
    ts->fill_cell.widths[3] = 8;
    ts->fill_cell.size_options[0] = 1;
    ts->fill_cell.size_options[1] = 2;
    ts->fill_cell.size_options[2] = 4;
    ts->fill_cell.size_options[3] = 8;

    ts->scl.cell_width = 1;
    ts->scl.cell_height = 7;
    ts->scl.input_cell = &ts->input_cell;
    ts->scl.output_cell = &ts->output_cell;
    ts->scl.buffer_cell = &ts->buffer_cell;
    ts->scl.clockbuffer_cell = &ts->clockbuffer_cell;
    ts->scl.tap_cell = &ts->tap_cell;
    ts->scl.diode_cell = &ts->diode_cell;
    ts->scl.fill_cell = &ts->fill_cell;
    ts->scl.cells = &ts->narrow_cell;
    ts->scl.num_cells = 1;
}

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

static void end_capture_buf(int saved_stdout, FILE* tmp_out, char* buf, size_t buf_size) {
    fflush(stdout);
    dup2(saved_stdout, STDOUT_FILENO);
    close(saved_stdout);
    if (buf && buf_size > 0) {
        rewind(tmp_out);
        size_t n = fread(buf, 1, buf_size - 1, tmp_out);
        buf[n] = '\0';
    }
    fclose(tmp_out);
}

static void end_capture(int saved_stdout, FILE* tmp_out) {
    end_capture_buf(saved_stdout, tmp_out, NULL, 0);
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

static CellMapping* alloc_cell(StandardCell* sc, uint32_t x, uint32_t y) {
    CellMapping* m = (CellMapping*)malloc_c(sizeof(CellMapping));
    if (!m) abort();
    memset(m, 0, sizeof(*m));
    m->cell = sc;
    m->x = x;
    m->y = y;
    return m;
}

static void connect_cells(CellMapping* src, CellMapping* dst, uint8_t in_slot) {
    CellMapping** next_out = (CellMapping**)malloc_c(sizeof(CellMapping*) * (src->num_outputs + 1));
    if (!next_out) abort();
    if (src->num_outputs > 0) {
        memcpy(next_out, src->cell_outputs, sizeof(CellMapping*) * src->num_outputs);
        free_c(src->cell_outputs);
    }
    next_out[src->num_outputs] = dst;
    src->cell_outputs = next_out;
    src->num_outputs++;
    dst->cell_inputs[in_slot] = src;
}

static RowBufferHead** alloc_row_buffers(uint32_t height) {
    RowBufferHead** rbs = (RowBufferHead**)malloc_c(sizeof(RowBufferHead*) * (height + 1));
    if (!rbs) abort();
    for (uint32_t i = 0; i <= height; i++) {
        rbs[i] = (RowBufferHead*)malloc_c(sizeof(RowBufferHead));
        if (!rbs[i]) abort();
        memset(rbs[i], 0, sizeof(RowBufferHead));
    }
    return rbs;
}

static void free_row_buffers(RowBufferHead** rbs, uint32_t height) {
    for (uint32_t i = 0; i <= height; i++) {
        RowBufferEntry* cur = rbs[i]->next_node;
        while (cur) {
            RowBufferEntry* next = cur->next_node;
            free_c(cur);
            cur = next;
        }
        free_c(rbs[i]);
    }
    free_c(rbs);
}

static void free_placements(CellMapping* head) {
    while (head) {
        CellMapping* next = head->next_node;
        if (head->cell_outputs) free_c(head->cell_outputs);
        free_c(head);
        head = next;
    }
}

static void append_io_entry(RowBufferHead* io_cells, CellMapping* m) {
    RowBufferEntry* e = (RowBufferEntry*)malloc_c(sizeof(RowBufferEntry));
    if (!e) abort();
    memset(e, 0, sizeof(*e));
    e->cell = m;
    if (!io_cells->next_node) {
        io_cells->next_node = e;
    } else {
        RowBufferEntry* tail = io_cells->next_node;
        while (tail->next_node) tail = tail->next_node;
        tail->next_node = e;
        e->prev_node = tail;
    }
    io_cells->cell_count++;
}

static int verify_row_buffers(RowBufferHead** row_buffers, Rect core_area, const char* label) {
    int overlaps = 0;
    for (uint32_t y = 0; y < core_area.height; y++) {
        uint32_t count = 0;
        RowBufferEntry* prev = NULL;
        RowBufferEntry* cur = row_buffers[y]->next_node;
        while (cur) {
            count++;
            CellMapping* c = cur->cell;
            uint8_t w = c->cell->widths[c->size_idx];
            if (c->y != y) {
                fprintf(stderr, "FAIL %s: cell %s in row %u has y=%u\n", label, c->cell->name, y, c->y);
                overlaps++;
            }
            if (c->x + w > core_area.width) {
                fprintf(stderr, "FAIL %s: cell %s at (%u,%u) w=%u out of bounds (width=%u)\n",
                        label, c->cell->name, c->x, c->y, w, core_area.width);
                overlaps++;
            }
            if (prev) {
                CellMapping* p = prev->cell;
                uint8_t pw = p->cell->widths[p->size_idx];
                if (p->x >= c->x) {
                    fprintf(stderr, "FAIL %s: row %u unsorted: prev (%s x=%u w=%u) >= cur (%s x=%u w=%u)\n",
                            label, y, p->cell->name, p->x, pw, c->cell->name, c->x, w);
                    overlaps++;
                } else if (p->x + pw > c->x) {
                    fprintf(stderr, "FAIL %s: row %u overlap: prev (%s x=%u w=%u) overlaps cur (%s x=%u w=%u)\n",
                            label, y, p->cell->name, p->x, pw, c->cell->name, c->x, w);
                    overlaps++;
                }
            }
            if (p_check_overlap_exhaustive(c, row_buffers[y]) != 0) {
                fprintf(stderr, "FAIL %s: exhaustive overlap for %s at (%u,%u) w=%u\n",
                        label, c->cell->name, c->x, c->y, w);
                overlaps++;
            }
            prev = cur;
            cur = cur->next_node;
        }
        if (count != row_buffers[y]->cell_count) {
            fprintf(stderr, "FAIL %s: row %u cell_count mismatch (%u != %u)\n",
                    label, y, count, row_buffers[y]->cell_count);
            overlaps++;
        }
    }
    return overlaps;
}

static int verify_placements_list_no_overlaps(CellMapping* placements, Rect core_area, const char* label) {
    int errors = 0;
    for (CellMapping* a = placements; a != NULL; a = a->next_node) {
        uint8_t wa = a->cell->widths[a->size_idx];
        if (a->y >= core_area.height || a->x + wa > core_area.width) {
            fprintf(stderr, "FAIL %s: cell %s at (%u,%u) w=%u out of bounds\n",
                    label, a->cell->name, a->x, a->y, wa);
            errors++;
        }
        for (CellMapping* b = a->next_node; b != NULL; b = b->next_node) {
            if (a->y != b->y) continue;
            if (p_overlap_dist(a, b) != 0) {
                uint8_t wb = b->cell->widths[b->size_idx];
                fprintf(stderr, "FAIL %s: overlap on row %u between %s(x=%u,w=%u) and %s(x=%u,w=%u)\n",
                        label, a->y, a->cell->name, a->x, wa, b->cell->name, b->x, wb);
                errors++;
            }
        }
    }
    return errors;
}

static int run_cross_row_case(uint64_t initial_temp, uint64_t seed) {
    TestSCL ts;
    init_test_scl(&ts);

    Rect core_area = {.x = 0, .y = 0, .width = 160, .height = 6};
    uint32_t x_limit = 120;
    RowBufferHead** rbs = alloc_row_buffers(core_area.height);
    RowBufferHead* io_cells = rbs[core_area.height];

    CellMapping* in_left = alloc_cell(&ts.input_cell, 0, 1);
    CellMapping* in_right = alloc_cell(&ts.input_cell, 158, 4);
    CellMapping* out_left = alloc_cell(&ts.output_cell, 0, 4);
    CellMapping* out_right = alloc_cell(&ts.output_cell, 158, 1);

    CellMapping* placements = in_left;
    p_append_cell_to_buffers(NULL, in_left, rbs);
    p_append_cell_to_buffers(placements, in_right, rbs);
    p_append_cell_to_buffers(placements, out_left, rbs);
    p_append_cell_to_buffers(placements, out_right, rbs);
    append_io_entry(io_cells, in_left);
    append_io_entry(io_cells, in_right);
    append_io_entry(io_cells, out_left);
    append_io_entry(io_cells, out_right);

    uint32_t total_gates = 4;
    CellMapping* gates[24];
    uint32_t gate_idx = 0;

    for (uint32_t row = 1; row <= 4; row++) {
        uint32_t x = 10;
        for (uint32_t col = 0; col < 6; col++) {
            StandardCell* sc;
            if (((row + col) % 3) == 0) sc = &ts.wide_cell;
            else if (((row + col) % 3) == 1) sc = &ts.medium_cell;
            else sc = &ts.narrow_cell;
            CellMapping* g = alloc_cell(sc, x, row);
            x += sc->widths[0] + 1;
            p_append_cell_to_buffers(placements, g, rbs);
            gates[gate_idx++] = g;
            total_gates++;
        }
    }

    for (uint32_t i = 0; i < gate_idx; i++) {
        if (i % 2 == 0) {
            connect_cells(in_right, gates[i], 0);
            connect_cells(gates[i], out_left, 0);
        } else {
            connect_cells(in_left, gates[i], 0);
            connect_cells(gates[i], out_right, 0);
        }
        if (i + 7 < gate_idx) {
            connect_cells(gates[i], gates[i + 7], 1);
        }
    }

    Xoshiro256ppState rng = {.s = {seed, 0x2512200, 0x999999999, 0x11111111}};
    xoshiro256pp_next(&rng);
    xoshiro256pp_next(&rng);
    xoshiro256pp_next(&rng);
    xoshiro256pp_next(&rng);

    int saved_out = -1;
    FILE* tmp_out = NULL;
    if (begin_capture(&saved_out, &tmp_out) != 0) abort();
    p_optimization_iterations(initial_temp, placements, rbs, total_gates, io_cells, 4, x_limit, &ts.scl, core_area, &rng, 40, 14);
    end_capture(saved_out, tmp_out);

    char label[128];
    snprintf(label, sizeof(label), "cross_row(temp=%lu,seed=0x%lx)", (unsigned long)initial_temp, (unsigned long)seed);
    int errors = verify_row_buffers(rbs, core_area, label);

    free_row_buffers(rbs, core_area.height);
    free_placements(placements);
    return errors;
}

static int run_same_row_adjacent_case(uint64_t initial_temp, uint64_t seed) {
    TestSCL ts;
    init_test_scl(&ts);

    Rect core_area = {.x = 0, .y = 0, .width = 140, .height = 3};
    uint32_t x_limit = 100;
    RowBufferHead** rbs = alloc_row_buffers(core_area.height);
    RowBufferHead* io_cells = rbs[core_area.height];

    CellMapping* in_left = alloc_cell(&ts.input_cell, 4, 0);
    CellMapping* in_right = alloc_cell(&ts.input_cell, 120, 0);
    CellMapping* out_left = alloc_cell(&ts.output_cell, 4, 2);
    CellMapping* out_right = alloc_cell(&ts.output_cell, 120, 2);

    CellMapping* placements = in_left;
    p_append_cell_to_buffers(NULL, in_left, rbs);
    p_append_cell_to_buffers(placements, in_right, rbs);
    p_append_cell_to_buffers(placements, out_left, rbs);
    p_append_cell_to_buffers(placements, out_right, rbs);
    append_io_entry(io_cells, in_left);
    append_io_entry(io_cells, in_right);
    append_io_entry(io_cells, out_left);
    append_io_entry(io_cells, out_right);

    StandardCell* pattern[8] = {
        &ts.narrow_cell, &ts.medium_cell, &ts.narrow_cell, &ts.wide_cell,
        &ts.narrow_cell, &ts.medium_cell, &ts.narrow_cell, &ts.medium_cell
    };
    CellMapping* row_cells[8];
    uint32_t x = 6;
    for (uint32_t i = 0; i < 8; i++) {
        row_cells[i] = alloc_cell(pattern[i], x, 1);
        x += pattern[i]->widths[0];
        p_append_cell_to_buffers(placements, row_cells[i], rbs);
    }

    for (uint32_t i = 0; i < 8; i++) {
        if (i < 4) {
            connect_cells(in_right, row_cells[i], 0);
            connect_cells(row_cells[i], out_right, 0);
        } else {
            connect_cells(in_left, row_cells[i], 0);
            connect_cells(row_cells[i], out_left, 0);
        }
    }

    Xoshiro256ppState rng = {.s = {seed, 0x2512200, 0x999999999, 0x11111111}};
    xoshiro256pp_next(&rng);
    xoshiro256pp_next(&rng);
    xoshiro256pp_next(&rng);
    xoshiro256pp_next(&rng);

    int saved_out = -1;
    FILE* tmp_out = NULL;
    if (begin_capture(&saved_out, &tmp_out) != 0) abort();
    p_optimization_iterations(initial_temp, placements, rbs, 12, io_cells, 4, x_limit, &ts.scl, core_area, &rng, 60, 14);
    end_capture(saved_out, tmp_out);

    char label[128];
    snprintf(label, sizeof(label), "same_row_adjacent(temp=%lu,seed=0x%lx)", (unsigned long)initial_temp, (unsigned long)seed);
    int errors = verify_row_buffers(rbs, core_area, label);

    free_row_buffers(rbs, core_area.height);
    free_placements(placements);
    return errors;
}

static int test_place_end_to_end_no_overlaps(void) {
    char orig_cwd[4096];
    if (!getcwd(orig_cwd, sizeof(orig_cwd))) return 1;
    char tmpdir[] = "/tmp/fl-placer-swap-XXXXXX";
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

    TestSCL ts;
    init_test_scl(&ts);

    const uint32_t num_lanes = 24;
    const uint32_t stages = 4;
    CellMapping* ins[24];
    CellMapping* outs[24];
    CellMapping* stages_cells[24][4];
    NetlistEntry in_entries[24];
    NetlistEntry out_entries[24];
    memset(in_entries, 0, sizeof(in_entries));
    memset(out_entries, 0, sizeof(out_entries));

    for (uint32_t i = 0; i < num_lanes; i++) {
        ins[i] = alloc_cell(&ts.input_cell, 0, 0);
        outs[i] = alloc_cell(&ts.output_cell, 0, 0);
        in_entries[i].value = ins[i];
        out_entries[i].value = outs[i];
        if (i > 0) {
            in_entries[i - 1].next_node = &in_entries[i];
            out_entries[i - 1].next_node = &out_entries[i];
        }
        for (uint32_t s = 0; s < stages; s++) {
            StandardCell* sc;
            if ((i + s) % 3 == 0) sc = &ts.wide_cell;
            else if ((i + s) % 3 == 1) sc = &ts.medium_cell;
            else sc = &ts.narrow_cell;
            stages_cells[i][s] = alloc_cell(sc, 0, 0);
        }
    }

    for (uint32_t i = 0; i < num_lanes; i++) {
        connect_cells(ins[i], stages_cells[i][0], 0);
        for (uint32_t s = 0; s + 1 < stages; s++) {
            connect_cells(stages_cells[i][s], stages_cells[i][s + 1], 0);
            connect_cells(stages_cells[(i + 5) % num_lanes][s], stages_cells[i][s + 1], 1);
        }
        connect_cells(stages_cells[i][stages - 1], outs[i], 0);
    }

    Rect core_area = {.x = 0, .y = 0, .width = 300, .height = 50};
    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    CellMapping* placements = NULL;

    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[32768];
    if (begin_capture(&saved_out, &tmp_out) != 0) abort();
    uint8_t rc = place(&ts.scl, &pdn, core_area, 100000, 80, 1000000, 49, 40, 14,
                       &in_entries[0], &out_entries[0], NULL, 0, &placements, 0x69141FB62169694UL);
    end_capture_buf(saved_out, tmp_out, outbuf, sizeof(outbuf));

    int chdir_rc = chdir(orig_cwd);
    cleanup_renders_dir(tmpdir);

    int errors = 0;
    if (chdir_rc != 0) errors++;
    if (rc != 0 || placements == NULL) {
        fprintf(stderr, "FAIL test_place_end_to_end_no_overlaps: place() failed with rc=%u\n%s\n", rc, outbuf);
        errors++;
    } else {
        errors += verify_placements_list_no_overlaps(placements, core_area, "place_end_to_end");
        free_placements(placements);
    }
    return errors;
}

int main(void) {
    int failures = 0;
    uint64_t seeds[4] = {
        0x69141FB62169694UL,
        0x351F89C62169ABCDUL,
        0x123456789ABCDEF0UL,
        0xCAFEBABE1337BEEFUL
    };

    for (int i = 0; i < 4; i++) {
        if (run_cross_row_case(50000, seeds[i]) != 0) failures++;
        if (run_cross_row_case(0, seeds[i]) != 0) failures++;
        if (run_same_row_adjacent_case(50000, seeds[i]) != 0) failures++;
        if (run_same_row_adjacent_case(0, seeds[i]) != 0) failures++;
    }
    if (test_place_end_to_end_no_overlaps() != 0) failures++;

    if (failures != 0) {
        fprintf(stderr, "FAIL test_placer_swap_overlap: %d failing cases\n", failures);
        return 1;
    }
    printf("PASS test_placer_swap_overlap\n");
    return 0;
}
