#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

#include "logger.h"
#include "dynmem.h"
#include "logic.h"
#include "techmap.h"
#include "utils.h"
#include "stdbridge.h"
#include "pdn.h"
#include "placer.h"
#include "router.h"

static CellMapping* make_cell(StandardCell* sc, uint32_t x, uint32_t y) {
    CellMapping* m = (CellMapping*)calloc(1, sizeof(CellMapping));
    if(!m) exit(2);
    m->cell = sc;
    m->x = x;
    m->y = y;
    m->size_idx = 0;
    return m;
}

static void append_cell(CellMapping** head, CellMapping** tail, CellMapping* m) {
    if(!*head) {
        *head = *tail = m;
    }else {
        (*tail)->next_node = m;
        m->prev_node = *tail;
        *tail = m;
    }
}

static void free_placements(CellMapping* head) {
    while(head) {
        CellMapping* next = head->next_node;
        for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
            if(head->routings[i]) {
                free_c(head->routings[i]->steps);
                free_c(head->routings[i]);
            }
        }
        free(head);
        head = next;
    }
}

static void step_dir(uint8_t dir, int32_t* x, int32_t* y, int32_t* layer) {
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

static int trace_route_end(Routing* r, Point start, Rect routing_area, uint8_t num_layers, int32_t* out_x, int32_t* out_y, int32_t* out_layer) {
    if(!r || !r->steps || r->num_steps == 0) return 0;
    int32_t x = start.x;
    int32_t y = start.y;
    int32_t layer = 0;
    for(uint16_t i = 0; i < r->num_steps; i++) {
        RoutingStep s = r->steps[i];
        if(s.len == 0) return 0;
        for(uint16_t j = 0; j < s.len; j++) {
            step_dir(s.direction, &x, &y, &layer);
            if(x < 0 || y < 0 || (uint32_t)x >= routing_area.width || (uint32_t)y >= routing_area.height) return 0;
            if(layer < 0 || layer >= num_layers) return 0;
        }
    }
    *out_x = x;
    *out_y = y;
    *out_layer = layer;
    return 1;
}

static int route_contains_point(Routing* r, Point start, int32_t target_x, int32_t target_y, int32_t target_layer) {
    if(!r || !r->steps) return 0;
    int32_t x = start.x;
    int32_t y = start.y;
    int32_t layer = 0;
    if(x == target_x && y == target_y && layer == target_layer) return 1;
    for(uint16_t i = 0; i < r->num_steps; i++) {
        RoutingStep s = r->steps[i];
        for(uint16_t j = 0; j < s.len; j++) {
            step_dir(s.direction, &x, &y, &layer);
            if(x == target_x && y == target_y && layer == target_layer) return 1;
        }
    }
    return 0;
}

static int test_first_connection_retry(uint8_t two_targets) {
    SCL scl;
    memset(&scl, 0, sizeof(scl));
    scl.cell_width = 1;
    scl.cell_height = 11;

    StandardCell sc_drv, sc_snk, sc_blk, sc_pin_col5, sc_pin_col6a, sc_pin_col6b;
    memset(&sc_drv, 0, sizeof(sc_drv));
    memset(&sc_snk, 0, sizeof(sc_snk));
    memset(&sc_blk, 0, sizeof(sc_blk));
    memset(&sc_pin_col5, 0, sizeof(sc_pin_col5));
    memset(&sc_pin_col6a, 0, sizeof(sc_pin_col6a));
    memset(&sc_pin_col6b, 0, sizeof(sc_pin_col6b));

    sc_drv.name = "DRV";
    sc_drv.widths[0] = 1;
    sc_drv.output_locs[0] = (Point){.x = 0, .y = 6};

    sc_snk.name = "SNK";
    sc_snk.widths[0] = 1;
    sc_snk.num_inputs = 1;
    sc_snk.input_locs[0][0] = (Point){.x = 0, .y = 6};

    sc_blk.name = "BLK";
    sc_blk.widths[0] = 1;
    sc_blk.m2blockage[0] = 0x80;
    sc_blk.m2blockage_width[0] = 1;

    sc_pin_col5.name = "PIN5";
    sc_pin_col5.widths[0] = 1;
    sc_pin_col5.output_locs[0] = (Point){.x = 0, .y = 7};
    sc_pin_col5.input_locs[0][0] = (Point){.x = 0, .y = 2};

    sc_pin_col6a.name = "PIN6A";
    sc_pin_col6a.widths[0] = 1;
    sc_pin_col6a.output_locs[0] = (Point){.x = 0, .y = 8};
    sc_pin_col6a.input_locs[0][0] = (Point){.x = 0, .y = 2};
    sc_pin_col6a.input_locs[0][1] = (Point){.x = 0, .y = 1};
    sc_pin_col6a.input_locs[0][2] = (Point){.x = 0, .y = 9};

    sc_pin_col6b.name = "PIN6B";
    sc_pin_col6b.widths[0] = 1;
    sc_pin_col6b.output_locs[0] = (Point){.x = 0, .y = 10};
    sc_pin_col6b.input_locs[0][0] = (Point){.x = 0, .y = 3};

    CellMapping *head = NULL, *tail = NULL;
    CellMapping* blk_w = make_cell(&sc_blk, 4, 0);
    CellMapping* blk_e = make_cell(&sc_blk, 7, 0);
    CellMapping* pin_col5 = make_cell(&sc_pin_col5, 5, 0);
    CellMapping* pin_col6a = make_cell(&sc_pin_col6a, 6, 0);
    CellMapping* pin_col6b = make_cell(&sc_pin_col6b, 6, 0);
    CellMapping* drv = make_cell(&sc_drv, 5, 0);
    CellMapping* snk0 = make_cell(&sc_snk, 12, 0);
    CellMapping* snk1 = two_targets ? make_cell(&sc_snk, 15, 0) : NULL;

    CellMapping* outputs[2] = { snk0, snk1 };
    drv->cell_outputs = outputs;
    drv->num_outputs = two_targets ? 2 : 1;
    snk0->cell_inputs[0] = drv;
    if(snk1) snk1->cell_inputs[0] = drv;

    append_cell(&head, &tail, blk_w);
    append_cell(&head, &tail, blk_e);
    append_cell(&head, &tail, pin_col5);
    append_cell(&head, &tail, pin_col6a);
    append_cell(&head, &tail, pin_col6b);
    append_cell(&head, &tail, drv);
    append_cell(&head, &tail, snk0);
    if(snk1) append_cell(&head, &tail, snk1);

    PDNStripe stripes[1] = {
        { .x = 4, .type = TYPE_PWR, .width = 1 }
    };
    PDN pdn = { .num_stripes = 1, .stripes = stripes };
    Rect core_area = { .x = 0, .y = 0, .width = 20, .height = 1 };
    Rect routing_area = { .x = 0, .y = 0, .width = core_area.width * scl.cell_width, .height = core_area.height * scl.cell_height };

    uint8_t rc = route(head, &scl, core_area, 2, 70, 18, 200, 30, 3, 1, &pdn);
    if(rc != 0) {
        fprintf(stderr, "FAIL (two_targets=%u): route() returned %u\n", two_targets, rc);
        free_placements(head);
        return 1;
    }

    int32_t ex = -1, ey = -1, el = -1;
    Point src = { .x = 5, .y = 6 };
    Point t0 = { .x = 12, .y = 6 };
    if(!trace_route_end(snk0->routings[0], t0, routing_area, 2, &ex, &ey, &el) || ex != src.x || ey != src.y || el != 0) {
        fprintf(stderr, "FAIL (two_targets=%u): snk0 route ended at (%d, %d, L%d), expected (%d, %d, L0)\n", two_targets, ex, ey, el, src.x, src.y);
        free_placements(head);
        return 1;
    }

    if(snk1) {
        Point t1 = { .x = 15, .y = 6 };
        if(!trace_route_end(snk1->routings[0], t1, routing_area, 2, &ex, &ey, &el) || !route_contains_point(snk0->routings[0], t0, ex, ey, el)) {
            fprintf(stderr, "FAIL (two_targets=1): snk1 route ended at (%d, %d, L%d), not on net tree\n", ex, ey, el);
            free_placements(head);
            return 1;
        }
    }

    free_placements(head);
    return 0;
}

static int test_unroutable_fast_mode_terminates(void) {
    SCL scl;
    memset(&scl, 0, sizeof(scl));
    scl.cell_width = 1;
    scl.cell_height = 7;

    StandardCell sc_drv, sc_snk, sc_blk;
    memset(&sc_drv, 0, sizeof(sc_drv));
    memset(&sc_snk, 0, sizeof(sc_snk));
    memset(&sc_blk, 0, sizeof(sc_blk));

    sc_drv.name = "DRV";
    sc_drv.widths[0] = 1;
    sc_drv.output_locs[0] = (Point){.x = 0, .y = 3};

    sc_snk.name = "SNK";
    sc_snk.widths[0] = 1;
    sc_snk.num_inputs = 1;
    sc_snk.input_locs[0][0] = (Point){.x = 0, .y = 3};

    sc_blk.name = "BLK";
    sc_blk.widths[0] = 1;
    sc_blk.m2blockage[0] = 0x80;
    sc_blk.m2blockage_width[0] = 1;

    CellMapping *head = NULL, *tail = NULL;
    CellMapping* blk = make_cell(&sc_blk, 6, 0);
    CellMapping* drv = make_cell(&sc_drv, 3, 0);
    CellMapping* snk = make_cell(&sc_snk, 10, 0);

    CellMapping* outputs[1] = { snk };
    drv->cell_outputs = outputs;
    drv->num_outputs = 1;
    snk->cell_inputs[0] = drv;

    append_cell(&head, &tail, blk);
    append_cell(&head, &tail, drv);
    append_cell(&head, &tail, snk);

    PDNStripe stripes[1] = {
        { .x = 6, .type = TYPE_PWR, .width = 1 }
    };
    PDN pdn = { .num_stripes = 1, .stripes = stripes };
    Rect core_area = { .x = 0, .y = 0, .width = 14, .height = 1 };

    uint8_t rc = route(head, &scl, core_area, 2, 35, 18, 200, 30, 1, 1, &pdn);
    free_placements(head);
    if(rc == 0) {
        fprintf(stderr, "FAIL (unroutable): expected route() to fail, got 0\n");
        return 1;
    }
    return 0;
}

int main(void) {
    if(test_first_connection_retry(0)) return 1;
    if(test_first_connection_retry(1)) return 1;
    if(test_unroutable_fast_mode_terminates()) return 1;
    printf("PASS: all fast-mode retry reseed tests passed\n");
    return 0;
}
