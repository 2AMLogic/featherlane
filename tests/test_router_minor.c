#define _POSIX_C_SOURCE 200809L

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#ifdef VISUALIZE
#include <png.h>
#endif

#include "../logger.h"
#include "../dynmem.h"
#include "../logic.h"
#include "../techmap.h"
#include "../utils.h"
#include "../stdbridge.h"
#include "../pdn.h"
#include "../placer.h"
#include "../router.h"
#include "../streamout.h"

void r_visualize_routing(Rect routing_area, SCL* scl, CellMapping* placements, uint32_t file_no, uint8_t num_layers, PDN* pdn);

#ifdef VISUALIZE
uint32_t p_get_color(float temperature) {
    (void)temperature;
    return 0x008080;
}
#endif

static uint32_t g_alloc_calls = 0;
static uint32_t g_fail_on_call = 0;
static int32_t g_live_allocs = 0;

static void alloc_reset(uint32_t fail_on_call) {
    g_alloc_calls = 0;
    g_fail_on_call = fail_on_call;
    g_live_allocs = 0;
}

void* malloc_c(uint32_t size) {
    g_alloc_calls++;
    if (g_fail_on_call != 0 && g_alloc_calls == g_fail_on_call) {
        return NULL;
    }
    void* p = malloc(size ? size : 1);
    if (p) {
        g_live_allocs++;
    }
    return p;
}

void free_c(const void* ptr) {
    if (ptr) {
        g_live_allocs--;
        free((void*)ptr);
    }
}

void dynmem_reset(void) {}
void dynmem_mark(void) {}
void dynmem_clean(void) {}
void dynmem_stat(void) {}

static int begin_capture(int* saved_stdout, FILE** tmp_out) {
    fflush(stdout);
    *tmp_out = tmpfile();
    if (!*tmp_out) return -1;
    *saved_stdout = dup(STDOUT_FILENO);
    if (*saved_stdout < 0) {
        fclose(*tmp_out);
        *tmp_out = NULL;
        return -1;
    }
    if (dup2(fileno(*tmp_out), STDOUT_FILENO) < 0) {
        close(*saved_stdout);
        fclose(*tmp_out);
        *tmp_out = NULL;
        return -1;
    }
    return 0;
}

static void end_capture(int saved_stdout, FILE* tmp_out, char* buf, size_t buf_size) {
    fflush(stdout);
    dup2(saved_stdout, STDOUT_FILENO);
    close(saved_stdout);
    rewind(tmp_out);
    size_t n = fread(buf, 1, buf_size - 1, tmp_out);
    buf[n] = '\0';
    fclose(tmp_out);
}

static void init_basic_scl(SCL* scl, StandardCell* cell, const char* name, uint8_t width) {
    memset(scl, 0, sizeof(*scl));
    memset(cell, 0, sizeof(*cell));
    cell->name = (char*)name;
    cell->widths[0] = width;
    cell->size_options[0] = 1;
    scl->cells = cell;
    scl->num_cells = 1;
    scl->cell_width = 1;
    scl->cell_height = 7;
}

static int run_null_alloc_child(uint32_t fail_call) {
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        SCL scl;
        StandardCell cell;
        init_basic_scl(&scl, &cell, "inv_", 4);
        CellMapping head;
        memset(&head, 0, sizeof(head));
        head.cell = &cell;
        PDN pdn = {.num_stripes = 0, .stripes = NULL};
        Rect core = {.x = 0, .y = 0, .width = 10, .height = 4};

        int saved_out = -1;
        FILE* tmp_out = NULL;
        char outbuf[8192];
        if (begin_capture(&saved_out, &tmp_out) != 0) _exit(90);

        alloc_reset(fail_call);
        uint8_t rc = route(&head, &scl, core, 3, 35, 18, 200, 30, 1, 0, &pdn);
        int32_t leaks = g_live_allocs;

        end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));

        if (rc != 1) _exit(10);
        if (leaks != 0) _exit(11);
        if (strstr(outbuf, "Failed to allocate memory for routing grid") == NULL) _exit(12);
        _exit(0);
    }

    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return -1;
    if (!WIFEXITED(status)) return -2;
    return WEXITSTATUS(status);
}

