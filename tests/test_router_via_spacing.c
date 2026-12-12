#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../dynmem.h"
#include "../logger.h"
#include "../logic.h"
#include "../techmap.h"
#include "../pdn.h"
#include "../placer.h"
#include "../router.h"

typedef struct ViaRecord {
    int32_t x;
    int32_t y;
    uint8_t via_layer;
    uint8_t net_id;
    uint8_t branch_id;
    uint8_t is_pin;
} ViaRecord;

static void step_pos(uint8_t direction, int32_t *x, int32_t *y, uint8_t *layer) {
    switch(direction) {
        case DIR_NORTH: *y += 1; break;
        case DIR_SOUTH: *y -= 1; break;
        case DIR_EAST:  *x += 1; break;
        case DIR_WEST:  *x -= 1; break;
        case DIR_UP:    *layer += 1; break;
        case DIR_DOWN:  *layer -= 1; break;
        default: break;
    }
}

static int32_t iabs32(int32_t v) {
    return v < 0 ? -v : v;
}

static int32_t chebyshev(int32_t x1, int32_t y1, int32_t x2, int32_t y2) {
    int32_t dx = iabs32(x1 - x2);
    int32_t dy = iabs32(y1 - y2);
    return dx > dy ? dx : dy;
}

static uint8_t is_pin_coord(CellMapping *head, SCL *scl, int32_t x, int32_t y) {
    for(CellMapping *m = head; m; m = m->next_node) {
        Point p = r_effective_output_loc(m, scl);
        if((p.x != 0 || p.y != 0) && m->x + p.x == x && m->y + p.y == y) return 1;
        for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
            p = r_effective_input_loc(m, scl, i);
            if((p.x != 0 || p.y != 0) && m->x + p.x == x && m->y + p.y == y) return 1;
        }
    }
    return 0;
}

static uint32_t collect_vias(CellMapping *head, SCL *scl, ViaRecord *out, uint32_t cap) {
    uint32_t count = 0;
    uint8_t net_id = 0;
    for(CellMapping *drv = head; drv; drv = drv->next_node) {
        if(drv->num_outputs == 0) continue;
        net_id++;
        for(uint16_t oi = 0; oi < drv->num_outputs; oi++) {
            CellMapping *dst = drv->cell_outputs[oi];
            uint8_t in_idx = 0;
            for(; in_idx < CELL_MAX_INPUTS; in_idx++) {
                if(dst->cell_inputs[in_idx] == drv) break;
            }
            if(in_idx == CELL_MAX_INPUTS || dst->routings[in_idx] == NULL) continue;
            Routing *r = dst->routings[in_idx];
            Point inp = r_effective_input_loc(dst, scl, in_idx);
            int32_t x = dst->x + inp.x;
            int32_t y = dst->y + inp.y;
            uint8_t layer = 0;
            for(uint16_t si = 0; si < r->num_steps; si++) {
                RoutingStep s = r->steps[si];
                for(uint16_t k = 0; k < s.len; k++) {
                    if(s.direction == DIR_UP || s.direction == DIR_DOWN) {
                        uint8_t via_layer = (s.direction == DIR_UP) ? layer : (uint8_t)(layer - 1);
                        if(count < cap) {
                            out[count].x = x;
                            out[count].y = y;
                            out[count].via_layer = via_layer;
                            out[count].net_id = net_id;
                            out[count].branch_id = (uint8_t)oi;
                            out[count].is_pin = is_pin_coord(head, scl, x, y);
                            count++;
                        }
                    }
                    step_pos(s.direction, &x, &y, &layer);
                }
            }
        }
    }
    return count;
}

static void free_routings(CellMapping *head) {
    for(CellMapping *m = head; m; m = m->next_node) {
        for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
            if(m->routings[i]) {
                if(m->routings[i]->steps) free_c(m->routings[i]->steps);
                free_c(m->routings[i]);
                m->routings[i] = NULL;
            }
        }
    }
}

