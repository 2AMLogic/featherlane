#define _POSIX_C_SOURCE 200809L

#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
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

static void free_routings(CellMapping* m) {
    for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
        if(m->routings[i]) {
            if(m->routings[i]->steps) free_c(m->routings[i]->steps);
            free_c(m->routings[i]);
            m->routings[i] = NULL;
        }
    }
}

static uint8_t route_has_via(const Routing* r) {
    for(uint16_t i = 0; i < r->num_steps; i++) {
        if(r->steps[i].direction == DIR_UP || r->steps[i].direction == DIR_DOWN) return 1;
    }
    return 0;
}

static int run_case_followed_by_real_blockage_single_layer(void) {
    SCL scl;
    memset(&scl, 0, sizeof(scl));
    scl.cell_width = 1;
    scl.cell_height = 7;

    StandardCell drv_cell;
    StandardCell blk_cell;
    StandardCell snk_cell;
    memset(&drv_cell, 0, sizeof(drv_cell));
    memset(&blk_cell, 0, sizeof(blk_cell));
    memset(&snk_cell, 0, sizeof(snk_cell));

    drv_cell.name = "drv";
    drv_cell.widths[0] = 3;
    drv_cell.output_locs[0].x = 1;
    drv_cell.output_locs[0].y = 3;
    drv_cell.m2blockage[0] = 0x80 | 1;
    drv_cell.m2blockage_width[0] = 0;

    blk_cell.name = "blk";
    blk_cell.widths[0] = 4;
    blk_cell.m2blockage[0] = 0x80;
    blk_cell.m2blockage_width[0] = 4;

    snk_cell.name = "snk";
    snk_cell.widths[0] = 3;
    snk_cell.input_locs[0][0].x = 1;
    snk_cell.input_locs[0][0].y = 3;

    CellMapping drv;
    CellMapping blk;
    CellMapping snk;
    memset(&drv, 0, sizeof(drv));
    memset(&blk, 0, sizeof(blk));
    memset(&snk, 0, sizeof(snk));

    CellMapping* drv_outputs[1] = {&snk};

    drv.cell = &drv_cell;
    drv.x = 1;
    drv.y = 0;
    drv.wire_len = 1;
    drv.num_outputs = 1;
    drv.cell_outputs = drv_outputs;
    drv.next_node = &blk;

    blk.cell = &blk_cell;
    blk.x = 6;
    blk.y = 0;
    blk.wire_len = 2;
    blk.prev_node = &drv;
    blk.next_node = &snk;

    snk.cell = &snk_cell;
    snk.x = 14;
    snk.y = 0;
    snk.wire_len = 3;
    snk.cell_inputs[0] = &drv;
    snk.prev_node = &blk;

    Rect core_area = {.x = 0, .y = 0, .width = 20, .height = 1};
    PDN pdn = {.num_stripes = 0, .stripes = NULL};

    uint8_t rc = route(&drv, &scl, core_area, 1, 35, 18, 200, 30, 1, 0, &pdn);
    free_routings(&snk);
    if(rc == 0) {
        fprintf(stderr, "FAIL: single-layer route succeeded; following cell obstruction was skipped\n");
        return 1;
    }
    return 0;
}

static int run_case_followed_by_real_blockage_multilayer(void) {
    SCL scl;
    memset(&scl, 0, sizeof(scl));
    scl.cell_width = 1;
    scl.cell_height = 7;

    StandardCell drv_cell;
    StandardCell blk_cell;
    StandardCell snk_cell;
    memset(&drv_cell, 0, sizeof(drv_cell));
    memset(&blk_cell, 0, sizeof(blk_cell));
    memset(&snk_cell, 0, sizeof(snk_cell));

    drv_cell.name = "drv";
    drv_cell.widths[0] = 3;
    drv_cell.output_locs[0].x = 1;
    drv_cell.output_locs[0].y = 3;
    drv_cell.m2blockage[0] = 0x80 | 1;
    drv_cell.m2blockage_width[0] = 0;

    blk_cell.name = "blk";
    blk_cell.widths[0] = 4;
    blk_cell.m2blockage[0] = 0x80;
    blk_cell.m2blockage_width[0] = 4;

    snk_cell.name = "snk";
    snk_cell.widths[0] = 3;
    snk_cell.input_locs[0][0].x = 1;
    snk_cell.input_locs[0][0].y = 3;

    CellMapping drv;
    CellMapping blk;
    CellMapping snk;
    memset(&drv, 0, sizeof(drv));
    memset(&blk, 0, sizeof(blk));
    memset(&snk, 0, sizeof(snk));

    CellMapping* drv_outputs[1] = {&snk};

    drv.cell = &drv_cell;
    drv.x = 1;
    drv.y = 0;
    drv.wire_len = 1;
    drv.num_outputs = 1;
    drv.cell_outputs = drv_outputs;
    drv.next_node = &blk;

    blk.cell = &blk_cell;
    blk.x = 6;
    blk.y = 0;
    blk.wire_len = 2;
    blk.prev_node = &drv;
    blk.next_node = &snk;

    snk.cell = &snk_cell;
    snk.x = 14;
    snk.y = 0;
    snk.wire_len = 3;
    snk.cell_inputs[0] = &drv;
    snk.prev_node = &blk;

    Rect core_area = {.x = 0, .y = 0, .width = 20, .height = 1};
    PDN pdn = {.num_stripes = 0, .stripes = NULL};

    uint8_t rc = route(&drv, &scl, core_area, 3, 35, 18, 200, 30, 1, 0, &pdn);
    if(rc != 0) {
        fprintf(stderr, "FAIL: route() returned %u\n", rc);
        free_routings(&snk);
        return 1;
    }
    if(snk.routings[0] == NULL) {
        fprintf(stderr, "FAIL: sink input pin was not routed\n");
        return 1;
    }
    if(!route_has_via(snk.routings[0])) {
        fprintf(stderr, "FAIL: route did not via over following cell obstruction\n");
        free_routings(&snk);
        return 1;
    }
    free_routings(&snk);
    return 0;
}

