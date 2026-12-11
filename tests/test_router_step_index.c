#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "logger.h"
#include "dynmem.h"
#include "logic.h"
#include "techmap.h"
#include "utils.h"
#include "stdbridge.h"
#include "pdn.h"
#include "placer.h"
#include "router.h"

#ifdef VISUALIZE
uint32_t p_get_color(float temperature) {
    (void)temperature;
    return 0;
}
#endif

static int is_wall_cell(int32_t x, int32_t y, uint32_t num_walls) {
    if(x == 0) return 1;
    if(y <= 0 || (y & 1) == 0) return 0;
    uint32_t w = (uint32_t)(y - 1) / 2;
    if(w >= num_walls) return 0;
    if((w & 1) == 0) return x >= 2 && x <= 6;
    return x >= 1 && x <= 5;
}

int main(void) {
    alarm(5);

    const uint32_t num_walls = 140;
    const uint32_t expected_steps = num_walls * 2 + 1;
    const uint32_t width = 7;
    const uint32_t height = num_walls * 2 + 2;

    SCL scl;
    memset(&scl, 0, sizeof(scl));
    scl.cell_width = 1;
    scl.cell_height = 1;

    StandardCell src_cell;
    memset(&src_cell, 0, sizeof(src_cell));
    src_cell.name = "SRC";
    src_cell.widths[0] = 2;
    src_cell.output_locs[0].x = 1;
    src_cell.output_locs[0].y = 0;

    StandardCell dst_cell;
    memset(&dst_cell, 0, sizeof(dst_cell));
    dst_cell.name = "DST";
    dst_cell.widths[0] = 2;
    dst_cell.input_locs[0][0].x = 1;
    dst_cell.input_locs[0][0].y = 0;

    StandardCell wall_cell;
    memset(&wall_cell, 0, sizeof(wall_cell));
    wall_cell.name = "WALL";
    wall_cell.widths[0] = 6;
    wall_cell.m2blockage[0] = 1;
    wall_cell.m2blockage_width[0] = 5;

    CellMapping src;
    memset(&src, 0, sizeof(src));
    src.cell = &src_cell;
    src.x = 5;
    src.y = 0;
    src.num_outputs = 1;

    CellMapping dst;
    memset(&dst, 0, sizeof(dst));
    dst.cell = &dst_cell;
    dst.x = 0;
    dst.y = num_walls * 2;
    dst.cell_inputs[0] = &src;

    CellMapping* dst_ptr = &dst;
    src.cell_outputs = &dst_ptr;

    CellMapping* walls = (CellMapping*)calloc(num_walls, sizeof(CellMapping));
    if(!walls) {
        fprintf(stderr, "FAIL: calloc failed\n");
        return 1;
    }

    src.next_node = &dst;
    dst.prev_node = &src;
    dst.next_node = &walls[0];

    for(uint32_t w = 0; w < num_walls; w++) {
        walls[w].cell = &wall_cell;
        walls[w].x = (w & 1) == 0 ? 1 : 0;
        walls[w].y = w * 2 + 1;
        walls[w].prev_node = w == 0 ? &dst : &walls[w - 1];
        walls[w].next_node = w + 1 < num_walls ? &walls[w + 1] : NULL;
    }

    PDNStripe stripe;
    stripe.x = 0;
    stripe.type = TYPE_GND;
    stripe.width = 1;

    PDN pdn;
    pdn.num_stripes = 1;
    pdn.stripes = &stripe;

    Rect core_area = {.x = 0, .y = 0, .width = width, .height = height};

    uint8_t rc = route(&src, &scl, core_area, 1, 0, 18, 200, 0, 1, 0, &pdn);
    if(rc != 0) {
        fprintf(stderr, "FAIL: route() returned %u\n", rc);
        free(walls);
        return 1;
    }

    Routing* r = dst.routings[0];
    if(!r) {
        fprintf(stderr, "FAIL: dst.routings[0] is NULL\n");
        free(walls);
        return 1;
    }

    if(r->num_steps != expected_steps) {
        fprintf(stderr, "FAIL: expected %u steps, got %u\n", expected_steps, r->num_steps);
        free_c(r->steps);
        free_c(r);
        free(walls);
        return 1;
    }

    int32_t x = (int32_t)dst.x + dst_cell.input_locs[0][0].x;
    int32_t y = (int32_t)dst.y + dst_cell.input_locs[0][0].y;
    const int32_t src_x = (int32_t)src.x + src_cell.output_locs[0].x;
    const int32_t src_y = (int32_t)src.y + src_cell.output_locs[0].y;

    for(uint16_t i = 0; i < r->num_steps; i++) {
        RoutingStep s = r->steps[i];
        if(s.len == 0) {
            fprintf(stderr, "FAIL: step %u has zero length\n", i);
            free_c(r->steps);
            free_c(r);
            free(walls);
            return 1;
        }
        for(uint16_t j = 0; j < s.len; j++) {
            switch(s.direction) {
                case DIR_NORTH: y++; break;
                case DIR_SOUTH: y--; break;
                case DIR_EAST:  x++; break;
                case DIR_WEST:  x--; break;
                default:
                    fprintf(stderr, "FAIL: step %u has invalid direction %u\n", i, s.direction);
                    free_c(r->steps);
                    free_c(r);
                    free(walls);
                    return 1;
            }
            if(x < 0 || y < 0 || (uint32_t)x >= width || (uint32_t)y >= height) {
                fprintf(stderr, "FAIL: step %u went out of bounds at (%d, %d)\n", i, x, y);
                free_c(r->steps);
                free_c(r);
                free(walls);
                return 1;
            }
            if(is_wall_cell(x, y, num_walls)) {
                fprintf(stderr, "FAIL: step %u crossed wall at (%d, %d)\n", i, x, y);
                free_c(r->steps);
                free_c(r);
                free(walls);
                return 1;
            }
        }
    }

    if(x != src_x || y != src_y) {
        fprintf(stderr, "FAIL: route ended at (%d, %d), expected (%d, %d)\n", x, y, src_x, src_y);
        free_c(r->steps);
        free_c(r);
        free(walls);
        return 1;
    }

    printf("PASS: routed %u segments cleanly from (%d, %d) to (%d, %d)\n",
           r->num_steps, (int32_t)dst.x + dst_cell.input_locs[0][0].x,
           (int32_t)dst.y + dst_cell.input_locs[0][0].y, src_x, src_y);

    free_c(r->steps);
    free_c(r);
    free(walls);
    return 0;
}