static int check_nonpin_via_spacing(const char *label, ViaRecord *vias, uint32_t count, uint8_t min_via_spacing) {
    int violations = 0;
    for(uint32_t i = 0; i < count; i++) {
        for(uint32_t j = i + 1; j < count; j++) {
            if(vias[i].via_layer != vias[j].via_layer) continue;
            if(vias[i].x == vias[j].x && vias[i].y == vias[j].y) continue;
            if(vias[i].is_pin && vias[j].is_pin) continue;
            uint8_t later_is_pin = (vias[j].net_id > vias[i].net_id ||
                (vias[j].net_id == vias[i].net_id && vias[j].branch_id > vias[i].branch_id))
                ? vias[j].is_pin : vias[i].is_pin;
            if(later_is_pin) continue;
            int32_t d = chebyshev(vias[i].x, vias[i].y, vias[j].x, vias[j].y);
            if(d <= (int32_t)min_via_spacing) {
                fprintf(stderr, "FAIL [%s]: via%u at (%d,%d) net=%u pin=%u too close (dist=%d <= %u) to via%u at (%d,%d) net=%u pin=%u\n",
                    label, vias[i].via_layer + 2, vias[i].x, vias[i].y, vias[i].net_id, vias[i].is_pin,
                    d, min_via_spacing,
                    vias[j].via_layer + 2, vias[j].x, vias[j].y, vias[j].net_id, vias[j].is_pin);
                violations++;
            }
        }
    }
    return violations;
}

static void init_cell(StandardCell *c, const char *name, uint8_t width) {
    memset(c, 0, sizeof(*c));
    c->name = (char *)name;
    c->widths[0] = width;
}

static void link_nodes(CellMapping **nodes, uint32_t n) {
    for(uint32_t i = 0; i < n; i++) {
        nodes[i]->prev_node = (i > 0) ? nodes[i - 1] : NULL;
        nodes[i]->next_node = (i + 1 < n) ? nodes[i + 1] : NULL;
    }
}

static int test_committed_obs_via_symmetric(uint8_t net2_on_left, uint8_t min_via_spacing) {
    char label[64];
    snprintf(label, sizeof(label), "committed_obs_via_%s_s%u", net2_on_left ? "plus" : "minus", min_via_spacing);
    SCL scl;
    memset(&scl, 0, sizeof(scl));
    scl.cell_width = 1;
    scl.cell_height = 7;

    StandardCell src_c, dst_c, guard_c, wall_c;
    init_cell(&src_c, "SRC", 1);
    init_cell(&dst_c, "DST", 1);
    init_cell(&guard_c, "GRD", 1);
    init_cell(&wall_c, "WALL", 3);

    src_c.output_locs[0] = (Point){0, 4};
    dst_c.input_locs[0][0] = (Point){0, 2};
    guard_c.input_locs[0][0] = (Point){0, 5};
    wall_c.m2blockage[0] = 1;
    wall_c.m2blockage_width[0] = 2;

    CellMapping s1, d1, g1, s2, d2, g2, walls_l[4], walls_r[4];
    memset(&s1, 0, sizeof(s1));
    memset(&d1, 0, sizeof(d1));
    memset(&g1, 0, sizeof(g1));
    memset(&s2, 0, sizeof(s2));
    memset(&d2, 0, sizeof(d2));
    memset(&g2, 0, sizeof(g2));
    memset(walls_l, 0, sizeof(walls_l));
    memset(walls_r, 0, sizeof(walls_r));

    uint32_t s1_x = net2_on_left ? 10 : 9;
    uint32_t d1_x = net2_on_left ? 17 : 2;
    uint32_t s2_x = net2_on_left ? 9 : 10;
    uint32_t d2_x = net2_on_left ? 2 : 17;

    CellMapping *s1_outs[1] = {&d1};
    CellMapping *s2_outs[1] = {&d2};

    s1.cell = &src_c; s1.x = s1_x; s1.y = 2; s1.wire_len = 1; s1.num_outputs = 1; s1.cell_outputs = s1_outs;
    d1.cell = &dst_c; d1.x = d1_x; d1.y = 2; d1.wire_len = 50; d1.cell_inputs[0] = &s1;
    g1.cell = &guard_c; g1.x = s1_x; g1.y = 2; g1.wire_len = 50;

    s2.cell = &src_c; s2.x = s2_x; s2.y = 2; s2.wire_len = 10; s2.num_outputs = 1; s2.cell_outputs = s2_outs;
    d2.cell = &dst_c; d2.x = d2_x; d2.y = 2; d2.wire_len = 50; d2.cell_inputs[0] = &s2;
    g2.cell = &guard_c; g2.x = s2_x; g2.y = 2; g2.wire_len = 50;

    for(uint32_t r = 0; r < 4; r++) {
        walls_l[r].cell = &wall_c; walls_l[r].x = 4;  walls_l[r].y = r; walls_l[r].wire_len = 50;
        walls_r[r].cell = &wall_c; walls_r[r].x = 12; walls_r[r].y = r; walls_r[r].wire_len = 50;
    }

    CellMapping *nodes[14] = {
        &s1, &d1, &g1, &s2, &d2, &g2,
        &walls_l[0], &walls_l[1], &walls_l[2], &walls_l[3],
        &walls_r[0], &walls_r[1], &walls_r[2], &walls_r[3]
    };
    link_nodes(nodes, 14);

    PDN pdn = {.stripes = NULL, .num_stripes = 0};
    Rect core_area = {.x = 0, .y = 0, .width = 22, .height = 4};
    uint8_t rc = route(nodes[0], &scl, core_area, 3, 35, 18, 0, 30, min_via_spacing, 0, &pdn);
    if(rc != 0) {
        fprintf(stderr, "FAIL [%s]: route() failed with rc=%u\n", label, rc);
        free_routings(nodes[0]);
        return 1;
    }

    ViaRecord vias[64];
    uint32_t n_vias = collect_vias(nodes[0], &scl, vias, 64);
    uint32_t nonpin_net1 = 0, nonpin_net2 = 0;
    for(uint32_t i = 0; i < n_vias; i++) {
        if(!vias[i].is_pin && vias[i].net_id == 1) nonpin_net1++;
        if(!vias[i].is_pin && vias[i].net_id == 2) nonpin_net2++;
    }
    int fail = 0;
    if(nonpin_net1 == 0 || nonpin_net2 == 0) {
        fprintf(stderr, "FAIL [%s]: expected non-pin vias on both nets (got net1=%u net2=%u)\n", label, nonpin_net1, nonpin_net2);
        fail = 1;
    }
    if(check_nonpin_via_spacing(label, vias, n_vias, min_via_spacing) != 0) fail = 1;

    free_routings(nodes[0]);
    return fail;
}

