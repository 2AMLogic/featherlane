#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../node.h"
#include "../logic.h"
#include "../techmap.h"
#include "../pdn.h"
#include "../placer.h"
#include "../router.h"

uint8_t r_try_expand(RoutingGrid* layers, uint8_t num_layers, uint8_t direction, WavefrontCell source, cost_t cost, RoutingTarget* target_list, uint16_t num_targets, WavefrontCell* wavefront, uint32_t* wavefront_size_p, WavefrontCell* match_out, Point routing_source, cost_t pin_penalty, cost_t against_target_penalty);

static GridCell get_cell(RoutingGrid* grid, uint32_t x, uint32_t y) {
    return grid->grid[y * grid->width + x];
}

static void init_grid(RoutingGrid* grid, uint32_t width, uint32_t height) {
    grid->width = width;
    grid->height = height;
    grid->total_cells = width * height;
    grid->grid = calloc(grid->total_cells, sizeof(GridCell));
    if(!grid->grid) {
        fprintf(stderr, "OOM\n");
        exit(2);
    }
}

static void check_sorted(const char* name, RoutingGrid* layers, WavefrontCell* wf, uint32_t size) {
    for(uint32_t i = 1; i < size; i++) {
        GridCell prev = get_cell(layers + wf[i - 1].layer, wf[i - 1].x, wf[i - 1].y);
        GridCell curr = get_cell(layers + wf[i].layer, wf[i].x, wf[i].y);
        if(prev.cost < curr.cost) {
            fprintf(stderr, "FAIL [%s]: wavefront out of descending order at index %u: prev=%u < curr=%u\n",
                    name, i, (unsigned)prev.cost, (unsigned)curr.cost);
            fprintf(stderr, "  costs:");
            for(uint32_t k = 0; k < size; k++) {
                GridCell c = get_cell(layers + wf[k].layer, wf[k].x, wf[k].y);
                fprintf(stderr, " %u", (unsigned)c.cost);
            }
            fprintf(stderr, "\n");
            exit(1);
        }
    }
}

static void insert_cell(RoutingGrid* layers, uint8_t num_layers, WavefrontCell* wf, uint32_t* wf_size, uint8_t layer, uint16_t x, uint16_t y, cost_t cost) {
    WavefrontCell src = { .x = (uint32_t)(x - 1), .y = y, .layer = layer };
    Point routing_source = { .x = 0, .y = 0 };
    uint8_t rc = r_try_expand(layers, num_layers, DIR_EAST, src, cost, NULL, 0, wf, wf_size, NULL, routing_source, 0, 0);
    if(rc != 0) {
        fprintf(stderr, "FAIL: r_try_expand returned %u for L%u (%u,%u) cost=%u\n", (unsigned)rc, (unsigned)layer, x, y, (unsigned)cost);
        exit(1);
    }
}

static void test_issue7_repro(void) {
    RoutingGrid layers[1];
    init_grid(&layers[0], 64, 64);

    WavefrontCell wf[32];
    uint32_t wf_size = 0;

    const cost_t initial[8] = { 20, 18, 16, 14, 12, 10, 8, 6 };
    for(uint32_t i = 0; i < 8; i++) {
        insert_cell(layers, 1, wf, &wf_size, 0, (uint16_t)(2 + i * 2), 4, initial[i]);
    }
    check_sorted("issue7_initial", layers, wf, wf_size);

    insert_cell(layers, 1, wf, &wf_size, 0, 30, 4, 15);
    if(wf_size != 9) {
        fprintf(stderr, "FAIL [issue7]: expected wf_size=9, got %u\n", wf_size);
        exit(1);
    }
    check_sorted("issue7_after_15", layers, wf, wf_size);

    const cost_t expected[9] = { 20, 18, 16, 15, 14, 12, 10, 8, 6 };
    for(uint32_t i = 0; i < 9; i++) {
        GridCell c = get_cell(&layers[0], wf[i].x, wf[i].y);
        if(c.cost != expected[i]) {
            fprintf(stderr, "FAIL [issue7]: index %u expected cost %u, got %u\n",
                    i, (unsigned)expected[i], (unsigned)c.cost);
            exit(1);
        }
    }
    free(layers[0].grid);
}