static int test_memset_after_null_check(void) {
    int rc1 = run_null_alloc_child(2);
    if (rc1 != 0) {
        fprintf(stderr, "FAIL test_memset_after_null_check (layers[0].grid NULL): status=%d\n", rc1);
        return 1;
    }
    int rc2 = run_null_alloc_child(3);
    if (rc2 != 0) {
        fprintf(stderr, "FAIL test_memset_after_null_check (layers[1].grid NULL): status=%d\n", rc2);
        return 1;
    }
    printf("PASS test_memset_after_null_check\n");
    return 0;
}

static int test_wavefront_freed_on_success(void) {
    SCL scl;
    StandardCell cell;
    init_basic_scl(&scl, &cell, "buf_", 4);
    cell.input_locs[0][0] = (Point){.x = 1, .y = 3};
    cell.output_locs[0] = (Point){.x = 3, .y = 3};

    CellMapping head, src, dst;
    memset(&head, 0, sizeof(head));
    memset(&src, 0, sizeof(src));
    memset(&dst, 0, sizeof(dst));

    head.cell = &cell;
    head.x = 0;
    head.y = 0;
    head.next_node = &src;

    src.cell = &cell;
    src.x = 1;
    src.y = 1;
    src.prev_node = &head;
    src.next_node = &dst;
    CellMapping* src_outs[1] = {&dst};
    src.cell_outputs = src_outs;
    src.num_outputs = 1;

    dst.cell = &cell;
    dst.x = 8;
    dst.y = 1;
    dst.prev_node = &src;
    dst.cell_inputs[0] = &src;

    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    Rect core = {.x = 0, .y = 0, .width = 20, .height = 4};

    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[16384];
    if (begin_capture(&saved_out, &tmp_out) != 0) return 1;

    alloc_reset(0);
    uint8_t rc = route(&head, &scl, core, 3, 35, 18, 200, 30, 1, 0, &pdn);
    if (dst.routings[0]) {
        free_c(dst.routings[0]->steps);
        free_c(dst.routings[0]);
        dst.routings[0] = NULL;
    }
    int32_t leaks = g_live_allocs;

    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));

    if (rc != 0) {
        fprintf(stderr, "FAIL test_wavefront_freed_on_success: route returned %u\n", rc);
        return 1;
    }
    if (leaks != 0) {
        fprintf(stderr, "FAIL test_wavefront_freed_on_success: leaked %d allocations\n", leaks);
        return 1;
    }
    printf("PASS test_wavefront_freed_on_success\n");
    return 0;
}

static int run_backtrace_error_case(uint8_t with_blockage, const char* expected_msg) {
    SCL scl;
    StandardCell src_cell, dst_cell;
    init_basic_scl(&scl, &src_cell, "src_", 4);
    memset(&dst_cell, 0, sizeof(dst_cell));
    dst_cell.name = "dst_";
    dst_cell.widths[0] = 4;
    dst_cell.size_options[0] = 1;

    src_cell.output_locs[0] = (Point){.x = 0, .y = 0};
    if (with_blockage) {
        src_cell.m2blockage[0] = 0x80;
        src_cell.m2blockage_width[0] = 1;
    }
    dst_cell.input_locs[0][0] = (Point){.x = 1, .y = 0};

    CellMapping head, src, dst;
    memset(&head, 0, sizeof(head));
    memset(&src, 0, sizeof(src));
    memset(&dst, 0, sizeof(dst));

    head.cell = &dst_cell;
    head.x = 0;
    head.y = 0;
    head.next_node = &src;

    src.cell = &src_cell;
    src.x = 4;
    src.y = 2;
    src.prev_node = &head;
    src.next_node = &dst;
    CellMapping* src_outs[1] = {&dst};
    src.cell_outputs = src_outs;
    src.num_outputs = 1;

    dst.cell = &dst_cell;
    dst.x = 4;
    dst.y = 2;
    dst.prev_node = &src;
    dst.cell_inputs[0] = &src;

    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    Rect core = {.x = 0, .y = 0, .width = 16, .height = 4};

    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[16384];
    if (begin_capture(&saved_out, &tmp_out) != 0) return 1;

    alloc_reset(0);
    uint8_t rc = route(&head, &scl, core, 3, 35, 18, 200, 30, 1, 0, &pdn);
    int32_t leaks = g_live_allocs;

    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));

    if (rc != 1) {
        fprintf(stderr, "FAIL backtrace case (%s): expected rc=1, got %u\n", expected_msg, rc);
        return 1;
    }
    if (strstr(outbuf, expected_msg) == NULL) {
        fprintf(stderr, "FAIL backtrace case (%s): expected error not logged\n", expected_msg);
        return 1;
    }
    if (strstr(outbuf, "Failed to allocate memory for routing grid") != NULL) {
        fprintf(stderr, "FAIL backtrace case (%s): misleading alloc error logged\n", expected_msg);
        return 1;
    }
    if (dst.routings[0] != NULL) {
        fprintf(stderr, "FAIL backtrace case (%s): routing pointer left attached on failure\n", expected_msg);
        return 1;
    }
    if (leaks != 0) {
        fprintf(stderr, "FAIL backtrace case (%s): leaked %d allocations\n", expected_msg, leaks);
        return 1;
    }
    return 0;
}