static int test_committed_obs_source_via(void) {
    const char *label = "committed_obs_source_via";
    SCL scl;
    memset(&scl, 0, sizeof(scl));
    scl.cell_width = 1;
    scl.cell_height = 7;

    StandardCell src_c, dst_c1, dst_c2, wall_c, sep_c;
    init_cell(&src_c, "SRC", 1);
    init_cell(&dst_c1, "DST1", 1);
    init_cell(&dst_c2, "DST2", 1);
    init_cell(&wall_c, "WALL", 3);
    init_cell(&sep_c, "SEP", 2);

    src_c.output_locs[0] = (Point){0, 1};
    dst_c1.input_locs[0][0] = (Point){0, 5};
    dst_c2.input_locs[0][0] = (Point){1, 0};
    wall_c.m2blockage[0] = 1;
    wall_c.m2blockage_width[0] = 2;
    sep_c.m2blockage[0] = 1;
    sep_c.m2blockage_width[0] = 1;

    CellMapping s1, d1, d2, walls[4], seps[4];
    memset(&s1, 0, sizeof(s1));
    memset(&d1, 0, sizeof(d1));
    memset(&d2, 0, sizeof(d2));
    memset(walls, 0, sizeof(walls));
    memset(seps, 0, sizeof(seps));

    CellMapping *s1_outs[2] = {&d1, &d2};
    s1.cell = &src_c;  s1.x = 4;  s1.y = 2; s1.wire_len = 1;  s1.num_outputs = 2; s1.cell_outputs = s1_outs;
    d1.cell = &dst_c1; d1.x = 13; d1.y = 2; d1.wire_len = 50; d1.cell_inputs[0] = &s1;
    d2.cell = &dst_c2; d2.x = 14; d2.y = 1; d2.wire_len = 50; d2.cell_inputs[0] = &s1;

    for(uint32_t r = 0; r < 4; r++) {
        walls[r].cell = &wall_c; walls[r].x = 7;  walls[r].y = r; walls[r].wire_len = 50;
        seps[r].cell  = &sep_c;  seps[r].x  = 13; seps[r].y  = r; seps[r].wire_len  = 50;
    }

    CellMapping *nodes[11] = {
        &s1, &d1, &d2,
        &walls[0], &walls[1], &walls[2], &walls[3],
        &seps[0], &seps[1], &seps[2], &seps[3]
    };
    link_nodes(nodes, 11);

    PDN pdn = {.stripes = NULL, .num_stripes = 0};
    Rect core_area = {.x = 0, .y = 0, .width = 22, .height = 4};
    uint8_t rc = route(nodes[0], &scl, core_area, 3, 100, 18, 0, 30, 2, 0, &pdn);
    if(rc != 0) {
        fprintf(stderr, "FAIL [%s]: route() failed with rc=%u\n", label, rc);
        free_routings(nodes[0]);
        return 1;
    }

    ViaRecord vias[64];
    uint32_t n_vias = collect_vias(nodes[0], &scl, vias, 64);
    uint32_t nonpin = 0;
    for(uint32_t i = 0; i < n_vias; i++) {
        if(!vias[i].is_pin) nonpin++;
    }
    int fail = 0;
    if(nonpin < 2) {
        fprintf(stderr, "FAIL [%s]: expected at least 2 non-pin vias, got %u\n", label, nonpin);
        fail = 1;
    }
    if(check_nonpin_via_spacing(label, vias, n_vias, 2) != 0) fail = 1;
    free_routings(nodes[0]);
    return fail;
}

