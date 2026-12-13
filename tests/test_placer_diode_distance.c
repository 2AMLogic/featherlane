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

typedef struct TestSCL {
    SCL scl;
    StandardCell input_cell;
    StandardCell output_cell;
    StandardCell buffer_cell;
    StandardCell clockbuffer_cell;
    StandardCell tap_cell;
    StandardCell diode_cell;
    StandardCell fill_cell;
    StandardCell gate_cell;
} TestSCL;

static void init_stdcell(StandardCell* cell, const char* name, uint8_t width) {
    memset(cell, 0, sizeof(*cell));
    cell->name = (char*)name;
    cell->widths[0] = width;
    cell->size_options[0] = 1;
}

static void init_test_scl(TestSCL* ts, uint8_t cell_width, uint8_t cell_height) {
    memset(ts, 0, sizeof(*ts));
    init_stdcell(&ts->input_cell, "IN", 2);
    init_stdcell(&ts->output_cell, "OUT", 2);
    init_stdcell(&ts->buffer_cell, "BUF", 9);
    init_stdcell(&ts->clockbuffer_cell, "CLKBUF", 18);
    init_stdcell(&ts->tap_cell, "TAP", 2);
    init_stdcell(&ts->diode_cell, "DIODE", 2);
    init_stdcell(&ts->gate_cell, "INV", 4);

    ts->fill_cell.name = "FILL";
    ts->fill_cell.widths[0] = 1;
    ts->fill_cell.widths[1] = 2;
    ts->fill_cell.widths[2] = 4;
    ts->fill_cell.widths[3] = 8;
    ts->fill_cell.size_options[0] = 1;
    ts->fill_cell.size_options[1] = 2;
    ts->fill_cell.size_options[2] = 4;
    ts->fill_cell.size_options[3] = 8;

    ts->scl.cell_width = cell_width;
    ts->scl.cell_height = cell_height;
    ts->scl.input_cell = &ts->input_cell;
    ts->scl.output_cell = &ts->output_cell;
    ts->scl.buffer_cell = &ts->buffer_cell;
    ts->scl.clockbuffer_cell = &ts->clockbuffer_cell;
    ts->scl.tap_cell = &ts->tap_cell;
    ts->scl.diode_cell = &ts->diode_cell;
    ts->scl.fill_cell = &ts->fill_cell;
    ts->scl.cells = &ts->gate_cell;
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

static void end_capture(int saved_stdout, FILE* tmp_out) {
    fflush(stdout);
    dup2(saved_stdout, STDOUT_FILENO);
    close(saved_stdout);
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

static CellMapping* alloc_cell(StandardCell* sc) {
    CellMapping* m = (CellMapping*)malloc_c(sizeof(CellMapping));
    if (!m) abort();
    memset(m, 0, sizeof(*m));
    m->cell = sc;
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

static void free_placements(CellMapping* head) {
    while (head) {
        CellMapping* next = head->next_node;
        if (head->cell_outputs) free_c(head->cell_outputs);
        free_c(head);
        head = next;
    }
}

static uint32_t abs_diff_u32(uint32_t a, uint32_t b) {
    int32_t diff = (int32_t)a - (int32_t)b;
    return (uint32_t)(diff < 0 ? -diff : diff);
}

static uint32_t true_diode_distance(const SCL* scl, const CellMapping* driver, const CellMapping* sink) {
    uint32_t endx = driver->x + driver->cell->widths[driver->size_idx];
    uint32_t dx = abs_diff_u32(sink->x, endx) * scl->cell_width;
    uint32_t dy = abs_diff_u32(sink->y, driver->y) * scl->cell_height;
    return dx + dy;
}

static uint32_t buggy_diode_distance(const SCL* scl, const CellMapping* driver, const CellMapping* sink) {
    uint32_t endx = driver->x + driver->cell->widths[driver->size_idx];
    uint32_t dx = abs_diff_u32(sink->x, endx) * scl->cell_width;
    uint32_t dy = abs_diff_u32(sink->y, driver->x) * scl->cell_height;
    return dx + dy;
}

static uint32_t count_diodes_on_net(const CellMapping* driver, const StandardCell* diode_cell) {
    uint32_t count = 0;
    for (uint16_t i = 0; i < driver->num_outputs; i++) {
        if (driver->cell_outputs[i]->cell == diode_cell) count++;
    }
    return count;
}

static uint32_t count_diodes_on_net_at_row(const CellMapping* driver, const StandardCell* diode_cell, uint32_t row) {
    uint32_t count = 0;
    for (uint16_t i = 0; i < driver->num_outputs; i++) {
        CellMapping* out = driver->cell_outputs[i];
        if (out->cell == diode_cell && out->y == row) count++;
    }
    return count;
}

typedef struct ChainRunResult {
    uint8_t rc;
    uint32_t g1_x;
    uint32_t g1_y;
    uint32_t g2_x;
    uint32_t g2_y;
    uint32_t true_dist;
    uint32_t buggy_dist;
    uint32_t g1_diodes;
    uint32_t g1_diodes_at_g1_row;
    uint32_t g1_diodes_at_g2_row;
} ChainRunResult;

static ChainRunResult run_chain_case(uint8_t cell_width, uint8_t cell_height, Rect core_area, uint32_t diode_cutoff, uint64_t seed) {
    TestSCL ts;
    init_test_scl(&ts, cell_width, cell_height);

    CellMapping* in_cell = alloc_cell(&ts.input_cell);
    CellMapping* g1 = alloc_cell(&ts.gate_cell);
    CellMapping* g2 = alloc_cell(&ts.gate_cell);
    CellMapping* out_cell = alloc_cell(&ts.output_cell);

    connect_cells(in_cell, g1, 0);
    connect_cells(g1, g2, 0);
    connect_cells(g2, out_cell, 0);

    NetlistEntry in_entry = {.value = in_cell, .next_node = NULL};
    NetlistEntry out_entry = {.value = out_cell, .next_node = NULL};
    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    CellMapping* placements = NULL;

    int saved_out = -1;
    FILE* tmp_out = NULL;
    if (begin_capture(&saved_out, &tmp_out) != 0) abort();
    uint8_t rc = place(&ts.scl, &pdn, core_area, 100000, 80, diode_cutoff, 500, 0, 14,
                       &in_entry, &out_entry, NULL, 0, &placements, seed);
    end_capture(saved_out, tmp_out);

    ChainRunResult res;
    memset(&res, 0, sizeof(res));
    res.rc = rc;
    if (rc == 0 && placements != NULL) {
        res.g1_x = g1->x;
        res.g1_y = g1->y;
        res.g2_x = g2->x;
        res.g2_y = g2->y;
        res.true_dist = true_diode_distance(&ts.scl, g1, g2);
        res.buggy_dist = buggy_diode_distance(&ts.scl, g1, g2);
        res.g1_diodes = count_diodes_on_net(g1, &ts.diode_cell);
        res.g1_diodes_at_g1_row = count_diodes_on_net_at_row(g1, &ts.diode_cell, g1->y);
        res.g1_diodes_at_g2_row = count_diodes_on_net_at_row(g1, &ts.diode_cell, g2->y);
        free_placements(placements);
    }
    return res;
}

static int verify_chain_seed(const char* kind, uint8_t cell_width, uint8_t cell_height, Rect core_area, uint64_t seed, const ChainRunResult* base) {
    int errors = 0;

    uint32_t low = base->true_dist < base->buggy_dist ? base->true_dist : base->buggy_dist;
    uint32_t high = base->true_dist > base->buggy_dist ? base->true_dist : base->buggy_dist;
    uint32_t mid = low + (high - low) / 2;
    uint32_t expected_mid = base->true_dist > mid ? 2u : 0u;

    ChainRunResult r_mid = run_chain_case(cell_width, cell_height, core_area, mid, seed);
    if (r_mid.rc != 0 || r_mid.g1_x != base->g1_x || r_mid.g1_y != base->g1_y || r_mid.g2_x != base->g2_x || r_mid.g2_y != base->g2_y) {
        fprintf(stderr, "FAIL %s seed=0x%lx mid=%u: placement shifted or failed (rc=%u)\n",
                kind, (unsigned long)seed, mid, r_mid.rc);
        return 1;
    }
    if (r_mid.g1_diodes != expected_mid) {
        fprintf(stderr, "FAIL %s seed=0x%lx (g1=(%u,%u), g2=(%u,%u), true=%u, buggy=%u, cutoff=%u): expected %u diodes, got %u\n",
                kind, (unsigned long)seed, base->g1_x, base->g1_y, base->g2_x, base->g2_y,
                base->true_dist, base->buggy_dist, mid, expected_mid, r_mid.g1_diodes);
        errors++;
    }

    ChainRunResult r_eq = run_chain_case(cell_width, cell_height, core_area, base->true_dist, seed);
    if (r_eq.rc != 0 || r_eq.g1_x != base->g1_x || r_eq.g1_y != base->g1_y || r_eq.g2_x != base->g2_x || r_eq.g2_y != base->g2_y) {
        fprintf(stderr, "FAIL %s seed=0x%lx eq=%u: placement shifted or failed (rc=%u)\n",
                kind, (unsigned long)seed, base->true_dist, r_eq.rc);
        return 1;
    }
    if (r_eq.g1_diodes != 0) {
        fprintf(stderr, "FAIL %s seed=0x%lx exact-equal cutoff=%u: expected 0 diodes, got %u\n",
                kind, (unsigned long)seed, base->true_dist, r_eq.g1_diodes);
        errors++;
    }

    if (base->true_dist > 0) {
        ChainRunResult r_lt = run_chain_case(cell_width, cell_height, core_area, base->true_dist - 1, seed);
        if (r_lt.rc != 0 || r_lt.g1_x != base->g1_x || r_lt.g1_y != base->g1_y || r_lt.g2_x != base->g2_x || r_lt.g2_y != base->g2_y) {
            fprintf(stderr, "FAIL %s seed=0x%lx lt=%u: placement shifted or failed (rc=%u)\n",
                    kind, (unsigned long)seed, base->true_dist - 1, r_lt.rc);
            return 1;
        }
        if (r_lt.g1_diodes != 2 || r_lt.g1_diodes_at_g1_row != 1 || r_lt.g1_diodes_at_g2_row != 1) {
            fprintf(stderr, "FAIL %s seed=0x%lx just-below cutoff=%u: expected 2 diodes (1 at y=%u, 1 at y=%u), got total=%u (g1_row=%u, g2_row=%u)\n",
                    kind, (unsigned long)seed, base->true_dist - 1, base->g1_y, base->g2_y,
                    r_lt.g1_diodes, r_lt.g1_diodes_at_g1_row, r_lt.g1_diodes_at_g2_row);
            errors++;
        }
    }

    return errors;
}

static int test_chain_geometry(uint8_t cell_width, uint8_t cell_height) {
    Rect core_area = {.x = 0, .y = 0, .width = 180, .height = 60};
    int false_pos_tested = 0;
    int false_neg_tested = 0;
    int errors = 0;

    for (uint64_t seed = 1; seed <= 256 && (false_pos_tested < 3 || false_neg_tested < 3); seed++) {
        ChainRunResult base = run_chain_case(cell_width, cell_height, core_area, 1000000, seed);
        if (base.rc != 0 || base.g1_y == base.g2_y || base.true_dist == 0) continue;

        if (false_pos_tested < 3 && base.buggy_dist >= base.true_dist + 200) {
            errors += verify_chain_seed("false_positive", cell_width, cell_height, core_area, seed, &base);
            false_pos_tested++;
        } else if (false_neg_tested < 3 && base.true_dist >= base.buggy_dist + 120) {
            errors += verify_chain_seed("false_negative", cell_width, cell_height, core_area, seed, &base);
            false_neg_tested++;
        }
    }

    if (false_pos_tested < 3 || false_neg_tested < 3) {
        fprintf(stderr, "FAIL test_chain_geometry(%u,%u): insufficient seeds found (fp=%d, fn=%d)\n",
                cell_width, cell_height, false_pos_tested, false_neg_tested);
        errors++;
    }
    return errors;
}

typedef struct FanoutRunResult {
    uint8_t rc;
    uint32_t g1_x;
    uint32_t g1_y;
    uint32_t g2_x;
    uint32_t g2_y;
    uint32_t g3_x;
    uint32_t g3_y;
    uint32_t true_d2;
    uint32_t buggy_d2;
    uint32_t true_d3;
    uint32_t buggy_d3;
    uint32_t g1_diodes;
    uint32_t g1_diodes_at_g1_row;
    uint32_t g1_diodes_at_g2_row;
    uint32_t g1_diodes_at_g3_row;
} FanoutRunResult;

static FanoutRunResult run_fanout_case(Rect core_area, uint32_t diode_cutoff, uint64_t seed) {
    TestSCL ts;
    init_test_scl(&ts, 1, 7);

    CellMapping* in_cell = alloc_cell(&ts.input_cell);
    CellMapping* g1 = alloc_cell(&ts.gate_cell);
    CellMapping* g2 = alloc_cell(&ts.gate_cell);
    CellMapping* g3 = alloc_cell(&ts.gate_cell);
    CellMapping* out1 = alloc_cell(&ts.output_cell);
    CellMapping* out2 = alloc_cell(&ts.output_cell);

    connect_cells(in_cell, g1, 0);
    connect_cells(g1, g2, 0);
    connect_cells(g1, g3, 0);
    connect_cells(g2, out1, 0);
    connect_cells(g3, out2, 0);

    NetlistEntry in_entry = {.value = in_cell, .next_node = NULL};
    NetlistEntry out_entry2 = {.value = out2, .next_node = NULL};
    NetlistEntry out_entry1 = {.value = out1, .next_node = &out_entry2};
    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    CellMapping* placements = NULL;

    int saved_out = -1;
    FILE* tmp_out = NULL;
    if (begin_capture(&saved_out, &tmp_out) != 0) abort();
    uint8_t rc = place(&ts.scl, &pdn, core_area, 100000, 80, diode_cutoff, 500, 0, 14,
                       &in_entry, &out_entry1, NULL, 0, &placements, seed);
    end_capture(saved_out, tmp_out);

    FanoutRunResult res;
    memset(&res, 0, sizeof(res));
    res.rc = rc;
    if (rc == 0 && placements != NULL) {
        res.g1_x = g1->x;
        res.g1_y = g1->y;
        res.g2_x = g2->x;
        res.g2_y = g2->y;
        res.g3_x = g3->x;
        res.g3_y = g3->y;
        res.true_d2 = true_diode_distance(&ts.scl, g1, g2);
        res.buggy_d2 = buggy_diode_distance(&ts.scl, g1, g2);
        res.true_d3 = true_diode_distance(&ts.scl, g1, g3);
        res.buggy_d3 = buggy_diode_distance(&ts.scl, g1, g3);
        res.g1_diodes = count_diodes_on_net(g1, &ts.diode_cell);
        res.g1_diodes_at_g1_row = count_diodes_on_net_at_row(g1, &ts.diode_cell, g1->y);
        res.g1_diodes_at_g2_row = count_diodes_on_net_at_row(g1, &ts.diode_cell, g2->y);
        res.g1_diodes_at_g3_row = count_diodes_on_net_at_row(g1, &ts.diode_cell, g3->y);
        free_placements(placements);
    }
    return res;
}

static int test_multifanout_selectivity(void) {
    Rect core_area = {.x = 0, .y = 0, .width = 180, .height = 60};
    int found = 0;
    int errors = 0;

    for (uint64_t seed = 1; seed <= 512 && !found; seed++) {
        FanoutRunResult base = run_fanout_case(core_area, 1000000, seed);
        if (base.rc != 0) continue;
        if (base.g1_y == base.g2_y || base.g1_y == base.g3_y || base.g2_y == base.g3_y) continue;

        uint32_t low = base.true_d2 > base.buggy_d3 ? base.true_d2 : base.buggy_d3;
        uint32_t high = base.true_d3 < base.buggy_d2 ? base.true_d3 : base.buggy_d2;
        if (high <= low + 20) continue;

        found = 1;
        uint32_t cutoff = low + (high - low) / 2;
        FanoutRunResult r_mixed = run_fanout_case(core_area, cutoff, seed);
        if (r_mixed.rc != 0 || r_mixed.g1_x != base.g1_x || r_mixed.g1_y != base.g1_y ||
            r_mixed.g2_x != base.g2_x || r_mixed.g2_y != base.g2_y ||
            r_mixed.g3_x != base.g3_x || r_mixed.g3_y != base.g3_y) {
            fprintf(stderr, "FAIL multifanout mixed seed=0x%lx: placement shifted or failed (rc=%u)\n",
                    (unsigned long)seed, r_mixed.rc);
            return 1;
        }
        if (r_mixed.g1_diodes != 2 || r_mixed.g1_diodes_at_g1_row != 1 ||
            r_mixed.g1_diodes_at_g2_row != 0 || r_mixed.g1_diodes_at_g3_row != 1) {
            fprintf(stderr, "FAIL multifanout mixed seed=0x%lx cutoff=%u (d2 true=%u buggy=%u, d3 true=%u buggy=%u): "
                            "expected 2 diodes (g1=1, g2=0, g3=1), got total=%u (g1=%u, g2=%u, g3=%u)\n",
                    (unsigned long)seed, cutoff, base.true_d2, base.buggy_d2, base.true_d3, base.buggy_d3,
                    r_mixed.g1_diodes, r_mixed.g1_diodes_at_g1_row, r_mixed.g1_diodes_at_g2_row, r_mixed.g1_diodes_at_g3_row);
            errors++;
        }

        uint32_t min_true = base.true_d2 < base.true_d3 ? base.true_d2 : base.true_d3;
        if (min_true > 0) {
            FanoutRunResult r_both = run_fanout_case(core_area, min_true - 1, seed);
            if (r_both.rc != 0 || r_both.g1_diodes != 3 || r_both.g1_diodes_at_g1_row != 1 ||
                r_both.g1_diodes_at_g2_row != 1 || r_both.g1_diodes_at_g3_row != 1) {
                fprintf(stderr, "FAIL multifanout both seed=0x%lx cutoff=%u: expected 3 diodes (g1=1, g2=1, g3=1), "
                                "got total=%u (g1=%u, g2=%u, g3=%u)\n",
                        (unsigned long)seed, min_true - 1,
                        r_both.g1_diodes, r_both.g1_diodes_at_g1_row, r_both.g1_diodes_at_g2_row, r_both.g1_diodes_at_g3_row);
                errors++;
            }
        }
    }

    if (!found) {
        fprintf(stderr, "FAIL test_multifanout_selectivity: no separating seed found\n");
        errors++;
    }
    return errors;
}

int main(void) {
    char orig_cwd[4096];
    if (!getcwd(orig_cwd, sizeof(orig_cwd))) return 1;
    char tmpdir[] = "/tmp/fl-placer-diode-XXXXXX";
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

    int failures = 0;
    failures += test_chain_geometry(1, 7);
    failures += test_chain_geometry(2, 11);
    failures += test_multifanout_selectivity();

    int chdir_rc = chdir(orig_cwd);
    cleanup_renders_dir(tmpdir);
    if (chdir_rc != 0) failures++;

    if (failures != 0) {
        fprintf(stderr, "FAIL test_placer_diode_distance: %d failing checks\n", failures);
        return 1;
    }
    printf("PASS test_placer_diode_distance\n");
    return 0;
}
