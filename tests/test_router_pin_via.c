#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../logger.h"
#include "../dynmem.h"
#include "../logic.h"
#include "../techmap.h"
#include "../utils.h"
#include "../stdbridge.h"
#include "../pdn.h"
#include "../placer.h"
#include "../router.h"

#define MAX_CAPTURE_LAYERS 4

static RoutingGrid* tracked_layers = NULL;
static uint8_t tracked_num_layers = 0;
static GridCell* captured_grids[MAX_CAPTURE_LAYERS];
static uint32_t captured_widths[MAX_CAPTURE_LAYERS];
static uint32_t captured_heights[MAX_CAPTURE_LAYERS];

void* malloc_c(uint32_t size) {
    void* ptr = malloc(size);
    if(tracked_num_layers > 0 && tracked_layers == NULL && size == sizeof(RoutingGrid) * tracked_num_layers) {
        tracked_layers = (RoutingGrid*)ptr;
    }
    return ptr;
}

void free_c(const void* ptr) {
    if(tracked_layers != NULL) {
        for(uint8_t i = 0; i < tracked_num_layers; i++) {
            if(ptr == tracked_layers[i].grid && captured_grids[i] == NULL) {
                uint32_t bytes = sizeof(GridCell) * tracked_layers[i].total_cells;
                captured_grids[i] = (GridCell*)malloc(bytes);
                memcpy(captured_grids[i], tracked_layers[i].grid, bytes);
                captured_widths[i] = tracked_layers[i].width;
                captured_heights[i] = tracked_layers[i].height;
                break;
            }
        }
        if(ptr == tracked_layers) {
            tracked_layers = NULL;
        }
    }
    free((void*)ptr);
}

void dynmem_stat(void) {}

static void capture_begin(uint8_t num_layers) {
    for(uint8_t i = 0; i < MAX_CAPTURE_LAYERS; i++) {
        free(captured_grids[i]);
        captured_grids[i] = NULL;
        captured_widths[i] = 0;
        captured_heights[i] = 0;
    }
    tracked_layers = NULL;
    tracked_num_layers = num_layers;
}

static void capture_end(void) {
    tracked_num_layers = 0;
    tracked_layers = NULL;
    for(uint8_t i = 0; i < MAX_CAPTURE_LAYERS; i++) {
        free(captured_grids[i]);
        captured_grids[i] = NULL;
    }
}

static GridCell captured_cell(uint8_t layer, uint32_t x, uint32_t y) {
    return captured_grids[layer][y * captured_widths[layer] + x];
}

static void init_scl(SCL* scl) {
    memset(scl, 0, sizeof(*scl));
    scl->cell_width = 1;
    scl->cell_height = 7;
}

static void init_cell(StandardCell* sc, const char* name, uint8_t width, Point out_loc, Point in_loc, uint8_t m2blk, uint8_t m2blk_w) {
    memset(sc, 0, sizeof(*sc));
    sc->name = (char*)name;
    sc->widths[0] = width;
    sc->output_locs[0] = out_loc;
    sc->input_locs[0][0] = in_loc;
    sc->m2blockage[0] = m2blk;
    sc->m2blockage_width[0] = m2blk_w;
    sc->num_inputs = (in_loc.x != 0 || in_loc.y != 0) ? 1 : 0;
}

static void init_mapping(CellMapping* m, StandardCell* sc, uint32_t x, uint32_t y, uint32_t wire_len) {
    memset(m, 0, sizeof(*m));
    m->cell = sc;
    m->x = x;
    m->y = y;
    m->wire_len = wire_len;
}

static void link_mappings(CellMapping** list, int count) {
    for(int i = 0; i < count; i++) {
        list[i]->prev_node = (i > 0) ? list[i - 1] : NULL;
        list[i]->next_node = (i + 1 < count) ? list[i + 1] : NULL;
    }
}