static int test_left_edge_wraparound(void) {
    const char *label = "left_edge_wraparound";
    SCL scl;
    memset(&scl, 0, sizeof(scl));
    scl.cell_width = 1;
    scl.cell_height = 7;

    StandardCell src_c1, src_c2, dst_c1, dst_c2, guard_c1, guard_c2, wall_c;
    init_cell(&src_c1, "SRC1", 1);
    init_cell(&src_c2, "SRC2", 1);
    init_cell(&dst_c1, "DST1", 1);
    init_cell(&dst_c2, "DST2", 1);
    init_cell(&guard_c1, "GRD1", 1);
    init_cell(&guard_c2, "GRD2", 1);
    init_cell(&wall_c, "WALL", 3);

    src_c1.output_locs[0] = (Point){0, 1};
    guard_c1.input_locs[0][0] = (Point){0, 2};
    dst_c1.input_locs[0][0] = (Point){0, 1};

    src_c2.output_locs[0] = (Point){0, 5};
    guard_c2.input_locs[0][0] = (Point){0, 6};
    dst_c2.input_locs[0][0] = (Point){0, 3};

    wall_c.m2blockage[0] = 1;
    wall_c.m2blockage_width[0] = 2;

    CellMapping s1, d1, g1, s2, d2, g2, walls[4];
    memset(&s1, 0, sizeof(s1));
    memset(&d1, 0, sizeof(d1));
    memset(&g1, 0, sizeof(g1));
    memset(&s2, 0, sizeof(s2));
    memset(&d2, 0, sizeof(d2));
    memset(&g2, 0, sizeof(g2));
    memset(walls, 0, sizeof(walls));

    CellMapping *s1_outs[1] = {&d1};
    CellMapping *s2_outs[1] = {&d2};

    s1.cell = &src_c1; s1.x = 1; s1.y = 1; s1.wire_len = 1; s1.num_outputs = 1; s1.cell_outputs = s1_outs;
    d1.cell = &dst_c1; d1.x = 8; d1.y = 2; d1.wire_len = 50; d1.cell_inputs[0] = &s1;
    g1.cell = &guard_c1; g1.x = 1; g1.y = 1; g1.wire_len = 50;

    s2.cell = &src_c2; s2.x = 0; s2.y = 2; s2.wire_len = 10; s2.num_outputs = 1; s2.cell_outputs = s2_outs;
    d2.cell = &dst_c2; d2.x = 8; d2.y = 2; d2.wire_len = 50; d2.cell_inputs[0] = &s2;
    g2.cell = &guard_c2; g2.x = 0; g2.y = 2; g2.wire_len = 50;

    for(uint32_t r = 0; r < 4; r++) {
        walls[r].cell = &wall_c;
        walls[r].x = 2;
        walls[r].y = r;
        walls[r].wire_len = 50;
    }

    CellMapping *nodes[10] = {&s1, &d1, &g1, &s2, &d2, &g2, &walls[0], &walls[1], &walls[2], &walls[3]};
    link_nodes(nodes, 10);

    PDN pdn = {.stripes = NULL, .num_stripes = 0};
    Rect core_area = {.x = 0, .y = 0, .width = 14, .height = 4};
    uint8_t rc = route(nodes[0], &scl, core_area, 3, 35, 18, 0, 30, 2, 0, &pdn);
    if(rc != 0) {
        fprintf(stderr, "FAIL [%s]: route() failed with rc=%u\n", label, rc);
        free_routings(nodes[0]);
        return 1;
    }

    ViaRecord vias[64];
    uint32_t n_vias = collect_vias(nodes[0], &scl, vias, 64);
    uint32_t nonpin_net1 = 0, nonpin_net2 = 0;
    for(uint32_t i = 0; i < n_vias; i++) {
        if(!vias[i].is_pin && vias[i].net_id == 1) nonpin_net1++;
        if(!vias[i].is_pin && vias[i].net_id == 2) nonpin_net2++;
    }
    int fail = 0;
    if(nonpin_net1 == 0 || nonpin_net2 == 0) {
        fprintf(stderr, "FAIL [%s]: expected non-pin vias on both nets (got net1=%u net2=%u)\n", label, nonpin_net1, nonpin_net2);
        fail = 1;
    }
    if(check_nonpin_via_spacing(label, vias, n_vias, 2) != 0) fail = 1;

    free_routings(nodes[0]);
    return fail;
}