static int test_backtrace_errors_no_leak(void) {
    if (run_backtrace_error_case(0, "Got stuck during backtrace") != 0) return 1;
    if (run_backtrace_error_case(1, "Ran into obstruction during backtrace") != 0) return 1;
    printf("PASS test_backtrace_errors_no_leak\n");
    return 0;
}

static int run_bounds_case(uint32_t src_x, uint32_t src_y, Point src_out_loc,
                           uint32_t dst_grid_x, uint32_t dst_grid_y, uint8_t dst_in_placements,
                           const char* expected_msg) {
    SCL scl;
    StandardCell head_cell, src_cell, dst_cell;
    init_basic_scl(&scl, &head_cell, "head_", 1);

    memset(&src_cell, 0, sizeof(src_cell));
    src_cell.name = "src_";
    src_cell.widths[0] = 1;
    src_cell.size_options[0] = 1;
    src_cell.output_locs[0] = src_out_loc;

    memset(&dst_cell, 0, sizeof(dst_cell));
    dst_cell.name = "dst_";
    dst_cell.widths[0] = 1;
    dst_cell.size_options[0] = 1;
    dst_cell.input_locs[0][0] = (Point){.x = 1, .y = 1};

    CellMapping head, src, dst;
    memset(&head, 0, sizeof(head));
    memset(&src, 0, sizeof(src));
    memset(&dst, 0, sizeof(dst));

    head.cell = &head_cell;
    head.x = 0;
    head.y = 0;
    head.next_node = &src;

    src.cell = &src_cell;
    src.x = src_x;
    src.y = src_y;
    src.prev_node = &head;
    CellMapping* src_outs[1] = {&dst};
    src.cell_outputs = src_outs;
    src.num_outputs = 1;

    dst.cell = &dst_cell;
    dst.x = dst_grid_x;
    dst.y = dst_grid_y;
    dst.cell_inputs[0] = &src;
    if (dst_in_placements) {
        src.next_node = &dst;
        dst.prev_node = &src;
    }

    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    Rect core = {.x = 0, .y = 0, .width = 10, .height = 5};

    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[16384];
    if (begin_capture(&saved_out, &tmp_out) != 0) return 1;

    alloc_reset(0);
    uint8_t rc = route(&head, &scl, core, 3, 35, 18, 200, 30, 1, 0, &pdn);
    int32_t leaks = g_live_allocs;

    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));

    if (rc != 1) {
        fprintf(stderr, "FAIL bounds case (%s): expected rc=1, got %u\n", expected_msg, rc);
        return 1;
    }
    if (strstr(outbuf, expected_msg) == NULL) {
        fprintf(stderr, "FAIL bounds case (%s): expected \"%s\"\n", expected_msg, expected_msg);
        return 1;
    }
    if (strstr(outbuf, "Unable to find connection") != NULL) {
        fprintf(stderr, "FAIL bounds case (%s): fell through to search\n", expected_msg);
        return 1;
    }
    if (leaks != 0) {
        fprintf(stderr, "FAIL bounds case (%s): leaked %d allocations\n", expected_msg, leaks);
        return 1;
    }
    return 0;
}