static void free_routings(CellMapping** list, int count) {
    for(int i = 0; i < count; i++) {
        for(uint8_t j = 0; j < CELL_MAX_INPUTS; j++) {
            if(list[i]->routings[j]) {
                free(list[i]->routings[j]->steps);
                free(list[i]->routings[j]);
                list[i]->routings[j] = NULL;
            }
        }
    }
}

static void step_apply(uint8_t dir, int32_t* x, int32_t* y, int32_t* layer) {
    switch(dir) {
        case DIR_NORTH: (*y)++; break;
        case DIR_SOUTH: (*y)--; break;
        case DIR_EAST:  (*x)++; break;
        case DIR_WEST:  (*x)--; break;
        case DIR_UP:    (*layer)++; break;
        case DIR_DOWN:  (*layer)--; break;
        default: break;
    }
}

static int route_visits_xy(const Routing* r, int32_t start_x, int32_t start_y, int32_t target_x, int32_t target_y, int32_t target_layer) {
    int32_t x = start_x;
    int32_t y = start_y;
    int32_t layer = 0;
    for(uint16_t i = 0; i < r->num_steps; i++) {
        for(uint16_t j = 0; j < r->steps[i].len; j++) {
            step_apply(r->steps[i].direction, &x, &y, &layer);
            if(x == target_x && y == target_y && (target_layer < 0 || layer == target_layer)) {
                return 1;
            }
        }
    }
    return 0;
}

static int test_via_down_onto_source_pin(void) {
    SCL scl;
    init_scl(&scl);

    StandardCell sc_dummy, sc_src, sc_dst;
    init_cell(&sc_dummy, "DUMMY", 1, (Point){0, 0}, (Point){0, 0}, 0, 0);
    init_cell(&sc_src, "SRC", 3, (Point){1, 3}, (Point){0, 0}, 0x80, 3);
    init_cell(&sc_dst, "DST", 3, (Point){0, 0}, (Point){1, 3}, 0, 0);

    CellMapping m_dummy, m_src, m_dst;
    init_mapping(&m_dummy, &sc_dummy, 0, 0, 0);
    init_mapping(&m_src, &sc_src, 4, 1, 10);
    init_mapping(&m_dst, &sc_dst, 10, 1, 100);

    CellMapping* src_outs[1] = { &m_dst };
    m_src.cell_outputs = src_outs;
    m_src.num_outputs = 1;
    m_dst.cell_inputs[0] = &m_src;

    CellMapping* list[3] = { &m_dummy, &m_src, &m_dst };
    link_mappings(list, 3);

    PDN pdn = { .num_stripes = 0, .stripes = NULL };
    Rect core = { .x = 0, .y = 0, .width = 20, .height = 3 };

    capture_begin(3);
    uint8_t rc = route(list[0], &scl, core, 3, 35, 18, 200, 30, 1, 0, &pdn);
    if(rc != 0 || m_dst.routings[0] == NULL) {
        fprintf(stderr, "FAIL test_via_down_onto_source_pin: route failed (rc=%u)\n", rc);
        capture_end();
        free_routings(list, 3);
        return 1;
    }

    Routing* r = m_dst.routings[0];
    if(r->steps[r->num_steps - 1].direction != DIR_DOWN) {
        fprintf(stderr, "FAIL test_via_down_onto_source_pin: expected final step DIR_DOWN, got %u\n",
                r->steps[r->num_steps - 1].direction);
        capture_end();
        free_routings(list, 3);
        return 1;
    }

    GridCell c0 = captured_cell(0, 5, 10);
    GridCell c1 = captured_cell(1, 5, 10);
    int fail = 0;
    if(c0.direction != DIR_SPCL || c0.cost != OBS_PIN) {
        fprintf(stderr, "FAIL test_via_down_onto_source_pin: layer 0 pin=(dir=%u,cost=%u), expected OBS_PIN(%u)\n",
                c0.direction, c0.cost, OBS_PIN);
        fail = 1;
    }
    if(c1.direction != DIR_SPCL || c1.cost != OBS_VIA) {
        fprintf(stderr, "FAIL test_via_down_onto_source_pin: layer 1 above pin=(dir=%u,cost=%u), expected OBS_VIA(%u)\n",
                c1.direction, c1.cost, OBS_VIA);
        fail = 1;
    }

    capture_end();
    free_routings(list, 3);
    if(!fail) printf("PASS test_via_down_onto_source_pin\n");
    return fail;
}