static int test_bottom_edge_wraparound(void) {
    const char *label = "bottom_edge_wraparound";
    SCL scl;
    memset(&scl, 0, sizeof(scl));
    scl.cell_width = 1;
    scl.cell_height = 7;

    StandardCell src_c, dst_c, guard_c, wall_c;
    init_cell(&src_c, "SRC", 1);
    init_cell(&dst_c, "DST", 1);
    init_cell(&guard_c, "GRD", 1);
    init_cell(&wall_c, "WALL", 3);

    src_c.output_locs[0] = (Point){0, 2};
    dst_c.input_locs[0][0] = (Point){1, 0};
    guard_c.input_locs[0][0] = (Point){0, 3};
    wall_c.m2blockage[0] = 1;
    wall_c.m2blockage_width[0] = 2;

    CellMapping s1, d1, g1, s2, d2, g2, walls_l[4], walls_r[4];
    memset(&s1, 0, sizeof(s1));
    memset(&d1, 0, sizeof(d1));
    memset(&g1, 0, sizeof(g1));
    memset(&s2, 0, sizeof(s2));
    memset(&d2, 0, sizeof(d2));
    memset(&g2, 0, sizeof(g2));
    memset(walls_l, 0, sizeof(walls_l));
    memset(walls_r, 0, sizeof(walls_r));

    CellMapping *s1_outs[1] = {&d1};
    CellMapping *s2_outs[1] = {&d2};

    s1.cell = &src_c; s1.x = 10; s1.y = 0; s1.wire_len = 1; s1.num_outputs = 1; s1.cell_outputs = s1_outs;
    d1.cell = &dst_c; d1.x = 16; d1.y = 0; d1.wire_len = 50; d1.cell_inputs[0] = &s1;
    g1.cell = &guard_c; g1.x = 10; g1.y = 0; g1.wire_len = 50;

    s2.cell = &src_c; s2.x = 9; s2.y = 0; s2.wire_len = 10; s2.num_outputs = 1; s2.cell_outputs = s2_outs;
    d2.cell = &dst_c; d2.x = 1; d2.y = 0; d2.wire_len = 50; d2.cell_inputs[0] = &s2;
    g2.cell = &guard_c; g2.x = 9; g2.y = 0; g2.wire_len = 50;

    for(uint32_t r = 0; r < 4; r++) {
        walls_l[r].cell = &wall_c; walls_l[r].x = 4;  walls_l[r].y = r; walls_l[r].wire_len = 50;
        walls_r[r].cell = &wall_c; walls_r[r].x = 12; walls_r[r].y = r; walls_r[r].wire_len = 50;
    }

    CellMapping *nodes[14] = {
        &s1, &d1, &g1, &s2, &d2, &g2,
        &walls_l[0], &walls_l[1], &walls_l[2], &walls_l[3],
        &walls_r[0], &walls_r[1], &walls_r[2], &walls_r[3]
    };
    link_nodes(nodes, 14);

    PDN pdn = {.stripes = NULL, .num_stripes = 0};
    Rect core_area = {.x = 0, .y = 0, .width = 22, .height = 4};
    uint8_t rc = route(nodes[0], &scl, core_area, 3, 35, 18, 0, 30, 1, 0, &pdn);
    if(rc != 0) {
        fprintf(stderr, "FAIL [%s]: route() failed with rc=%u\n", label, rc);
        free_routings(nodes[0]);
        return 1;
    }

    ViaRecord vias[64];
    uint32_t n_vias = collect_vias(nodes[0], &scl, vias, 64);
    uint32_t nonpin_net1 = 0, nonpin_net2 = 0;
    for(uint32_t i = 0; i < n_vias; i++) {
        if(!vias[i].is_pin && vias[i].net_id == 1) nonpin_net1++;
        if(!vias[i].is_pin && vias[i].net_id == 2) nonpin_net2++;
    }
    int fail = 0;
    if(nonpin_net1 == 0 || nonpin_net2 == 0) {
        fprintf(stderr, "FAIL [%s]: expected non-pin vias on both nets (got net1=%u net2=%u)\n", label, nonpin_net1, nonpin_net2);
        fail = 1;
    }
    if(check_nonpin_via_spacing(label, vias, n_vias, 1) != 0) fail = 1;

    free_routings(nodes[0]);
    return fail;
}

