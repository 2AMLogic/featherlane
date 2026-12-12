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
#include "../streamout.h"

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

static int run_top_row_case(uint32_t grid_rows, uint32_t cell_height, uint8_t stripe_type,
                            uint8_t num_layers, uint8_t force_layer1) {
    const uint32_t grid_cols = 30;
    const uint32_t stripe_x = 12;
    const uint8_t stripe_w = 3;
    const uint32_t src_col = 3;
    const uint32_t dst_col = 20;
    const uint32_t top_row = grid_rows - 1;
    const int32_t top_y = (int32_t)(grid_rows * cell_height - 1);
    const int32_t src_x = (int32_t)(src_col + 1);
    const int32_t dst_x = (int32_t)(dst_col + 1);
    const uint8_t expect_top_via = (stripe_type == TYPE_GND && (grid_rows & 1u) == 0) ? 1 : 0;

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
    block_cell.widths[0] = stripe_w + 2;

    int32_t pin_local_y = (top_row & 1u) ? 0 : (int32_t)(cell_height - 1);
    src_cell.output_locs[0].x = 1;
    src_cell.output_locs[0].y = pin_local_y;
    dst_cell.input_locs[0][0].x = 1;
    dst_cell.input_locs[0][0].y = pin_local_y;

    block_cell.m2blockage[0] = 1;
    block_cell.m2blockage_width[0] = stripe_w;

    CellMapping src;
    CellMapping dst;
    CellMapping blockers[8];
    memset(&src, 0, sizeof(src));
    memset(&dst, 0, sizeof(dst));
    memset(blockers, 0, sizeof(blockers));

    CellMapping *src_outputs[1] = {&dst};
    src.cell = &src_cell;
    src.x = src_col;
    src.y = top_row;
    src.num_outputs = 1;
    src.cell_outputs = src_outputs;
    src.next_node = &dst;

    dst.cell = &dst_cell;
    dst.x = dst_col;
    dst.y = top_row;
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
        fprintf(stderr, "FAIL: route() failed (rc=%u) for grid_rows=%u cell_height=%u stripe=%s layers=%u force_l1=%u\n",
                rc, grid_rows, cell_height, stripe_type == TYPE_PWR ? "PWR" : "GND", num_layers, force_layer1);
        return 1;
    }

    Routing *r = dst.routings[0];
    int32_t x = dst_x;
    int32_t y = top_y;
    int32_t layer = 0;
    uint8_t touched_top_via_cell = 0;
    uint8_t crossed_stripe_on_l1 = 0;

    for (uint16_t i = 0; i < r->num_steps; i++) {
        RoutingStep s = r->steps[i];
        for (uint16_t j = 0; j < s.len; j++) {
            step_pos(s.direction, &x, &y, &layer);
            if (x >= (int32_t)stripe_x && x < (int32_t)(stripe_x + stripe_w)) {
                if (layer == 1) crossed_stripe_on_l1 = 1;
                if (y == top_y) touched_top_via_cell = 1;
            }
        }
    }

    free_c(r->steps);
    free_c(r);

    if (x != src_x || y != top_y || layer != 0) {
        fprintf(stderr, "FAIL: route did not end at source (%d,%d,0), ended at (%d,%d,%d)\n",
                src_x, top_y, x, y, layer);
        return 1;
    }

    if (force_layer1 && !crossed_stripe_on_l1) {
        fprintf(stderr, "FAIL: expected layer-1 stripe crossing for grid_rows=%u cell_height=%u stripe=%s layers=%u\n",
                grid_rows, cell_height, stripe_type == TYPE_PWR ? "PWR" : "GND", num_layers);
        return 1;
    }

    if (expect_top_via && touched_top_via_cell) {
        fprintf(stderr, "FAIL: route passed through topmost GND PDN via at y=%d (grid_rows=%u cell_height=%u layers=%u force_l1=%u)\n",
                top_y, grid_rows, cell_height, num_layers, force_layer1);
        return 1;
    }

    if (!expect_top_via && !touched_top_via_cell) {
        fprintf(stderr, "FAIL: route was spuriously blocked at y=%d on %s stripe (grid_rows=%u cell_height=%u layers=%u force_l1=%u)\n",
                top_y, stripe_type == TYPE_PWR ? "PWR" : "GND", grid_rows, cell_height, num_layers, force_layer1);
        return 1;
    }

    return 0;
}