static int test_via_up_from_target_pin_preserves_pin_and_guards_later_net(void) {
    SCL scl;
    init_scl(&scl);

    StandardCell sc_dummy, sc_s1, sc_t1, sc_s2, sc_t2;
    init_cell(&sc_dummy, "DUMMY", 1, (Point){0, 0}, (Point){0, 0}, 0, 0);
    init_cell(&sc_s1, "S1", 3, (Point){1, 3}, (Point){0, 0}, 0, 0);
    init_cell(&sc_t1, "T1", 5, (Point){0, 0}, (Point){1, 3}, 0x80, 5);
    init_cell(&sc_s2, "S2", 3, (Point){1, 5}, (Point){0, 0}, 0, 0);
    init_cell(&sc_t2, "T2", 3, (Point){0, 0}, (Point){1, 1}, 0, 0);

    CellMapping m_dummy, m_s1, m_t1, m_s2, m_t2;
    init_mapping(&m_dummy, &sc_dummy, 0, 0, 0);
    init_mapping(&m_s1, &sc_s1, 4, 1, 10);
    init_mapping(&m_t1, &sc_t1, 10, 1, 200);
    init_mapping(&m_s2, &sc_s2, 11, 0, 50);
    init_mapping(&m_t2, &sc_t2, 11, 2, 200);

    CellMapping* s1_outs[1] = { &m_t1 };
    m_s1.cell_outputs = s1_outs;
    m_s1.num_outputs = 1;
    m_t1.cell_inputs[0] = &m_s1;

    CellMapping* s2_outs[1] = { &m_t2 };
    m_s2.cell_outputs = s2_outs;
    m_s2.num_outputs = 1;
    m_t2.cell_inputs[0] = &m_s2;

    CellMapping* list[5] = { &m_dummy, &m_s1, &m_s2, &m_t1, &m_t2 };
    link_mappings(list, 5);

    PDN pdn = { .num_stripes = 0, .stripes = NULL };
    Rect core = { .x = 0, .y = 0, .width = 24, .height = 3 };

    capture_begin(3);
    uint8_t rc = route(list[0], &scl, core, 3, 10, 18, 200, 10, 1, 0, &pdn);
    if(rc != 0 || m_t1.routings[0] == NULL || m_t2.routings[0] == NULL) {
        fprintf(stderr, "FAIL test_via_up_from_target_pin: route failed (rc=%u)\n", rc);
        capture_end();
        free_routings(list, 5);
        return 1;
    }

    Routing* r1 = m_t1.routings[0];
    if(r1->steps[0].direction != DIR_UP) {
        fprintf(stderr, "FAIL test_via_up_from_target_pin: expected first step DIR_UP, got %u\n",
                r1->steps[0].direction);
        capture_end();
        free_routings(list, 5);
        return 1;
    }

    int fail = 0;
    GridCell c0 = captured_cell(0, 11, 10);
    GridCell c1 = captured_cell(1, 11, 10);
    if(c0.direction != DIR_SPCL || c0.cost != OBS_PIN) {
        fprintf(stderr, "FAIL test_via_up_from_target_pin: layer 0 pin=(dir=%u,cost=%u), expected OBS_PIN(%u)\n",
                c0.direction, c0.cost, OBS_PIN);
        fail = 1;
    }
    if(c1.direction != DIR_SPCL || c1.cost != OBS_VIA) {
        fprintf(stderr, "FAIL test_via_up_from_target_pin: layer 1 above pin=(dir=%u,cost=%u), expected OBS_VIA(%u)\n",
                c1.direction, c1.cost, OBS_VIA);
        fail = 1;
    }

    if(route_visits_xy(m_t2.routings[0], 12, 15, 12, 10, -1)) {
        fprintf(stderr, "FAIL test_via_up_from_target_pin: Net 2 ignored pin_penalty and passed through (12, 10) next to T1\n");
        fail = 1;
    }

    capture_end();
    free_routings(list, 5);
    if(!fail) printf("PASS test_via_up_from_target_pin_preserves_pin_and_guards_later_net\n");
    return fail;
}