static int test_metal1_pin_and_target_pin_not_blocking(void) {
    const char *label = "metal1_pin_and_target_pin_not_blocking";
    SCL scl;
    memset(&scl, 0, sizeof(scl));
    scl.cell_width = 1;
    scl.cell_height = 7;

    StandardCell src_c, dst_c, pin_c, guard_c, wall_l_c, wall_r_c, wall_d_c;
    init_cell(&src_c, "SRC", 1);
    init_cell(&dst_c, "DST", 1);
    init_cell(&pin_c, "PIN", 1);
    init_cell(&guard_c, "GRD", 1);
    init_cell(&wall_l_c, "WL", 5);
    init_cell(&wall_r_c, "WR", 5);
    init_cell(&wall_d_c, "WD", 5);

    src_c.output_locs[0] = (Point){0, 3};
    dst_c.input_locs[0][0] = (Point){0, 3};
    pin_c.input_locs[0][0] = (Point){0, 1};
    guard_c.input_locs[0][0] = (Point){0, 4};
    wall_l_c.m2blockage[0] = 1;
    wall_l_c.m2blockage_width[0] = 4;
    wall_r_c.m2blockage[0] = 1;
    wall_r_c.m2blockage_width[0] = 4;
    wall_d_c.m2blockage[0] = 1;
    wall_d_c.m2blockage_width[0] = 4;

    CellMapping s1, d1, p_left, s2, d2, g_s1;
    CellMapping wl[4], wr[4], wd[4];
    memset(&s1, 0, sizeof(s1));
    memset(&d1, 0, sizeof(d1));
    memset(&p_left, 0, sizeof(p_left));
    memset(&s2, 0, sizeof(s2));
    memset(&d2, 0, sizeof(d2));
    memset(&g_s1, 0, sizeof(g_s1));
    memset(wl, 0, sizeof(wl));
    memset(wr, 0, sizeof(wr));
    memset(wd, 0, sizeof(wd));

    CellMapping *s1_outs[1] = {&d1};
    CellMapping *s2_outs[1] = {&d2};

    s1.cell = &src_c; s1.x = 6; s1.y = 2; s1.wire_len = 1; s1.num_outputs = 1; s1.cell_outputs = s1_outs;
    d1.cell = &dst_c; d1.x = 14; d1.y = 2; d1.wire_len = 50; d1.cell_inputs[0] = &s1;
    g_s1.cell = &guard_c; g_s1.x = 6; g_s1.y = 2; g_s1.wire_len = 50;
    p_left.cell = &pin_c; p_left.x = 5; p_left.y = 2; p_left.wire_len = 50;

    s2.cell = &src_c; s2.x = 1; s2.y = 2; s2.wire_len = 20; s2.num_outputs = 1; s2.cell_outputs = s2_outs;
    d2.cell = &dst_c; d2.x = 15; d2.y = 2; d2.wire_len = 50; d2.cell_inputs[0] = &s2;

    for(uint32_t r = 0; r < 4; r++) {
        wl[r].cell = &wall_l_c; wl[r].x = 1;  wl[r].y = r; wl[r].wire_len = 50;
        wr[r].cell = &wall_r_c; wr[r].x = 6;  wr[r].y = r; wr[r].wire_len = 50;
        wd[r].cell = &wall_d_c; wd[r].x = 12; wd[r].y = r; wd[r].wire_len = 50;
    }

    CellMapping *nodes[18] = {
        &s1, &d1, &g_s1, &p_left, &s2, &d2,
        &wl[0], &wl[1], &wl[2], &wl[3],
        &wr[0], &wr[1], &wr[2], &wr[3],
        &wd[0], &wd[1], &wd[2], &wd[3]
    };
    link_nodes(nodes, 18);

    PDN pdn = {.stripes = NULL, .num_stripes = 0};
    Rect core_area = {.x = 0, .y = 0, .width = 20, .height = 4};
    uint8_t rc = route(nodes[0], &scl, core_area, 3, 35, 18, 0, 30, 1, 0, &pdn);
    int fail = 0;
    if(rc != 0 || d1.routings[0] == NULL || d2.routings[0] == NULL) {
        fprintf(stderr, "FAIL [%s]: expected both nets to route cleanly past metal1 pins and onto target pin (rc=%u)\n", label, rc);
        fail = 1;
    } else {
        ViaRecord vias[64];
        uint32_t n_vias = collect_vias(nodes[0], &scl, vias, 64);
        uint8_t got_between_m1_pins = 0;
        uint8_t got_d1_pin_via = 0;
        uint8_t got_d2_pin_via = 0;
        for(uint32_t i = 0; i < n_vias; i++) {
            if(vias[i].net_id == 1 && !vias[i].is_pin && vias[i].x == 6 && vias[i].y == 15) got_between_m1_pins = 1;
            if(vias[i].net_id == 1 && vias[i].is_pin && vias[i].x == 14 && vias[i].y == 17) got_d1_pin_via = 1;
            if(vias[i].net_id == 2 && vias[i].is_pin && vias[i].x == 15 && vias[i].y == 17) got_d2_pin_via = 1;
        }
        if(!got_between_m1_pins || !got_d1_pin_via || !got_d2_pin_via) {
            fprintf(stderr, "FAIL [%s]: expected via at (6,15) between m1 pins (%u) and adjacent target pin vias (14,17)/(15,17) (%u/%u)\n",
                    label, got_between_m1_pins, got_d1_pin_via, got_d2_pin_via);
            fail = 1;
        }
    }
    free_routings(nodes[0]);
    return fail;
}

