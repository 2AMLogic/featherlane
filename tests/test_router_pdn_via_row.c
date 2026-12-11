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

static void step_pos(uint8_t direction, int32_t *x, int32_t *y, int32_t *layer) {
    switch (direction) {
        case DIR_NORTH:
            *y += 1;
            break;
        case DIR_SOUTH:
            *y -= 1;
            break;
        case DIR_EAST:
            *x += 1;
            break;
        case DIR_WEST:
            *x -= 1;
            break;
        case DIR_UP:
            *layer += 1;
            break;
        case DIR_DOWN:
            *layer -= 1;
            break;
        default:
            break;
    }
}

static int run_case(uint32_t cell_height, uint8_t stripe_type, uint32_t row, uint8_t force_layer1) {
    const uint32_t grid_rows = 5;
    const uint32_t grid_cols = 30;
    const uint32_t stripe_x = 12;
    const uint8_t stripe_w = 2;
    const uint32_t src_col = 3;
    const uint32_t dst_col = 19;
    const uint8_t num_layers = 3;
    const int32_t pin_y = (int32_t)(row * cell_height);
    const int32_t src_x = (int32_t)(src_col + 1);
    const int32_t dst_x = (int32_t)(dst_col + 1);
    const uint8_t expect_via = ((row & 1u) == stripe_type) ? 1 : 0;

    SCL scl;
    memset(&scl, 0, sizeof(scl));
    scl.cell_width = 1;
    scl.cell_height = cell_height;

    StandardCell src_cell;
    StandardCell dst_cell;
    StandardCell block_cell;
    memset(&src_cell, 0, sizeof(src_cell));
    memset(&dst_cell, 0, sizeof(dst_cell));
    memset(&block_cell, 0, sizeof(block_cell));
    src_cell.name = "SRC";
    dst_cell.name = "DST";
    block_cell.name = "BLK";
    src_cell.widths[0] = 2;
    dst_cell.widths[0] = 2;
    block_cell.widths[0] = 4;

    int32_t pin_local_y = (row & 1u) ? (int32_t)(cell_height - 1) : 0;
    src_cell.output_locs[0].x = 1;
    src_cell.output_locs[0].y = pin_local_y;
    dst_cell.input_locs[0][0].x = 1;
    dst_cell.input_locs[0][0].y = pin_local_y;

    block_cell.m2blockage[0] = 1;
    block_cell.m2blockage_width[0] = stripe_w;

    CellMapping src;
    CellMapping dst;
    CellMapping blockers[5];
    memset(&src, 0, sizeof(src));
    memset(&dst, 0, sizeof(dst));
    memset(blockers, 0, sizeof(blockers));

    CellMapping *src_outputs[1] = {&dst};
    src.cell = &src_cell;
    src.x = src_col;
    src.y = row;
    src.num_outputs = 1;
    src.cell_outputs = src_outputs;
    src.next_node = &dst;

    dst.cell = &dst_cell;
    dst.x = dst_col;
    dst.y = row;
    dst.cell_inputs[0] = &src;
    dst.prev_node = &src;

    if (force_layer1) {
        CellMapping *tail = &dst;
        for (uint32_t r = 0; r < grid_rows; r++) {
            blockers[r].cell = &block_cell;
            blockers[r].x = stripe_x - 1;
            blockers[r].y = r;
            blockers[r].prev_node = tail;
            tail->next_node = &blockers[r];
            tail = &blockers[r];
        }
    }

    PDNStripe stripe;
    stripe.x = stripe_x;
    stripe.type = stripe_type;
    stripe.width = stripe_w;
    PDN pdn;
    pdn.num_stripes = 1;
    pdn.stripes = &stripe;

    Rect core_area = {.x = 0, .y = 0, .width = grid_cols, .height = grid_rows};
    cost_t via_penalty = force_layer1 ? 5 : 50;
    uint8_t rc = route(&src, &scl, core_area, num_layers, 0, via_penalty, 0, 30, 1, 0, &pdn);
    if (rc != 0 || dst.routings[0] == NULL) {
        fprintf(stderr, "FAIL: route() failed (rc=%u) for cell_height=%u stripe=%s row=%u force_l1=%u\n",
                rc, cell_height, stripe_type == TYPE_PWR ? "PWR" : "GND", row, force_layer1);
        return 1;
    }

    Routing *r = dst.routings[0];
    int32_t x = dst_x;
    int32_t y = pin_y;
    int32_t layer = 0;
    uint8_t touched_via_cell = 0;
    uint8_t crossed_stripe_on_l1 = 0;

    for (uint16_t i = 0; i < r->num_steps; i++) {
        RoutingStep s = r->steps[i];
        for (uint16_t j = 0; j < s.len; j++) {
            step_pos(s.direction, &x, &y, &layer);
            if (x >= (int32_t)stripe_x && x < (int32_t)(stripe_x + stripe_w)) {
                if (layer == 1) crossed_stripe_on_l1 = 1;
                if (y == pin_y) touched_via_cell = 1;
            }
        }
    }

    free_c(r->steps);
    free_c(r);

    if (x != src_x || y != pin_y || layer != 0) {
        fprintf(stderr, "FAIL: route did not end at source (%d,%d,0), ended at (%d,%d,%d)\n",
                src_x, pin_y, x, y, layer);
        return 1;
    }

    if (force_layer1 && !crossed_stripe_on_l1) {
        fprintf(stderr, "FAIL: expected layer-1 stripe crossing for cell_height=%u stripe=%s row=%u\n",
                cell_height, stripe_type == TYPE_PWR ? "PWR" : "GND", row);
        return 1;
    }

    if (expect_via && touched_via_cell) {
        fprintf(stderr, "FAIL: route passed through %s PDN via at y=%d (cell_height=%u row=%u force_l1=%u)\n",
                stripe_type == TYPE_PWR ? "PWR" : "GND", pin_y, cell_height, row, force_layer1);
        return 1;
    }

    if (!expect_via && !touched_via_cell) {
        fprintf(stderr, "FAIL: route was spuriously blocked at y=%d on %s stripe (cell_height=%u row=%u force_l1=%u)\n",
                pin_y, stripe_type == TYPE_PWR ? "PWR" : "GND", cell_height, row, force_layer1);
        return 1;
    }

    return 0;
}

int main(void) {
    dynmem_reset();
    log_reset_time();
    const uint32_t heights[] = {4, 6, 7, 8};
    const uint8_t types[] = {TYPE_GND, TYPE_PWR};
    int failures = 0;
    int total = 0;

    for (size_t hi = 0; hi < sizeof(heights) / sizeof(heights[0]); hi++) {
        for (size_t ti = 0; ti < sizeof(types) / sizeof(types[0]); ti++) {
            for (uint32_t row = 0; row < 4; row++) {
                for (uint8_t force_l1 = 0; force_l1 <= 1; force_l1++) {
                    total++;
                    failures += run_case(heights[hi], types[ti], row, force_l1);
                }
            }
        }
    }

    if (failures != 0) {
        fprintf(stderr, "%d/%d cases failed\n", failures, total);
        return 1;
    }
    printf("PASS: %d/%d cases passed\n", total, total);
    return 0;
}