static int test_via_up_from_target_pin_preserves_layer2_vertical_guard(void) {
    SCL scl;
    init_scl(&scl);

    StandardCell sc_dummy, sc_s1, sc_t1, sc_s2, sc_t2;
    init_cell(&sc_dummy, "DUMMY", 1, (Point){0, 0}, (Point){0, 0}, 0, 0);
    init_cell(&sc_s1, "S1", 3, (Point){1, 3}, (Point){0, 0}, 0, 0);
    init_cell(&sc_t1, "T1", 5, (Point){0, 0}, (Point){2, 3}, 0x80, 5);
    init_cell(&sc_s2, "S2", 3, (Point){1, 5}, (Point){0, 0}, 0, 0);
    init_cell(&sc_t2, "T2", 3, (Point){0, 0}, (Point){1, 1}, 0, 0);

    CellMapping m_dummy, m_s1, m_t1, m_s2, m_t2;
    init_mapping(&m_dummy, &sc_dummy, 0, 0, 0);
    init_mapping(&m_s1, &sc_s1, 4, 1, 10);
    init_mapping(&m_t1, &sc_t1, 9, 1, 200);
    init_mapping(&m_s2, &sc_s2, 10, 0, 50);
    init_mapping(&m_t2, &sc_t2, 10, 2, 200);

    CellMapping* s1_outs[1] = { &m_t1 };
    m_s1.cell_outputs = s1_outs;
    m_s1.num_outputs = 1;
    m_t1.cell_inputs[0] = &m_s1;

    CellMapping* s2_outs[1] = { &m_t2 };
    m_s2.cell_outputs = s2_outs;
    m_s2.num_outputs = 1;
    m_t2.cell_inputs[0] = &m_s2;

    CellMapping* list[5] = { &m_dummy, &m_s1, &m_s2, &m_t1, &m_t2 };
    link_mappings(list, 5);

    PDN pdn = { .num_stripes = 0, .stripes = NULL };
    Rect core = { .x = 0, .y = 0, .width = 24, .height = 3 };

    capture_begin(3);
    uint8_t rc = route(list[0], &scl, core, 3, 35, 18, 200, 30, 1, 0, &pdn);
    if(rc != 0 || m_t1.routings[0] == NULL || m_t2.routings[0] == NULL) {
        fprintf(stderr, "FAIL test_layer2_vertical_guard: route failed (rc=%u)\n", rc);
        capture_end();
        free_routings(list, 5);
        return 1;
    }

    int fail = 0;
    if(m_t1.routings[0]->steps[0].direction != DIR_UP) {
        fprintf(stderr, "FAIL test_layer2_vertical_guard: expected T1 first step DIR_UP\n");
        fail = 1;
    }
    if(route_visits_xy(m_t2.routings[0], 11, 15, 11, 11, 2) || route_visits_xy(m_t2.routings[0], 11, 15, 11, 9, 2)) {
        fprintf(stderr, "FAIL test_layer2_vertical_guard: Net 2 violated OBS_PIN vertical guard at (11, 9/11, layer=2)\n");
        fail = 1;
    }

    capture_end();
    free_routings(list, 5);
    if(!fail) printf("PASS test_via_up_from_target_pin_preserves_layer2_vertical_guard\n");
    return fail;
}