static int test_bounds_check_against_routing_area(void) {
    if (run_bounds_case(1, 0, (Point){.x = 1, .y = 1}, 12, 7, 0, "Routing target is outside of layout area") != 0) return 1;
    if (run_bounds_case(1, 0, (Point){.x = 1, .y = 1}, 2, 36, 0, "Routing target is outside of layout area") != 0) return 1;
    if (run_bounds_case(9, 0, (Point){.x = 2, .y = 1}, 1, 2, 1, "Routing source is outside of layout area") != 0) return 1;
    if (run_bounds_case(1, 4, (Point){.x = 1, .y = 8}, 1, 2, 1, "Routing source is outside of layout area") != 0) return 1;
    printf("PASS test_bounds_check_against_routing_area\n");
    return 0;
}

static void init_axis_pin_fixture(SCL* scl, StandardCell* c_x0, StandardCell* c_y0, StandardCell* c_none,
                                  CellMapping* m1, CellMapping* m2, CellMapping* m3) {
    init_basic_scl(scl, c_x0, "cell_x0_", 4);
    c_x0->output_locs[0] = (Point){.x = 0, .y = 3};

    memset(c_y0, 0, sizeof(*c_y0));
    c_y0->name = "cell_y0_";
    c_y0->widths[0] = 4;
    c_y0->size_options[0] = 1;
    c_y0->output_locs[0] = (Point){.x = 3, .y = 0};

    memset(c_none, 0, sizeof(*c_none));
    c_none->name = "cell_none_";
    c_none->widths[0] = 4;
    c_none->size_options[0] = 1;
    c_none->output_locs[0] = (Point){.x = 0, .y = 0};

    memset(m1, 0, sizeof(*m1));
    memset(m2, 0, sizeof(*m2));
    memset(m3, 0, sizeof(*m3));

    m1->cell = c_x0;
    m1->x = 2;
    m1->y = 0;
    m1->next_node = m2;

    m2->cell = c_y0;
    m2->x = 10;
    m2->y = 0;
    m2->prev_node = m1;
    m2->next_node = m3;

    m3->cell = c_none;
    m3->x = 18;
    m3->y = 0;
    m3->prev_node = m2;
}

static int test_streamout_axis_output_pins(void) {
    SCL scl;
    StandardCell c_x0, c_y0, c_none;
    CellMapping m1, m2, m3;
    init_axis_pin_fixture(&scl, &c_x0, &c_y0, &c_none, &m1, &m2, &m3);

    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    Rect core = {.x = 0, .y = 0, .width = 24, .height = 2};

    const char* layer_names[3] = {"metal2", "metal3", "metal4"};
    const char* via_names[2] = {"via2", "via3"};
    StreamoutOpts opts = {
        .cell_size_units = {.x = 0, .y = 0, .width = 112, .height = 784},
        .magscale = 10,
        .magic_li_name = "metal1",
        .magic_contact_name = "via1",
        .magic_layer_names = layer_names,
        .magic_via_names = via_names,
        .routing_width = 112,
        .routing_height = 112,
        .track_width = 56,
        .track_height = 56,
        .via_width = 56,
        .contact_width = 52,
        .via_eol_enclosure = 12,
        .via_enclosure = 56,
        .cell_overhang = {-86, -86, 86, 86},
        .vdd_name = "VDD",
        .vss_name = "VSS",
        .num_layers = 3
    };

    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[8192];
    if (begin_capture(&saved_out, &tmp_out) != 0) return 1;
    uint8_t rc = streamout(&m1, &scl, core, &pdn, opts, "axis_pins.mag", NULL);
    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));

    if (rc != 0) {
        fprintf(stderr, "FAIL test_streamout_axis_output_pins: streamout returned %u\n", rc);
        return 1;
    }

    FILE* f = fopen("axis_pins.mag", "r");
    if (!f) {
        fprintf(stderr, "FAIL test_streamout_axis_output_pins: could not open axis_pins.mag\n");
        return 1;
    }

    char line[256];
    int in_via1 = 0;
    int via1_count = 0;
    int found_x0 = 0;
    int found_y0 = 0;
    uint32_t off_x = opts.routing_width * 2 + opts.track_width;
    uint32_t off_y = opts.routing_height * 2 + opts.track_height;
    uint32_t half_w = opts.routing_width / 2;
    uint32_t half_h = opts.routing_height / 2;
    uint32_t half_c = opts.contact_width / 2;
    uint32_t exp1_x = (2 + 0) * opts.routing_width + off_x + half_w - half_c;
    uint32_t exp1_y = (0 + 3) * opts.routing_height + off_y + half_h - half_c;
    uint32_t exp2_x = (10 + 3) * opts.routing_width + off_x + half_w - half_c;
    uint32_t exp2_y = (0 + 0) * opts.routing_height + off_y + half_h - half_c;

    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "<< ", 3) == 0) {
            in_via1 = (strcmp(line, "<< via1 >>\n") == 0);
            continue;
        }
        if (in_via1 && strncmp(line, "rect ", 5) == 0) {
            uint32_t x1 = 0, y1 = 0, x2 = 0, y2 = 0;
            if (sscanf(line + 5, "%u %u %u %u", &x1, &y1, &x2, &y2) == 4) {
                via1_count++;
                if (x1 == exp1_x && y1 == exp1_y) found_x0 = 1;
                if (x1 == exp2_x && y1 == exp2_y) found_y0 = 1;
            }
        }
    }
    fclose(f);

    if (via1_count != 2 || !found_x0 || !found_y0) {
        fprintf(stderr, "FAIL test_streamout_axis_output_pins: via1_count=%d found_x0=%d found_y0=%d\n",
                via1_count, found_x0, found_y0);
        return 1;
    }
    printf("PASS test_streamout_axis_output_pins\n");
    return 0;
}