static int test_cross_via_layer_search_not_blocking(void) {
    const char *label = "cross_via_layer_search_not_blocking";
    SCL scl;
    memset(&scl, 0, sizeof(scl));
    scl.cell_width = 1;
    scl.cell_height = 7;

    StandardCell s_horiz_a, d_horiz_a, s_horiz_b, d_horiz_b;
    StandardCell s_vert, d_vert;
    StandardCell s_trap_c, d_trap_c, wall_c;

    init_cell(&s_horiz_a, "SHA", 1); s_horiz_a.output_locs[0] = (Point){1, 6};
    init_cell(&d_horiz_a, "DHA", 1); d_horiz_a.input_locs[0][0] = (Point){1, 6};
    init_cell(&s_horiz_b, "SHB", 1); s_horiz_b.output_locs[0] = (Point){1, 0};
    init_cell(&d_horiz_b, "DHB", 1); d_horiz_b.input_locs[0][0] = (Point){1, 0};
    init_cell(&s_vert, "SV", 1);     s_vert.output_locs[0] = (Point){0, 1};
    init_cell(&d_vert, "DV", 1);     d_vert.input_locs[0][0] = (Point){0, 5};
    init_cell(&s_trap_c, "STR", 1);  s_trap_c.output_locs[0] = (Point){0, 3};
    init_cell(&d_trap_c, "DTR", 1);  d_trap_c.input_locs[0][0] = (Point){0, 3};
    init_cell(&wall_c, "WALL", 6);   wall_c.m2blockage[0] = 1; wall_c.m2blockage_width[0] = 5;

    CellMapping ha_s, ha_d, hb_s, hb_d, vl_s, vl_d, vr_s, vr_d, tr_s, tr_d, walls[4];
    memset(&ha_s, 0, sizeof(ha_s)); memset(&ha_d, 0, sizeof(ha_d));
    memset(&hb_s, 0, sizeof(hb_s)); memset(&hb_d, 0, sizeof(hb_d));
    memset(&vl_s, 0, sizeof(vl_s)); memset(&vl_d, 0, sizeof(vl_d));
    memset(&vr_s, 0, sizeof(vr_s)); memset(&vr_d, 0, sizeof(vr_d));
    memset(&tr_s, 0, sizeof(tr_s)); memset(&tr_d, 0, sizeof(tr_d));
    memset(walls, 0, sizeof(walls));

    CellMapping *ha_o[1] = {&ha_d};
    CellMapping *hb_o[1] = {&hb_d};
    CellMapping *vl_o[1] = {&vl_d};
    CellMapping *vr_o[1] = {&vr_d};
    CellMapping *tr_o[1] = {&tr_d};

    ha_s.cell = &s_horiz_a; ha_s.x = 5;  ha_s.y = 3; ha_s.wire_len = 1;  ha_s.num_outputs = 1; ha_s.cell_outputs = ha_o;
    ha_d.cell = &d_horiz_a; ha_d.x = 13; ha_d.y = 3; ha_d.wire_len = 50; ha_d.cell_inputs[0] = &ha_s;

    hb_s.cell = &s_horiz_b; hb_s.x = 5;  hb_s.y = 1; hb_s.wire_len = 2;  hb_s.num_outputs = 1; hb_s.cell_outputs = hb_o;
    hb_d.cell = &d_horiz_b; hb_d.x = 13; hb_d.y = 1; hb_d.wire_len = 50; hb_d.cell_inputs[0] = &hb_s;

    vl_s.cell = &s_vert;    vl_s.x = 9;  vl_s.y = 2; vl_s.wire_len = 3;  vl_s.num_outputs = 1; vl_s.cell_outputs = vl_o;
    vl_d.cell = &d_vert;    vl_d.x = 9;  vl_d.y = 2; vl_d.wire_len = 50; vl_d.cell_inputs[0] = &vl_s;

    vr_s.cell = &s_vert;    vr_s.x = 11; vr_s.y = 2; vr_s.wire_len = 4;  vr_s.num_outputs = 1; vr_s.cell_outputs = vr_o;
    vr_d.cell = &d_vert;    vr_d.x = 11; vr_d.y = 2; vr_d.wire_len = 50; vr_d.cell_inputs[0] = &vr_s;

    tr_s.cell = &s_trap_c;  tr_s.x = 10; tr_s.y = 2; tr_s.wire_len = 20; tr_s.num_outputs = 1; tr_s.cell_outputs = tr_o;
    tr_d.cell = &d_trap_c;  tr_d.x = 18; tr_d.y = 2; tr_d.wire_len = 50; tr_d.cell_inputs[0] = &tr_s;

    for(uint32_t r = 0; r < 4; r++) {
        walls[r].cell = &wall_c; walls[r].x = 7; walls[r].y = r; walls[r].wire_len = 50;
    }

    CellMapping *nodes[14] = {
        &ha_s, &ha_d, &hb_s, &hb_d, &vl_s, &vl_d, &vr_s, &vr_d, &tr_s, &tr_d,
        &walls[0], &walls[1], &walls[2], &walls[3]
    };
    link_nodes(nodes, 14);

    PDN pdn = {.stripes = NULL, .num_stripes = 0};
    Rect core_area = {.x = 0, .y = 0, .width = 22, .height = 4};
    uint8_t rc = route(nodes[0], &scl, core_area, 3, 35, 18, 0, 30, 2, 0, &pdn);
    int fail = 0;
    if(rc != 0 || tr_d.routings[0] == NULL) {
        fprintf(stderr, "FAIL [%s]: trapped net failed to stack via3 over search via2 (rc=%u)\n", label, rc);
        fail = 1;
    }
    free_routings(nodes[0]);
    return fail;
}

int main(void) {
    int fails = 0;
    fails += test_committed_obs_via_symmetric(1, 1);
    fails += test_committed_obs_via_symmetric(0, 1);
    fails += test_committed_obs_via_symmetric(1, 2);
    fails += test_committed_obs_source_via();
    fails += test_left_edge_wraparound();
    fails += test_bottom_edge_wraparound();
    fails += test_metal1_pin_and_target_pin_not_blocking();
    fails += test_cross_via_layer_search_not_blocking();
    if(fails) {
        fprintf(stderr, "test_router_via_spacing: %d case(s) failed\n", fails);
        return 1;
    }
    printf("PASS: test_router_via_spacing\n");
    return 0;
}