static int test_multifanout_via_down_onto_reached_target_pin(void) {
    SCL scl;
    init_scl(&scl);

    StandardCell sc_dummy, sc_src, sc_t1, sc_blk, sc_t2;
    init_cell(&sc_dummy, "DUMMY", 1, (Point){0, 0}, (Point){0, 0}, 0, 0);
    init_cell(&sc_src, "SRC", 1, (Point){0, 3}, (Point){0, 0}, 0, 0);
    init_cell(&sc_t1, "T1", 1, (Point){0, 0}, (Point){0, 3}, 0, 0);
    init_cell(&sc_blk, "BLK", 3, (Point){0, 0}, (Point){0, 0}, 0x80, 3);
    init_cell(&sc_t2, "T2", 3, (Point){0, 0}, (Point){1, 3}, 0, 0);

    CellMapping m_dummy, m_src, m_t1, m_blk, m_t2;
    init_mapping(&m_dummy, &sc_dummy, 0, 0, 0);
    init_mapping(&m_src, &sc_src, 7, 1, 10);
    init_mapping(&m_t1, &sc_t1, 8, 1, 100);
    init_mapping(&m_blk, &sc_blk, 9, 1, 100);
    init_mapping(&m_t2, &sc_t2, 12, 1, 100);

    CellMapping* src_outs[2] = { &m_t1, &m_t2 };
    m_src.cell_outputs = src_outs;
    m_src.num_outputs = 2;
    m_t1.cell_inputs[0] = &m_src;
    m_t2.cell_inputs[0] = &m_src;

    CellMapping* list[5] = { &m_dummy, &m_src, &m_t1, &m_blk, &m_t2 };
    link_mappings(list, 5);

    PDN pdn = { .num_stripes = 0, .stripes = NULL };
    Rect core = { .x = 0, .y = 0, .width = 20, .height = 3 };

    capture_begin(3);
    uint8_t rc = route(list[0], &scl, core, 3, 35, 18, 200, 30, 1, 0, &pdn);
    if(rc != 0 || m_t1.routings[0] == NULL || m_t2.routings[0] == NULL) {
        fprintf(stderr, "FAIL test_multifanout_via_down_onto_reached_target_pin: route failed (rc=%u)\n", rc);
        capture_end();
        free_routings(list, 5);
        return 1;
    }

    Routing* r2 = m_t2.routings[0];
    int32_t end_x = 13, end_y = 10, end_l = 0;
    for(uint16_t i = 0; i < r2->num_steps; i++) {
        for(uint16_t j = 0; j < r2->steps[i].len; j++) {
            step_apply(r2->steps[i].direction, &end_x, &end_y, &end_l);
        }
    }

    int fail = 0;
    if(r2->steps[r2->num_steps - 1].direction != DIR_DOWN || end_x != 8 || end_y != 10 || end_l != 0) {
        fprintf(stderr, "FAIL test_multifanout_via_down_onto_reached_target_pin: expected T2 branch to end with DIR_DOWN onto T1(8,10,0), got dir=%u end=(%d,%d,%d)\n",
                r2->steps[r2->num_steps - 1].direction, end_x, end_y, end_l);
        fail = 1;
    }

    GridCell c0 = captured_cell(0, 8, 10);
    GridCell c1 = captured_cell(1, 8, 10);
    if(c0.direction != DIR_SPCL || c0.cost != OBS_PIN) {
        fprintf(stderr, "FAIL test_multifanout_via_down_onto_reached_target_pin: layer 0 T1=(dir=%u,cost=%u), expected OBS_PIN(%u)\n",
                c0.direction, c0.cost, OBS_PIN);
        fail = 1;
    }
    if(c1.direction != DIR_SPCL || c1.cost != OBS_VIA) {
        fprintf(stderr, "FAIL test_multifanout_via_down_onto_reached_target_pin: layer 1 above T1=(dir=%u,cost=%u), expected OBS_VIA(%u)\n",
                c1.direction, c1.cost, OBS_VIA);
        fail = 1;
    }

    capture_end();
    free_routings(list, 5);
    if(!fail) printf("PASS test_multifanout_via_down_onto_reached_target_pin\n");
    return fail;
}