#ifdef VISUALIZE
static int test_visualize_axis_output_pins(void) {
    SCL scl;
    StandardCell c_x0, c_y0, c_none;
    CellMapping m1, m2, m3;
    init_axis_pin_fixture(&scl, &c_x0, &c_y0, &c_none, &m1, &m2, &m3);

    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    Rect core = {.x = 0, .y = 0, .width = 24, .height = 2};
    Rect routing_area = {.x = 0, .y = 0, .width = core.width * scl.cell_width, .height = core.height * scl.cell_height};

    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[8192];
    if (begin_capture(&saved_out, &tmp_out) != 0) return 1;
    r_visualize_routing(routing_area, &scl, &m1, 0, 3, &pdn);
    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));

    FILE* pf = fopen("renders/0000.png", "rb");
    if (!pf) {
        fprintf(stderr, "FAIL test_visualize_axis_output_pins: could not open renders/0000.png\n");
        return 1;
    }
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    png_infop info = png_create_info_struct(png);
    if (!png || !info || setjmp(png_jmpbuf(png))) {
        fclose(pf);
        fprintf(stderr, "FAIL test_visualize_axis_output_pins: libpng read error\n");
        return 1;
    }
    png_init_io(png, pf);
    png_read_info(png, info);
    png_uint_32 img_h = png_get_image_height(png, info);
    png_bytep* rows = malloc(sizeof(png_bytep) * img_h);
    for (png_uint_32 y = 0; y < img_h; y++) {
        rows[y] = malloc(png_get_rowbytes(png, info));
    }
    png_read_image(png, rows);
    fclose(pf);

    struct {
        uint32_t gx;
        uint32_t gy;
        int expect_pin;
        const char* label;
    } checks[3] = {
        {2 + 0, 0 + 3, 1, "output pin at (0, 3)"},
        {10 + 3, 0 + 0, 1, "output pin at (3, 0)"},
        {18 + 0, 0 + 0, 0, "sentinel at (0, 0)"}
    };

    int viz_fail = 0;
    for (int i = 0; i < 3; i++) {
        uint32_t px = checks[i].gx * 3 + 1;
        uint32_t py = checks[i].gy * 3 + 1;
        png_bytep rgb = &rows[img_h - py - 1][px * 3];
        int is_pin = (rgb[0] == 255 && rgb[1] == 32 && rgb[2] == 255);
        if (is_pin != checks[i].expect_pin) {
            fprintf(stderr, "FAIL test_visualize_axis_output_pins: %s got rgb=(%u,%u,%u)\n",
                    checks[i].label, rgb[0], rgb[1], rgb[2]);
            viz_fail = 1;
        }
    }

    for (png_uint_32 y = 0; y < img_h; y++) free(rows[y]);
    free(rows);
    png_destroy_read_struct(&png, &info, NULL);
    if (viz_fail) return 1;
    printf("PASS test_visualize_axis_output_pins\n");
    return 0;
}
#endif