static int run_all_layers_sealed_case(uint8_t num_layers) {
    const uint32_t grid_rows = 2;
    const uint32_t cell_height = 2;
    const uint32_t grid_cols = 24;
    const uint32_t stripe_x = 11;
    const uint8_t stripe_w = 2;

    SCL scl;
    memset(&scl, 0, sizeof(scl));
    scl.cell_width = 1;
    scl.cell_height = cell_height;

    StandardCell src_cell;
    StandardCell dst_cell;
    memset(&src_cell, 0, sizeof(src_cell));
    memset(&dst_cell, 0, sizeof(dst_cell));
    src_cell.name = "SRC";
    dst_cell.name = "DST";
    src_cell.widths[0] = 2;
    dst_cell.widths[0] = 2;
    src_cell.output_locs[0].x = 1;
    src_cell.output_locs[0].y = 0;
    dst_cell.input_locs[0][0].x = 1;
    dst_cell.input_locs[0][0].y = 0;

    CellMapping src;
    CellMapping dst;
    memset(&src, 0, sizeof(src));
    memset(&dst, 0, sizeof(dst));
    CellMapping *src_outputs[1] = {&dst};
    src.cell = &src_cell;
    src.x = 3;
    src.y = 1;
    src.num_outputs = 1;
    src.cell_outputs = src_outputs;
    src.next_node = &dst;

    dst.cell = &dst_cell;
    dst.x = 17;
    dst.y = 1;
    dst.cell_inputs[0] = &src;
    dst.prev_node = &src;

    PDNStripe stripe;
    stripe.x = stripe_x;
    stripe.type = TYPE_GND;
    stripe.width = stripe_w;
    PDN pdn;
    pdn.num_stripes = 1;
    pdn.stripes = &stripe;

    Rect core_area = {.x = 0, .y = 0, .width = grid_cols, .height = grid_rows};
    uint8_t rc = route(&src, &scl, core_area, num_layers, 0, 1, 0, 10, 0, 0, &pdn);
    if (dst.routings[0] != NULL) {
        free_c(dst.routings[0]->steps);
        free_c(dst.routings[0]);
        dst.routings[0] = NULL;
    }
    if (rc == 0) {
        fprintf(stderr, "FAIL: route crossed sealed 2x2 GND stripe on some layer below top (num_layers=%u)\n", num_layers);
        return 1;
    }
    return 0;
}