static int run_case_zero_width_places_no_obstruction(void) {
    SCL scl;
    memset(&scl, 0, sizeof(scl));
    scl.cell_width = 1;
    scl.cell_height = 7;

    StandardCell drv_cell;
    StandardCell mid_cell;
    StandardCell snk_cell;
    memset(&drv_cell, 0, sizeof(drv_cell));
    memset(&mid_cell, 0, sizeof(mid_cell));
    memset(&snk_cell, 0, sizeof(snk_cell));

    drv_cell.name = "drv";
    drv_cell.widths[0] = 3;
    drv_cell.output_locs[0].x = 1;
    drv_cell.output_locs[0].y = 3;

    mid_cell.name = "mid";
    mid_cell.widths[0] = 4;
    mid_cell.m2blockage[0] = 0x80;
    mid_cell.m2blockage_width[0] = 0;

    snk_cell.name = "snk";
    snk_cell.widths[0] = 3;
    snk_cell.input_locs[0][0].x = 1;
    snk_cell.input_locs[0][0].y = 3;

    CellMapping drv;
    CellMapping mid;
    CellMapping snk;
    memset(&drv, 0, sizeof(drv));
    memset(&mid, 0, sizeof(mid));
    memset(&snk, 0, sizeof(snk));

    CellMapping* drv_outputs[1] = {&snk};

    drv.cell = &drv_cell;
    drv.x = 1;
    drv.y = 0;
    drv.wire_len = 1;
    drv.num_outputs = 1;
    drv.cell_outputs = drv_outputs;
    drv.next_node = &mid;

    mid.cell = &mid_cell;
    mid.x = 6;
    mid.y = 0;
    mid.wire_len = 2;
    mid.prev_node = &drv;
    mid.next_node = &snk;

    snk.cell = &snk_cell;
    snk.x = 14;
    snk.y = 0;
    snk.wire_len = 3;
    snk.cell_inputs[0] = &drv;
    snk.prev_node = &mid;

    Rect core_area = {.x = 0, .y = 0, .width = 20, .height = 1};
    PDN pdn = {.num_stripes = 0, .stripes = NULL};

    uint8_t rc = route(&drv, &scl, core_area, 1, 35, 18, 200, 30, 1, 0, &pdn);
    if(rc != 0) {
        fprintf(stderr, "FAIL: route() returned %u; zero-width blockage should not obstruct layer 0\n", rc);
        free_routings(&snk);
        return 1;
    }
    if(snk.routings[0] == NULL) {
        fprintf(stderr, "FAIL: sink input pin was not routed\n");
        return 1;
    }
    if(route_has_via(snk.routings[0])) {
        fprintf(stderr, "FAIL: unexpected via on single-layer route\n");
        free_routings(&snk);
        return 1;
    }
    free_routings(&snk);
    return 0;
}

static int run_with_timeout(const char* name, int (*fn)(void), int timeout_ms) {
    fflush(stdout);
    fflush(stderr);
    pid_t pid = fork();
    if(pid < 0) {
        perror("fork");
        return 1;
    }
    if(pid == 0) {
        _exit(fn());
    }

    int elapsed_ms = 0;
    int status = 0;
    struct timespec ts = {.tv_sec = 0, .tv_nsec = 10 * 1000 * 1000};
    while(elapsed_ms < timeout_ms) {
        pid_t w = waitpid(pid, &status, WNOHANG);
        if(w == pid) {
            if(WIFEXITED(status) && WEXITSTATUS(status) == 0) {
                fprintf(stderr, "PASS: %s\n", name);
                return 0;
            }
            fprintf(stderr, "FAIL: %s (status=%d)\n", name, status);
            return 1;
        }
        if(w < 0) {
            perror("waitpid");
            kill(pid, SIGKILL);
            waitpid(pid, NULL, 0);
            return 1;
        }
        nanosleep(&ts, NULL);
        elapsed_ms += 10;
    }

    kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);
    fprintf(stderr, "FAIL: %s hung (timed out after %d ms)\n", name, timeout_ms);
    return 1;
}

int main(void) {
    int failed = 0;
    failed |= run_with_timeout("zero_width_blockage_followed_by_real_blockage_single_layer", run_case_followed_by_real_blockage_single_layer, 2000);
    failed |= run_with_timeout("zero_width_blockage_followed_by_real_blockage_multilayer", run_case_followed_by_real_blockage_multilayer, 2000);
    failed |= run_with_timeout("zero_width_blockage_places_no_obstruction", run_case_zero_width_places_no_obstruction, 2000);
    return failed;
}
