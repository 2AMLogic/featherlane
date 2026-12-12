#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "logger.h"
#include "dynmem.h"
#include "logic.h"
#include "techmap.h"
#include "pdn.h"
#include "router.h"

extern uint32_t r_count_unrouted_inputs(CellMapping* placements);

typedef struct GridNode {
    int32_t x;
    int32_t y;
    uint8_t layer;
} GridNode;

static int node_find_or_add(GridNode* nodes, int* count, int max_nodes, int32_t x, int32_t y, uint8_t layer) {
    for(int i = 0; i < *count; i++) {
        if(nodes[i].x == x && nodes[i].y == y && nodes[i].layer == layer) return i;
    }
    if(*count >= max_nodes) return -1;
    int idx = (*count)++;
    nodes[idx].x = x;
    nodes[idx].y = y;
    nodes[idx].layer = layer;
    return idx;
}

static int uf_find(int* parent, int x) {
    while(parent[x] != x) {
        parent[x] = parent[parent[x]];
        x = parent[x];
    }
    return x;
}

static void uf_union(int* parent, int a, int b) {
    int ra = uf_find(parent, a);
    int rb = uf_find(parent, b);
    if(ra != rb) parent[ra] = rb;
}

static void step_dir(uint8_t dir, int32_t* x, int32_t* y, uint8_t* layer) {
    switch(dir) {
        case DIR_NORTH: (*y)++; break;
        case DIR_SOUTH: (*y)--; break;
        case DIR_EAST: (*x)++; break;
        case DIR_WEST: (*x)--; break;
        case DIR_UP: (*layer)++; break;
        case DIR_DOWN: (*layer)--; break;
        default: break;
    }
}

static int verify_connected(CellMapping* src, CellMapping* dst, SCL* scl, const uint8_t* driven_pins, int num_driven) {
    const int max_nodes = 4096;
    GridNode nodes[4096];
    int parent[4096];
    int count = 0;
    for(int i = 0; i < max_nodes; i++) parent[i] = i;

    Point out_loc = r_effective_output_loc(src, scl);
    int src_node = node_find_or_add(nodes, &count, max_nodes, (int32_t)src->x + out_loc.x, (int32_t)src->y + out_loc.y, 0);
    if(src_node < 0) return 0;

    int pin_nodes[CELL_MAX_INPUTS];
    for(int p = 0; p < num_driven; p++) {
        uint8_t in_idx = driven_pins[p];
        Routing* r = dst->routings[in_idx];
        if(r == NULL || r->num_steps == 0 || r->steps == NULL) {
            fprintf(stderr, "FAIL: input pin %u has no routing\n", in_idx);
            return 0;
        }
        Point in_loc = r_effective_input_loc(dst, scl, in_idx);
        int32_t x = (int32_t)dst->x + in_loc.x;
        int32_t y = (int32_t)dst->y + in_loc.y;
        uint8_t layer = 0;
        int cur = node_find_or_add(nodes, &count, max_nodes, x, y, layer);
        if(cur < 0) return 0;
        pin_nodes[p] = cur;
        for(uint16_t s = 0; s < r->num_steps; s++) {
            for(uint16_t k = 0; k < r->steps[s].len; k++) {
                step_dir(r->steps[s].direction, &x, &y, &layer);
                int nxt = node_find_or_add(nodes, &count, max_nodes, x, y, layer);
                if(nxt < 0) return 0;
                uf_union(parent, cur, nxt);
                cur = nxt;
            }
        }
    }

    int src_root = uf_find(parent, src_node);
    for(int p = 0; p < num_driven; p++) {
        if(uf_find(parent, pin_nodes[p]) != src_root) {
            fprintf(stderr, "FAIL: input pin %u is not electrically connected to driver output\n", driven_pins[p]);
            return 0;
        }
    }
    return 1;
}

static StandardCell* find_cell(SCL* scl, const char* name) {
    for(StandardCell* c = scl->cells; c; c = c->next_node) {
        if(strcmp(c->name, name) == 0) return c;
    }
    return NULL;
}

static void free_routings(CellMapping* m) {
    for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
        if(m->routings[i]) {
            free_c(m->routings[i]->steps);
            free_c(m->routings[i]);
            m->routings[i] = NULL;
        }
    }
}

static int run_case(const char* label, SCL* scl, StandardCell* sink_cell, const uint8_t* driven_pins, int num_driven, int dup_output_entries) {
    CellMapping src;
    CellMapping dst;
    memset(&src, 0, sizeof(src));
    memset(&dst, 0, sizeof(dst));

    src.cell = scl->buffer_cell;
    src.x = 2;
    src.y = 2;
    src.next_node = &dst;

    dst.cell = sink_cell;
    dst.x = 12;
    dst.y = 3;
    dst.prev_node = &src;

    for(int i = 0; i < num_driven; i++) {
        dst.cell_inputs[driven_pins[i]] = &src;
    }

    CellMapping* outs[CELL_MAX_INPUTS];
    if(dup_output_entries) {
        for(int i = 0; i < num_driven; i++) outs[i] = &dst;
        src.num_outputs = (uint16_t)num_driven;
    }else {
        outs[0] = &dst;
        src.num_outputs = 1;
    }
    src.cell_outputs = outs;

    Rect core_area = {.x = 0, .y = 0, .width = 32, .height = 6};
    PDN pdn = {.num_stripes = 0, .stripes = NULL};

    uint8_t rc = route(&src, scl, core_area, 3, 35, 18, 200, 30, 1, 0, &pdn);
    if(rc != 0) {
        fprintf(stderr, "FAIL [%s]: route() returned %u\n", label, rc);
        free_routings(&dst);
        return 1;
    }

    uint32_t unrouted = r_count_unrouted_inputs(&src);
    if(unrouted != 0) {
        fprintf(stderr, "FAIL [%s]: r_count_unrouted_inputs() = %u\n", label, unrouted);
        free_routings(&dst);
        return 1;
    }

    int ok = verify_connected(&src, &dst, scl, driven_pins, num_driven);
    free_routings(&dst);
    if(!ok) {
        fprintf(stderr, "FAIL [%s]: connectivity verification failed\n", label);
        return 1;
    }

    printf("PASS [%s]\n", label);
    return 0;
}

int main(void) {
    log_reset_time();
    dynmem_reset();

    SCL* scl = NULL;
    if(t_load_cell_def("cells.txt", &scl) != 0 || scl == NULL) {
        fprintf(stderr, "FAIL: unable to load cells.txt\n");
        return 1;
    }

    StandardCell* nor3 = find_cell(scl, "fl_gf180mcu_as_sc_mcu7t3v3__nor3_");
    if(nor3 == NULL) {
        fprintf(stderr, "FAIL: nor3 cell not found in cells.txt\n");
        t_free_scl(scl);
        return 1;
    }

    int failed = 0;
    const uint8_t mux_pins[] = {1, 2};
    const uint8_t nor3_two[] = {0, 2};
    const uint8_t nor3_three[] = {0, 1, 2};

    failed |= run_case("mux2_adjacent_dedup", scl, scl->mux_cell, mux_pins, 2, 0);
    failed |= run_case("mux2_adjacent_dup_outputs", scl, scl->mux_cell, mux_pins, 2, 1);
    failed |= run_case("nor3_two_inputs_dedup", scl, nor3, nor3_two, 2, 0);
    failed |= run_case("nor3_two_inputs_dup_outputs", scl, nor3, nor3_two, 2, 1);
    failed |= run_case("nor3_three_inputs_dedup", scl, nor3, nor3_three, 3, 0);

    t_free_scl(scl);
    return failed ? 1 : 0;
}