static int test_horizontal_branch_preserves_existing_source_via(void) {
    SCL scl;
    init_scl(&scl);

    StandardCell sc_dummy, sc_src, sc_blk, sc_t1, sc_t2;
    init_cell(&sc_dummy, "DUMMY", 1, (Point){0, 0}, (Point){0, 0}, 0, 0);
    init_cell(&sc_src, "SRC", 3, (Point){1, 3}, (Point){0, 0}, 0, 0);
    init_cell(&sc_blk, "BLK", 3, (Point){0, 0}, (Point){0, 0}, 0x80, 3);
    init_cell(&sc_t1, "T1", 3, (Point){0, 0}, (Point){1, 3}, 0, 0);
    init_cell(&sc_t2, "T2", 3, (Point){0, 0}, (Point){1, 1}, 0, 0);

    CellMapping m_dummy, m_src, m_blk, m_t1, m_t2;
    init_mapping(&m_dummy, &sc_dummy, 0, 0, 0);
    init_mapping(&m_src, &sc_src, 3, 1, 10);
    init_mapping(&m_blk, &sc_blk, 6, 1, 100);
    init_mapping(&m_t1, &sc_t1, 10, 1, 100);
    init_mapping(&m_t2, &sc_t2, 4, 2, 100);

    CellMapping* src_outs[2] = { &m_t1, &m_t2 };
    m_src.cell_outputs = src_outs;
    m_src.num_outputs = 2;
    m_t1.cell_inputs[0] = &m_src;
    m_t2.cell_inputs[0] = &m_src;

    CellMapping* list[5] = { &m_dummy, &m_src, &m_blk, &m_t1, &m_t2 };
    link_mappings(list, 5);

    PDN pdn = { .num_stripes = 0, .stripes = NULL };
    Rect core = { .x = 0, .y = 0, .width = 20, .height = 3 };

    capture_begin(3);
    uint8_t rc = route(list[0], &scl, core, 3, 35, 18, 200, 30, 1, 0, &pdn);
    if(rc != 0 || m_t1.routings[0] == NULL || m_t2.routings[0] == NULL) {
        fprintf(stderr, "FAIL test_horizontal_branch_preserves_existing_source_via: route failed (rc=%u)\n", rc);
        capture_end();
        free_routings(list, 5);
        return 1;
    }

    int fail = 0;
    CellMapping* targets[2] = { &m_t1, &m_t2 };
    int via_checked = 0;
    for(int ti = 0; ti < 2; ti++) {
        Point p = r_effective_input_loc(targets[ti], &scl, 0);
        int32_t x = targets[ti]->x + p.x;
        int32_t y = targets[ti]->y + p.y;
        int32_t layer = 0;
        Routing* r = targets[ti]->routings[0];
        for(uint16_t i = 0; i < r->num_steps; i++) {
            for(uint16_t j = 0; j < r->steps[i].len; j++) {
                int32_t prev_layer = layer;
                step_apply(r->steps[i].direction, &x, &y, &layer);
                if(r->steps[i].direction == DIR_UP || r->steps[i].direction == DIR_DOWN) {
                    via_checked++;
                    GridCell a = captured_cell((uint8_t)prev_layer, (uint32_t)x, (uint32_t)y);
                    GridCell b = captured_cell((uint8_t)layer, (uint32_t)x, (uint32_t)y);
                    if(prev_layer > 0 && (a.direction != DIR_SPCL || a.cost != OBS_VIA)) {
                        fprintf(stderr, "FAIL test_horizontal_branch_preserves_existing_source_via: via cell (%d,%d,%d) has (dir=%u,cost=%u), expected OBS_VIA\n",
                                x, y, prev_layer, a.direction, a.cost);
                        fail = 1;
                    }
                    if(layer > 0 && (b.direction != DIR_SPCL || b.cost != OBS_VIA)) {
                        fprintf(stderr, "FAIL test_horizontal_branch_preserves_existing_source_via: via cell (%d,%d,%d) has (dir=%u,cost=%u), expected OBS_VIA\n",
                                x, y, layer, b.direction, b.cost);
                        fail = 1;
                    }
                    if(prev_layer == 0 && (a.direction != DIR_SPCL || (a.cost != OBS_VIA && a.cost != OBS_PIN))) {
                        fprintf(stderr, "FAIL test_horizontal_branch_preserves_existing_source_via: layer 0 via cell (%d,%d) has (dir=%u,cost=%u)\n",
                                x, y, a.direction, a.cost);
                        fail = 1;
                    }
                    if(layer == 0 && (b.direction != DIR_SPCL || (b.cost != OBS_VIA && b.cost != OBS_PIN))) {
                        fprintf(stderr, "FAIL test_horizontal_branch_preserves_existing_source_via: layer 0 via cell (%d,%d) has (dir=%u,cost=%u)\n",
                                x, y, b.direction, b.cost);
                        fail = 1;
                    }
                }
            }
        }
    }
    if(via_checked == 0) {
        fprintf(stderr, "FAIL test_horizontal_branch_preserves_existing_source_via: no vias found in routes\n");
        fail = 1;
    }

    capture_end();
    free_routings(list, 5);
    if(!fail) printf("PASS test_horizontal_branch_preserves_existing_source_via\n");
    return fail;
}