static void test_exhaustive_probes(const char* name, const cost_t* initial, uint32_t n_init, cost_t min_probe, cost_t max_probe) {
    for(cost_t probe = min_probe; probe <= max_probe; probe++) {
        RoutingGrid layers[1];
        init_grid(&layers[0], 128, 64);

        WavefrontCell wf[64];
        uint32_t wf_size = 0;

        for(uint32_t i = 0; i < n_init; i++) {
            insert_cell(layers, 1, wf, &wf_size, 0, (uint16_t)(2 + i * 2), 4, initial[i]);
        }
        check_sorted(name, layers, wf, wf_size);

        insert_cell(layers, 1, wf, &wf_size, 0, 100, 4, probe);
        if(wf_size != n_init + 1) {
            fprintf(stderr, "FAIL [%s probe=%u]: expected wf_size=%u, got %u\n",
                    name, (unsigned)probe, n_init + 1, wf_size);
            exit(1);
        }
        check_sorted(name, layers, wf, wf_size);

        uint32_t expected_idx = n_init;
        for(uint32_t i = 0; i < n_init; i++) {
            if(initial[i] < probe) {
                expected_idx = i;
                break;
            }
        }
        if(wf[expected_idx].x != 100 || wf[expected_idx].y != 4) {
            fprintf(stderr, "FAIL [%s probe=%u]: expected inserted cell at index %u\n",
                    name, (unsigned)probe, expected_idx);
            exit(1);
        }
        free(layers[0].grid);
    }
}

static void test_boundaries_and_duplicates(void) {
    const cost_t size8[8] = { 20, 18, 16, 14, 12, 10, 8, 6 };
    const cost_t size9[9] = { 22, 20, 18, 16, 14, 12, 10, 8, 6 };
    const cost_t size16[16] = { 32, 30, 28, 26, 24, 22, 20, 18, 16, 14, 12, 10, 8, 6, 4, 2 };
    const cost_t all_equal[8] = { 10, 10, 10, 10, 10, 10, 10, 10 };
    const cost_t dups[10] = { 20, 15, 15, 15, 15, 10, 10, 5, 5, 5 };

    test_exhaustive_probes("size8", size8, 8, 1, 25);
    test_exhaustive_probes("size9", size9, 9, 1, 26);
    test_exhaustive_probes("size16", size16, 16, 1, 35);
    test_exhaustive_probes("all_equal", all_equal, 8, 8, 12);
    test_exhaustive_probes("duplicates", dups, 10, 1, 25);
}

static void test_sequence_and_reexpand(void) {
    RoutingGrid layers[3];
    for(uint8_t l = 0; l < 3; l++) init_grid(&layers[l], 128, 128);

    WavefrontCell wf[512];
    uint32_t wf_size = 0;

    uint32_t state = 0x12345678u;
    for(uint32_t i = 0; i < 200; i++) {
        state = state * 1664525u + 1013904223u;
        cost_t c = (cost_t)((state >> 16) % 80u) + 10u;
        uint8_t l = (uint8_t)(i % 3u);
        uint16_t x = (uint16_t)(2 + (i % 40) * 2);
        uint16_t y = (uint16_t)(2 + (i / 40) * 2);
        insert_cell(layers, 3, wf, &wf_size, l, x, y, c);
        check_sorted("sequence_insert", layers, wf, wf_size);
    }

    for(uint32_t i = 0; i < 30; i++) {
        uint8_t l = (uint8_t)(i % 3u);
        uint16_t x = (uint16_t)(2 + (i % 40) * 2);
        uint16_t y = (uint16_t)(2 + (i / 40) * 2);
        GridCell cur = get_cell(&layers[l], x, y);
        if(cur.cost > 2) {
            insert_cell(layers, 3, wf, &wf_size, l, x, y, cur.cost - 2);
            check_sorted("sequence_reexpand", layers, wf, wf_size);
        }
    }

    cost_t last_popped = 0;
    while(wf_size > 0) {
        WavefrontCell top = wf[--wf_size];
        cost_t c = get_cell(layers + top.layer, top.x, top.y).cost;
        if(c < last_popped) {
            fprintf(stderr, "FAIL [pop_order]: popped cost %u < previous popped %u\n",
                    (unsigned)c, (unsigned)last_popped);
            exit(1);
        }
        last_popped = c;
    }

    for(uint8_t l = 0; l < 3; l++) free(layers[l].grid);
}

int main(void) {
    test_issue7_repro();
    test_boundaries_and_duplicates();
    test_sequence_and_reexpand();
    printf("PASS: wavefront binary search insertion\n");
    return 0;
}
