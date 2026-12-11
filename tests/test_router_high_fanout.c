#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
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

extern uint32_t r_count_unrouted_inputs(CellMapping* placements);

static void step_pos(uint8_t dir, int32_t* x, int32_t* y, int32_t* layer) {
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

static int verify_connectivity(
    CellMapping* driver,
    CellMapping* sinks,
    uint16_t num_sinks,
    SCL* scl,
    Rect core_area,
    uint8_t num_layers
) {
    uint32_t w = core_area.width * scl->cell_width;
    uint32_t h = core_area.height * scl->cell_height;
    size_t total = (size_t)w * (size_t)h * (size_t)num_layers;
    uint8_t* wire = (uint8_t*)calloc(total, 1);
    uint8_t* visited = (uint8_t*)calloc(total, 1);
    uint32_t* queue = (uint32_t*)malloc(total * sizeof(uint32_t));
    if(!wire || !visited || !queue) {
        free(wire);
        free(visited);
        free(queue);
        fprintf(stderr, "OOM in connectivity verifier\n");
        return 1;
    }

    Point src_off = r_effective_output_loc(driver, scl);
    int32_t src_x = (int32_t)driver->x + src_off.x;
    int32_t src_y = (int32_t)driver->y + src_off.y;
    wire[(size_t)src_y * w + (size_t)src_x] = 1;

    for(uint16_t i = 0; i < num_sinks; i++) {
        Routing* r = sinks[i].routings[0];
        if(r == NULL || r->num_steps == 0) {
            fprintf(stderr, "sink %u has missing or empty routing\n", i);
            free(wire);
            free(visited);
            free(queue);
            return 1;
        }
        Point in_off = r_effective_input_loc(&sinks[i], scl, 0);
        int32_t x = (int32_t)sinks[i].x + in_off.x;
        int32_t y = (int32_t)sinks[i].y + in_off.y;
        int32_t layer = 0;
        if(x < 0 || y < 0 || x >= (int32_t)w || y >= (int32_t)h) {
            fprintf(stderr, "sink %u pin out of bounds (%d, %d)\n", i, x, y);
            free(wire);
            free(visited);
            free(queue);
            return 1;
        }
        wire[(size_t)y * w + (size_t)x] = 1;
        for(uint16_t s = 0; s < r->num_steps; s++) {
            for(uint16_t k = 0; k < r->steps[s].len; k++) {
                step_pos(r->steps[s].direction, &x, &y, &layer);
                if(x < 0 || y < 0 || layer < 0 || x >= (int32_t)w || y >= (int32_t)h || layer >= (int32_t)num_layers) {
                    fprintf(stderr, "sink %u route out of bounds at (%d, %d, %d)\n", i, x, y, layer);
                    free(wire);
                    free(visited);
                    free(queue);
                    return 1;
                }
                wire[((size_t)layer * h + (size_t)y) * w + (size_t)x] = 1;
            }
        }
    }

    size_t head = 0;
    size_t tail = 0;
    uint32_t start = (uint32_t)((size_t)src_y * w + (size_t)src_x);
    visited[start] = 1;
    queue[tail++] = start;

    while(head < tail) {
        uint32_t idx = queue[head++];
        uint32_t layer = idx / (w * h);
        uint32_t rem = idx % (w * h);
        uint32_t y = rem / w;
        uint32_t x = rem % w;

        int32_t nx[6] = {(int32_t)x, (int32_t)x, (int32_t)x + 1, (int32_t)x - 1, (int32_t)x, (int32_t)x};
        int32_t ny[6] = {(int32_t)y + 1, (int32_t)y - 1, (int32_t)y, (int32_t)y, (int32_t)y, (int32_t)y};
        int32_t nl[6] = {(int32_t)layer, (int32_t)layer, (int32_t)layer, (int32_t)layer, (int32_t)layer + 1, (int32_t)layer - 1};
        for(int d = 0; d < 6; d++) {
            if(nx[d] < 0 || ny[d] < 0 || nl[d] < 0) continue;
            if(nx[d] >= (int32_t)w || ny[d] >= (int32_t)h || nl[d] >= (int32_t)num_layers) continue;
            uint32_t nidx = (uint32_t)(((size_t)nl[d] * h + (size_t)ny[d]) * w + (size_t)nx[d]);
            if(wire[nidx] && !visited[nidx]) {
                visited[nidx] = 1;
                queue[tail++] = nidx;
            }
        }
    }

    int rc = 0;
    for(uint16_t i = 0; i < num_sinks; i++) {
        Point in_off = r_effective_input_loc(&sinks[i], scl, 0);
        uint32_t x = sinks[i].x + (uint32_t)in_off.x;
        uint32_t y = sinks[i].y + (uint32_t)in_off.y;
        uint32_t idx = y * w + x;
        if(!visited[idx]) {
            fprintf(stderr, "sink %u at (%u, %u) is not electrically connected to driver\n", i, x, y);
            rc = 1;
            break;
        }
    }

    free(wire);
    free(visited);
    free(queue);
    return rc;
}

static int run_case(
    const char* name,
    uint16_t num_sinks,
    uint8_t fast_and_ugly,
    int seed_adjacent_idx,
    int flanked_idx
) {
    SCL scl;
    memset(&scl, 0, sizeof(scl));
    scl.cell_width = 1;
    scl.cell_height = 7;

    StandardCell drv_cell;
    memset(&drv_cell, 0, sizeof(drv_cell));
    drv_cell.name = "drv";
    drv_cell.widths[0] = 4;
    drv_cell.output_locs[0].x = 2;
    drv_cell.output_locs[0].y = 3;

    StandardCell snk_cell;
    memset(&snk_cell, 0, sizeof(snk_cell));
    snk_cell.name = "snk";
    snk_cell.widths[0] = 4;
    snk_cell.num_inputs = 1;
    snk_cell.input_locs[0][0].x = 1;
    snk_cell.input_locs[0][0].y = 3;

    StandardCell blk_cell;
    memset(&blk_cell, 0, sizeof(blk_cell));
    blk_cell.name = "blk";
    blk_cell.widths[0] = 1;
    blk_cell.m2blockage[0] = 0x80;
    blk_cell.m2blockage_width[0] = 1;

    CellMapping driver;
    memset(&driver, 0, sizeof(driver));
    driver.cell = &drv_cell;
    driver.x = 2;
    driver.y = 1;
    driver.num_outputs = num_sinks;
    driver.cell_outputs = (CellMapping**)calloc(num_sinks, sizeof(CellMapping*));

    CellMapping* sinks = (CellMapping*)calloc(num_sinks, sizeof(CellMapping));
    CellMapping blockers[2];
    memset(blockers, 0, sizeof(blockers));
    int num_blockers = 0;

    if(!driver.cell_outputs || !sinks) {
        fprintf(stderr, "%s: OOM\n", name);
        free(driver.cell_outputs);
        free(sinks);
        return 1;
    }

    CellMapping* tail = &driver;
    uint32_t slot = 0;
    for(uint16_t i = 0; i < num_sinks; i++) {
        sinks[i].cell = &snk_cell;
        sinks[i].cell_inputs[0] = &driver;
        driver.cell_outputs[i] = &sinks[i];

        if(i == 0 && seed_adjacent_idx > 0) {
            sinks[i].x = 5;
            sinks[i].y = 1;
        }else if((int)i == seed_adjacent_idx) {
            sinks[i].x = 6;
            sinks[i].y = 1;
        }else {
            uint32_t row = 2 + (slot / 28);
            uint32_t col = slot % 28;
            sinks[i].x = 4 + col * 5;
            sinks[i].y = row;
            slot++;
        }

        tail->next_node = &sinks[i];
        sinks[i].prev_node = tail;
        tail = &sinks[i];
    }

    if(flanked_idx >= 0 && flanked_idx < (int)num_sinks) {
        uint32_t pin_x = sinks[flanked_idx].x + 1;
        uint32_t row_y = sinks[flanked_idx].y;
        blockers[0].cell = &blk_cell;
        blockers[0].x = pin_x - 1;
        blockers[0].y = row_y;
        blockers[1].cell = &blk_cell;
        blockers[1].x = pin_x + 1;
        blockers[1].y = row_y;
        num_blockers = 2;
        for(int b = 0; b < num_blockers; b++) {
            tail->next_node = &blockers[b];
            blockers[b].prev_node = tail;
            tail = &blockers[b];
        }
    }

    Rect core_area = {.x = 0, .y = 0, .width = 160, .height = 18};
    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    uint8_t num_layers = 3;

    uint8_t rc = route(&driver, &scl, core_area, num_layers, 35, 18, 200, 30, 1, fast_and_ugly, &pdn);
    int fail = 0;
    if(rc != 0) {
        fprintf(stderr, "%s: route() returned %u\n", name, rc);
        fail = 1;
    }
    if(!fail) {
        uint32_t unrouted = r_count_unrouted_inputs(&driver);
        if(unrouted != 0) {
            fprintf(stderr, "%s: %u unrouted inputs\n", name, unrouted);
            fail = 1;
        }
    }
    if(!fail && seed_adjacent_idx > 0 && seed_adjacent_idx < (int)num_sinks) {
        Routing* r = sinks[seed_adjacent_idx].routings[0];
        if(!r || r->num_steps != 1 || r->steps[0].len != 1 || r->steps[0].direction != DIR_WEST) {
            fprintf(stderr, "%s: expected 1-step seeded route for sink %d\n", name, seed_adjacent_idx);
            fail = 1;
        }
    }
    if(!fail && flanked_idx >= 0 && flanked_idx < (int)num_sinks) {
        Routing* r = sinks[flanked_idx].routings[0];
        uint8_t d = r ? r->steps[0].direction : 0;
        if(d != DIR_NORTH && d != DIR_SOUTH && d != DIR_UP) {
            fprintf(stderr, "%s: flanked sink %d routed unexpectedly via dir %u\n", name, flanked_idx, d);
            fail = 1;
        }
    }
    if(!fail) {
        if(verify_connectivity(&driver, sinks, num_sinks, &scl, core_area, num_layers) != 0) {
            fprintf(stderr, "%s: connectivity verification failed\n", name);
            fail = 1;
        }
    }

    for(uint16_t i = 0; i < num_sinks; i++) {
        if(sinks[i].routings[0]) {
            free_c(sinks[i].routings[0]->steps);
            free_c(sinks[i].routings[0]);
        }
    }
    free(driver.cell_outputs);
    free(sinks);
    return fail;
}

static int run_isolated(
    const char* name,
    uint16_t num_sinks,
    uint8_t fast_and_ugly,
    int seed_adjacent_idx,
    int flanked_idx,
    unsigned int timeout_s
) {
    fflush(stdout);
    fflush(stderr);
    pid_t pid = fork();
    if(pid < 0) {
        perror("fork");
        return 1;
    }
    if(pid == 0) {
        alarm(timeout_s);
        int rc = run_case(name, num_sinks, fast_and_ugly, seed_adjacent_idx, flanked_idx);
        _exit(rc);
    }
    int status = 0;
    if(waitpid(pid, &status, 0) < 0) {
        perror("waitpid");
        return 1;
    }
    if(WIFSIGNALED(status)) {
        fprintf(stderr, "FAIL %s: killed by signal %d (timeout/hang or crash)\n", name, WTERMSIG(status));
        return 1;
    }
    if(!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        fprintf(stderr, "FAIL %s: exit %d\n", name, WIFEXITED(status) ? WEXITSTATUS(status) : -1);
        return 1;
    }
    printf("PASS %s\n", name);
    return 0;
}

int main(void) {
    verbose_logging = 0;
    int failures = 0;
    failures += run_isolated("fanout_255_wrap", 255, 0, -1, -1, 15);
    failures += run_isolated("fanout_256_hang_and_seed_0xff", 256, 0, 255, -1, 15);
    failures += run_isolated("fanout_300_truncation_and_seed_256", 300, 0, 256, 260, 15);
    failures += run_isolated("fanout_260_fast_mode", 260, 1, 255, -1, 15);
    if(failures) {
        fprintf(stderr, "%d test(s) failed\n", failures);
        return 1;
    }
    printf("All high-fanout router tests passed.\n");
    return 0;
}