static int run_sort_case(const uint32_t* wls, size_t count) {
    SCL scl;
    StandardCell cell;
    init_basic_scl(&scl, &cell, "fill_", 1);

    CellMapping nodes[16];
    memset(nodes, 0, sizeof(nodes));
    for (size_t i = 0; i < count; i++) {
        nodes[i].cell = &cell;
        nodes[i].wire_len = wls[i];
        nodes[i].x = (uint32_t)i;
        nodes[i].y = 0;
        if (i > 0) nodes[i].prev_node = &nodes[i - 1];
        if (i + 1 < count) nodes[i].next_node = &nodes[i + 1];
    }

    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    Rect core = {.x = 0, .y = 0, .width = 20, .height = 2};

    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[8192];
    if (begin_capture(&saved_out, &tmp_out) != 0) return 1;

    alloc_reset(0);
    uint8_t rc = route(&nodes[0], &scl, core, 2, 35, 18, 200, 30, 1, 0, &pdn);

    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));

    if (rc != 0) {
        fprintf(stderr, "FAIL sort case (n=%zu): route returned %u\n", count, rc);
        return 1;
    }
    if (nodes[0].prev_node != NULL) {
        fprintf(stderr, "FAIL sort case (n=%zu): head prev_node corrupted\n", count);
        return 1;
    }

    size_t seen = 1;
    CellMapping* prev = &nodes[0];
    CellMapping* cur = nodes[0].next_node;
    while (cur) {
        if (cur->prev_node != prev) {
            fprintf(stderr, "FAIL sort case (n=%zu): broken prev_node link at index %zu\n", count, seen);
            return 1;
        }
        if (seen > 1 && cur->wire_len < prev->wire_len) {
            fprintf(stderr, "FAIL sort case (n=%zu): unsorted at index %zu (%u < %u)\n",
                    count, seen, cur->wire_len, prev->wire_len);
            return 1;
        }
        prev = cur;
        cur = cur->next_node;
        seen++;
        if (seen > count + 1) {
            fprintf(stderr, "FAIL sort case (n=%zu): cycle in list\n", count);
            return 1;
        }
    }
    if (seen != count) {
        fprintf(stderr, "FAIL sort case (n=%zu): expected %zu nodes, got %zu\n", count, count, seen);
        return 1;
    }
    return 0;
}

static int test_wire_length_full_sort(void) {
    const uint32_t case1[1] = {0};
    const uint32_t case2[2] = {0, 50};
    const uint32_t case3[3] = {0, 20, 10};
    const uint32_t case4[4] = {0, 30, 20, 10};
    const uint32_t case10[10] = {0, 90, 80, 70, 60, 50, 40, 30, 20, 10};

    if (run_sort_case(case1, 1) != 0) return 1;
    if (run_sort_case(case2, 2) != 0) return 1;
    if (run_sort_case(case3, 3) != 0) return 1;
    if (run_sort_case(case4, 4) != 0) return 1;
    if (run_sort_case(case10, 10) != 0) return 1;
    printf("PASS test_wire_length_full_sort\n");
    return 0;
}

int main(void) {
    char orig_cwd[4096];
    if (!getcwd(orig_cwd, sizeof(orig_cwd))) return 1;

    char tmpdir[] = "/tmp/fl-router-minor-XXXXXX";
    if (!mkdtemp(tmpdir)) return 1;
    if (chdir(tmpdir) != 0) return 1;
    if (mkdir("renders", 0755) != 0) return 1;

    int failures = 0;
    failures += test_memset_after_null_check();
    failures += test_wavefront_freed_on_success();
    failures += test_backtrace_errors_no_leak();
    failures += test_bounds_check_against_routing_area();
    failures += test_streamout_axis_output_pins();
#ifdef VISUALIZE
    failures += test_visualize_axis_output_pins();
#endif
    failures += test_wire_length_full_sort();

    if (chdir(orig_cwd) != 0) return 1;
    char cmd[512];
    snprintf(cmd, sizeof(cmd), "rm -rf %s", tmpdir);
    if (system(cmd) != 0) return 1;

    if (failures == 0) {
        printf("ALL TESTS PASSED\n");
    } else {
        printf("%d TEST(S) FAILED\n", failures);
    }
    return failures ? 1 : 0;
}