static int run_streamout_no_overlap_case(uint8_t force_layer1) {
    const uint32_t grid_rows = 4;
    const uint32_t cell_height = 7;
    const uint32_t grid_cols = 30;
    const uint32_t stripe_x = 12;
    const uint8_t stripe_w = 3;
    const uint8_t num_layers = 3;
    const uint32_t routing_h = grid_rows * cell_height;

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
    src_cell.name = "SRC_";
    dst_cell.name = "DST_";
    block_cell.name = "BLK_";
    src_cell.size_options[0] = 1;
    dst_cell.size_options[0] = 1;
    block_cell.size_options[0] = 1;
    src_cell.widths[0] = 2;
    dst_cell.widths[0] = 2;
    block_cell.widths[0] = stripe_w + 2;
    src_cell.output_locs[0].x = 1;
    src_cell.output_locs[0].y = 0;
    dst_cell.input_locs[0][0].x = 1;
    dst_cell.input_locs[0][0].y = 0;
    block_cell.m2blockage[0] = 1;
    block_cell.m2blockage_width[0] = stripe_w;

    CellMapping src;
    CellMapping dst;
    CellMapping blockers[4];
    memset(&src, 0, sizeof(src));
    memset(&dst, 0, sizeof(dst));
    memset(blockers, 0, sizeof(blockers));

    CellMapping *src_outputs[1] = {&dst};
    src.cell = &src_cell;
    src.x = 3;
    src.y = grid_rows - 1;
    src.num_outputs = 1;
    src.cell_outputs = src_outputs;
    src.next_node = &dst;

    dst.cell = &dst_cell;
    dst.x = 20;
    dst.y = grid_rows - 1;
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
    stripe.type = TYPE_GND;
    stripe.width = stripe_w;
    PDN pdn;
    pdn.num_stripes = 1;
    pdn.stripes = &stripe;

    Rect core_area = {.x = 0, .y = 0, .width = grid_cols, .height = grid_rows};
    cost_t via_penalty = force_layer1 ? 5 : 50;
    uint8_t rc = route(&src, &scl, core_area, num_layers, 0, via_penalty, 0, 30, 1, 0, &pdn);
    if (rc != 0 || dst.routings[0] == NULL) {
        fprintf(stderr, "FAIL: streamout overlap case route() failed (rc=%u force_l1=%u)\n", rc, force_layer1);
        return 1;
    }

    const char *layer_names[3] = {"metal2", "metal3", "metal4"};
    const char *via_names[2] = {"via2", "via3"};
    StreamoutOpts opts;
    memset(&opts, 0, sizeof(opts));
    opts.magic_layer_names = layer_names;
    opts.magic_contact_name = "via1";
    opts.magic_li_name = "metal1";
    opts.magic_via_names = via_names;
    opts.vdd_name = "VDD";
    opts.vss_name = "VSS";
    opts.routing_width = 112;
    opts.routing_height = 112;
    opts.track_width = 56;
    opts.track_height = 56;
    opts.via_width = 56;
    opts.contact_width = 52;
    opts.via_enclosure = 56;
    opts.via_eol_enclosure = 12;
    opts.magscale = 10;
    opts.num_layers = num_layers;

    const char *out_path = "test_router_pdn_top_rail_out.mag";
    uint8_t sres = streamout(&src, &scl, core_area, &pdn, opts, out_path, "");
    remove("li.temp.txt");
    remove("contact.temp.txt");
    remove("metal2.temp.txt");
    remove("metal3.temp.txt");
    remove("metal4.temp.txt");
    remove("via2.temp.txt");
    remove("via3.temp.txt");

    free_c(dst.routings[0]->steps);
    free_c(dst.routings[0]);
    dst.routings[0] = NULL;

    if (sres != 0) {
        remove(out_path);
        fprintf(stderr, "FAIL: streamout failed (%u)\n", sres);
        return 1;
    }

    FILE *f = fopen(out_path, "r");
    if (!f) {
        remove(out_path);
        fprintf(stderr, "FAIL: could not open %s\n", out_path);
        return 1;
    }

    const uint32_t offset_x = opts.routing_width * 2 + opts.track_width;
    const uint32_t offset_y = opts.routing_height * 2 + opts.track_height;
    const int32_t margin_x = (int32_t)((opts.routing_width - opts.track_width) / 2);
    const int32_t via_x0 = (int32_t)(stripe_x * opts.routing_width + offset_x) + margin_x;
    const int32_t via_x1 = (int32_t)((stripe_x + stripe_w) * opts.routing_width + offset_x) - margin_x;
    const int32_t via_y0 = (int32_t)(routing_h * opts.routing_height - opts.track_height + offset_y);
    const int32_t via_y1 = (int32_t)(routing_h * opts.routing_height + opts.track_height + offset_y);

    char line[256];
    int in_lower_metal = 0;
    int saw_top_via_metal = 0;
    int overlap_found = 0;
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "<< ", 3) == 0) {
            in_lower_metal = (strcmp(line, "<< metal2 >>\n") == 0 || strcmp(line, "<< metal3 >>\n") == 0);
            continue;
        }
        if (!in_lower_metal || strncmp(line, "rect ", 5) != 0) continue;
        int32_t x0, y0, x1, y1;
        if (sscanf(line + 5, "%d %d %d %d", &x0, &y0, &x1, &y1) != 4) continue;
        int overlaps_top_via = (x0 < via_x1 && x1 > via_x0 && y0 < via_y1 && y1 > via_y0);
        if (!overlaps_top_via) continue;
        int is_pdn_via_rect = (x0 >= via_x0 && x1 <= via_x1 && y0 >= via_y0 && y1 <= via_y1);
        if (is_pdn_via_rect) {
            saw_top_via_metal = 1;
        } else {
            fprintf(stderr, "FAIL: signal metal rect (%d %d %d %d) overlaps topmost GND via stack (%d %d %d %d) (force_l1=%u)\n",
                    x0, y0, x1, y1, via_x0, via_y0, via_x1, via_y1, force_layer1);
            overlap_found = 1;
        }
    }
    fclose(f);
    remove(out_path);

    if (!saw_top_via_metal) {
        fprintf(stderr, "FAIL: streamout did not emit expected topmost GND via stack\n");
        return 1;
    }
    return overlap_found ? 1 : 0;
}

int main(void) {
    dynmem_reset();
    log_reset_time();
    const uint32_t grid_rows_list[] = {4, 5};
    const uint32_t heights[] = {4, 6, 7, 8};
    const uint8_t types[] = {TYPE_GND, TYPE_PWR};
    const uint8_t layers_list[] = {3, 4};
    int failures = 0;
    int total = 0;

    for (size_t ri = 0; ri < sizeof(grid_rows_list) / sizeof(grid_rows_list[0]); ri++) {
        for (size_t hi = 0; hi < sizeof(heights) / sizeof(heights[0]); hi++) {
            for (size_t ti = 0; ti < sizeof(types) / sizeof(types[0]); ti++) {
                for (size_t li = 0; li < sizeof(layers_list) / sizeof(layers_list[0]); li++) {
                    for (uint8_t force_l1 = 0; force_l1 <= 1; force_l1++) {
                        total++;
                        failures += run_top_row_case(grid_rows_list[ri], heights[hi], types[ti],
                                                     layers_list[li], force_l1);
                    }
                }
            }
        }
    }

    for (size_t li = 0; li < sizeof(layers_list) / sizeof(layers_list[0]); li++) {
        total++;
        failures += run_all_layers_sealed_case(layers_list[li]);
    }

    for (uint8_t force_l1 = 0; force_l1 <= 1; force_l1++) {
        total++;
        failures += run_streamout_no_overlap_case(force_l1);
    }

    if (failures != 0) {
        fprintf(stderr, "%d/%d cases failed\n", failures, total);
        return 1;
    }
    printf("PASS: %d/%d cases passed\n", total, total);
    return 0;
}