static int test_horizontal_branch_landing_on_nonpin_via_keeps_obs_via(void) {
    SCL scl;
    init_scl(&scl);

    StandardCell sc_dummy, sc_src, sc_blk, sc_t1, sc_t2;
    init_cell(&sc_dummy, "DUMMY", 1, (Point){0, 0}, (Point){0, 0}, 0, 0);
    init_cell(&sc_src, "SRC", 3, (Point){1, 3}, (Point){0, 0}, 0, 0);
    init_cell(&sc_blk, "BLK", 3, (Point){0, 0}, (Point){0, 0}, 0x80, 3);
    init_cell(&sc_t1, "T1", 3, (Point){0, 0}, (Point){1, 3}, 0, 0);
    init_cell(&sc_t2, "T2", 3, (Point){0, 0}, (Point){1, 3}, 0x80, 3);

    CellMapping m_dummy, m_src, m_blk, m_t1, m_t2;
    init_mapping(&m_dummy, &sc_dummy, 0, 0, 0);
    init_mapping(&m_src, &sc_src, 5, 0, 10);
    init_mapping(&m_blk, &sc_blk, 8, 1, 100);
    init_mapping(&m_t1, &sc_t1, 13, 1, 100);
    init_mapping(&m_t2, &sc_t2, 1, 1, 100);

    CellMapping* src_outs[2] = { &m_t1, &m_t2 };
    m_src.cell_outputs = src_outs;
    m_src.num_outputs = 2;
    m_t1.cell_inputs[0] = &m_src;
    m_t2.cell_inputs[0] = &m_src;

    CellMapping* list[5] = { &m_dummy, &m_src, &m_blk, &m_t1, &m_t2 };
    link_mappings(list, 5);

    PDN pdn = { .num_stripes = 0, .stripes = NULL };
    Rect core = { .x = 0, .y = 0, .width = 20, .height = 3 };

    capture_begin(3);
    uint8_t rc = route(list[0], &scl, core, 3, 35, 18, 200, 30, 1, 0, &pdn);
    if(rc != 0 || m_t1.routings[0] == NULL || m_t2.routings[0] == NULL) {
        fprintf(stderr, "FAIL test_nonpin_via_keeps_obs_via: route failed (rc=%u)\n", rc);
        capture_end();
        free_routings(list, 5);
        return 1;
    }

    int fail = 0;
    int nonpin_vias = 0;
    int horiz_hits_via = 0;
    CellMapping* targets[2] = { &m_t1, &m_t2 };
    for(int ti = 0; ti < 2; ti++) {
        Point p = r_effective_input_loc(targets[ti], &scl, 0);
        int32_t x = targets[ti]->x + p.x;
        int32_t y = targets[ti]->y + p.y;
        int32_t layer = 0;
        Routing* r = targets[ti]->routings[0];
        for(uint16_t i = 0; i < r->num_steps; i++) {
            for(uint16_t j = 0; j < r->steps[i].len; j++) {
                int32_t prev_layer = layer;
                step_apply(r->steps[i].direction, &x, &y, &layer);
                if(r->steps[i].direction == DIR_UP || r->steps[i].direction == DIR_DOWN) {
                    int is_pin_xy = (x == 6 && y == 3) || (x == 14 && y == 10) || (x == 2 && y == 10);
                    if(!is_pin_xy) {
                        nonpin_vias++;
                        GridCell a = captured_cell((uint8_t)prev_layer, (uint32_t)x, (uint32_t)y);
                        GridCell b = captured_cell((uint8_t)layer, (uint32_t)x, (uint32_t)y);
                        if(a.direction != DIR_SPCL || a.cost != OBS_VIA) {
                            fprintf(stderr, "FAIL test_nonpin_via_keeps_obs_via: non-pin via (%d,%d,%d) has (dir=%u,cost=%u), expected OBS_VIA\n",
                                    x, y, prev_layer, a.direction, a.cost);
                            fail = 1;
                        }
                        if(b.direction != DIR_SPCL || b.cost != OBS_VIA) {
                            fprintf(stderr, "FAIL test_nonpin_via_keeps_obs_via: non-pin via (%d,%d,%d) has (dir=%u,cost=%u), expected OBS_VIA\n",
                                    x, y, layer, b.direction, b.cost);
                            fail = 1;
                        }
                    }
                } else if(i == r->num_steps - 1 && j == r->steps[i].len - 1 && layer > 0) {
                    GridCell endc = captured_cell((uint8_t)layer, (uint32_t)x, (uint32_t)y);
                    if(endc.direction == DIR_SPCL && endc.cost == OBS_VIA) {
                        horiz_hits_via = 1;
                    }
                }
            }
        }
    }
    if(nonpin_vias == 0 || horiz_hits_via == 0) {
        fprintf(stderr, "FAIL test_nonpin_via_keeps_obs_via: expected non-pin via hit by horizontal branch (nonpin_vias=%d, horiz_hits_via=%d)\n",
                nonpin_vias, horiz_hits_via);
        fail = 1;
    }

    capture_end();
    free_routings(list, 5);
    if(!fail) printf("PASS test_horizontal_branch_landing_on_nonpin_via_keeps_obs_via (nonpin_vias=%d, horiz_hits_via=%d)\n", nonpin_vias, horiz_hits_via);
    return fail;
}

int main(void) {
    int fails = 0;
    fails += test_via_down_onto_source_pin();
    fails += test_via_up_from_target_pin_preserves_pin_and_guards_later_net();
    fails += test_via_up_from_target_pin_preserves_layer2_vertical_guard();
    fails += test_multifanout_via_down_onto_reached_target_pin();
    fails += test_horizontal_branch_preserves_existing_source_via();
    fails += test_horizontal_branch_landing_on_nonpin_via_keeps_obs_via();
    if(fails) {
        fprintf(stderr, "%d test(s) failed\n", fails);
        return 1;
    }
    printf("All pin-via bookkeeping tests passed\n");
    return 0;
}
