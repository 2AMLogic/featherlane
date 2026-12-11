#define _POSIX_C_SOURCE 200809L

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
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

void r_visualize_routing(Rect routing_area, SCL* scl, CellMapping* placements, uint32_t file_no, uint8_t num_layers, PDN* pdn);

#ifdef VISUALIZE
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

static int count_substr(const char* haystack, const char* needle) {
    int count = 0;
    size_t nlen = strlen(needle);
    const char* p = haystack;
    while ((p = strstr(p, needle)) != NULL) {
        count++;
        p += nlen;
    }
    return count;
}

static int read_png_pixel(const char* path, uint32_t px, uint32_t py, uint8_t rgb_out[3]) {
    FILE* pf = fopen(path, "rb");
    if (!pf) return -1;

    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    png_infop info = png ? png_create_info_struct(png) : NULL;
    if (!png || !info || setjmp(png_jmpbuf(png))) {
        if (png) png_destroy_read_struct(&png, &info, NULL);
        fclose(pf);
        return -1;
    }

    png_init_io(png, pf);
    png_read_info(png, info);
    png_uint_32 img_w = png_get_image_width(png, info);
    png_uint_32 img_h = png_get_image_height(png, info);
    if (px >= img_w || py >= img_h) {
        png_destroy_read_struct(&png, &info, NULL);
        fclose(pf);
        return -1;
    }

    png_bytep* rows = malloc(sizeof(png_bytep) * img_h);
    if (!rows) {
        png_destroy_read_struct(&png, &info, NULL);
        fclose(pf);
        return -1;
    }
    for (png_uint_32 y = 0; y < img_h; y++) {
        rows[y] = malloc(png_get_rowbytes(png, info));
    }
    png_read_image(png, rows);
    fclose(pf);

    png_bytep rgb = &rows[img_h - py - 1][px * 3];
    rgb_out[0] = rgb[0];
    rgb_out[1] = rgb[1];
    rgb_out[2] = rgb[2];

    for (png_uint_32 y = 0; y < img_h; y++) free(rows[y]);
    free(rows);
    png_destroy_read_struct(&png, &info, NULL);
    return 0;
}

static void init_scl(SCL* scl, StandardCell* cell, uint8_t width) {
    memset(scl, 0, sizeof(*scl));
    memset(cell, 0, sizeof(*cell));
    cell->name = "cell_";
    cell->widths[0] = width;
    cell->size_options[0] = 1;
    scl->cells = cell;
    scl->num_cells = 1;
    scl->cell_width = 1;
    scl->cell_height = 7;
}

static int test_cell_rect_oob_x(void) {
    SCL scl;
    StandardCell cell;
    init_scl(&scl, &cell, 4);
    cell.output_locs[0] = (Point){.x = 1, .y = 1};

    CellMapping m;
    memset(&m, 0, sizeof(m));
    m.cell = &cell;
    m.x = 8;
    m.y = 0;

    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    Rect routing_area = {.x = 0, .y = 0, .width = 10, .height = 7};

    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[8192];
    if (begin_capture(&saved_out, &tmp_out) != 0) return 1;
    r_visualize_routing(routing_area, &scl, &m, 1, 3, &pdn);
    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));

    int oob_count = count_substr(outbuf, "OUT OF BOUNDS!");
    if (oob_count != 1) {
        fprintf(stderr, "FAIL test_cell_rect_oob_x: expected 1 OUT OF BOUNDS! warning, got %d\n", oob_count);
        return 1;
    }

    uint8_t border_rgb[3], fill_rgb[3];
    if (read_png_pixel("renders/0001.png", 24, 0, border_rgb) != 0 ||
        read_png_pixel("renders/0001.png", 25, 1, fill_rgb) != 0) {
        fprintf(stderr, "FAIL test_cell_rect_oob_x: failed reading renders/0001.png\n");
        return 1;
    }
    if (border_rgb[0] != 255 || border_rgb[1] != 255 || border_rgb[2] != 255) {
        fprintf(stderr, "FAIL test_cell_rect_oob_x: expected border (255,255,255), got (%u,%u,%u)\n",
                border_rgb[0], border_rgb[1], border_rgb[2]);
        return 1;
    }
    if (fill_rgb[0] != 64 || fill_rgb[1] != 64 || fill_rgb[2] != 64) {
        fprintf(stderr, "FAIL test_cell_rect_oob_x: expected fill (64,64,64), got (%u,%u,%u)\n",
                fill_rgb[0], fill_rgb[1], fill_rgb[2]);
        return 1;
    }

    printf("PASS test_cell_rect_oob_x\n");
    return 0;
}

static int test_cell_rect_oob_y(void) {
    SCL scl;
    StandardCell cell;
    init_scl(&scl, &cell, 2);
    cell.output_locs[0] = (Point){.x = 1, .y = 1};

    CellMapping m;
    memset(&m, 0, sizeof(m));
    m.cell = &cell;
    m.x = 0;
    m.y = 5;

    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    Rect routing_area = {.x = 0, .y = 0, .width = 10, .height = 7};

    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[8192];
    if (begin_capture(&saved_out, &tmp_out) != 0) return 1;
    r_visualize_routing(routing_area, &scl, &m, 2, 3, &pdn);
    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));

    int oob_count = count_substr(outbuf, "OUT OF BOUNDS!");
    if (oob_count != 1) {
        fprintf(stderr, "FAIL test_cell_rect_oob_y: expected 1 OUT OF BOUNDS! warning, got %d\n", oob_count);
        return 1;
    }

    uint8_t border_rgb[3], out_rgb[3];
    if (read_png_pixel("renders/0002.png", 0, 15, border_rgb) != 0 ||
        read_png_pixel("renders/0002.png", 4, 19, out_rgb) != 0) {
        fprintf(stderr, "FAIL test_cell_rect_oob_y: failed reading renders/0002.png\n");
        return 1;
    }
    if (border_rgb[0] != 255 || border_rgb[1] != 255 || border_rgb[2] != 255) {
        fprintf(stderr, "FAIL test_cell_rect_oob_y: expected border (255,255,255), got (%u,%u,%u)\n",
                border_rgb[0], border_rgb[1], border_rgb[2]);
        return 1;
    }
    if (out_rgb[0] != 255 || out_rgb[1] != 32 || out_rgb[2] != 255) {
        fprintf(stderr, "FAIL test_cell_rect_oob_y: expected output pin (255,32,255), got (%u,%u,%u)\n",
                out_rgb[0], out_rgb[1], out_rgb[2]);
        return 1;
    }

    printf("PASS test_cell_rect_oob_y\n");
    return 0;
}

static int test_input_pin_oob_x(void) {
    SCL scl;
    StandardCell cell;
    init_scl(&scl, &cell, 2);
    cell.output_locs[0] = (Point){.x = 1, .y = 2};
    cell.input_locs[0][0] = (Point){.x = 12, .y = 1};
    cell.input_locs[0][1] = (Point){.x = 1, .y = 4};

    CellMapping m;
    memset(&m, 0, sizeof(m));
    m.cell = &cell;
    m.x = 1;
    m.y = 0;

    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    Rect routing_area = {.x = 0, .y = 0, .width = 10, .height = 7};

    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[8192];
    if (begin_capture(&saved_out, &tmp_out) != 0) return 1;
    r_visualize_routing(routing_area, &scl, &m, 3, 3, &pdn);
    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));

    int oob_count = count_substr(outbuf, "OUT OF BOUNDS!");
    if (oob_count != 1) {
        fprintf(stderr, "FAIL test_input_pin_oob_x: expected 1 OUT OF BOUNDS! warning, got %d\n", oob_count);
        return 1;
    }

    uint8_t out_rgb[3], in_rgb[3];
    if (read_png_pixel("renders/0003.png", 2 * 3 + 1, 2 * 3 + 1, out_rgb) != 0 ||
        read_png_pixel("renders/0003.png", 2 * 3 + 1, 4 * 3 + 1, in_rgb) != 0) {
        fprintf(stderr, "FAIL test_input_pin_oob_x: failed reading renders/0003.png\n");
        return 1;
    }
    if (out_rgb[0] != 255 || out_rgb[1] != 32 || out_rgb[2] != 255) {
        fprintf(stderr, "FAIL test_input_pin_oob_x: expected output pin (255,32,255), got (%u,%u,%u)\n",
                out_rgb[0], out_rgb[1], out_rgb[2]);
        return 1;
    }
    if (in_rgb[0] != 32 || in_rgb[1] != 255 || in_rgb[2] != 32) {
        fprintf(stderr, "FAIL test_input_pin_oob_x: expected in-bounds input pin (32,255,32), got (%u,%u,%u)\n",
                in_rgb[0], in_rgb[1], in_rgb[2]);
        return 1;
    }

    printf("PASS test_input_pin_oob_x\n");
    return 0;
}

static int test_input_pin_oob_y(void) {
    SCL scl;
    StandardCell cell;
    init_scl(&scl, &cell, 2);
    cell.output_locs[0] = (Point){.x = 1, .y = 2};
    cell.input_locs[0][0] = (Point){.x = 1, .y = 9};
    cell.input_locs[0][1] = (Point){.x = 1, .y = 5};

    CellMapping m;
    memset(&m, 0, sizeof(m));
    m.cell = &cell;
    m.x = 1;
    m.y = 0;

    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    Rect routing_area = {.x = 0, .y = 0, .width = 10, .height = 7};

    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[8192];
    if (begin_capture(&saved_out, &tmp_out) != 0) return 1;
    r_visualize_routing(routing_area, &scl, &m, 4, 3, &pdn);
    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));

    int oob_count = count_substr(outbuf, "OUT OF BOUNDS!");
    if (oob_count != 1) {
        fprintf(stderr, "FAIL test_input_pin_oob_y: expected 1 OUT OF BOUNDS! warning, got %d\n", oob_count);
        return 1;
    }

    uint8_t in_rgb[3];
    if (read_png_pixel("renders/0004.png", 2 * 3 + 1, 5 * 3 + 1, in_rgb) != 0) {
        fprintf(stderr, "FAIL test_input_pin_oob_y: failed reading renders/0004.png\n");
        return 1;
    }
    if (in_rgb[0] != 32 || in_rgb[1] != 255 || in_rgb[2] != 32) {
        fprintf(stderr, "FAIL test_input_pin_oob_y: expected in-bounds input pin (32,255,32), got (%u,%u,%u)\n",
                in_rgb[0], in_rgb[1], in_rgb[2]);
        return 1;
    }

    printf("PASS test_input_pin_oob_y\n");
    return 0;
}

static int test_cell_completely_oob(void) {
    SCL scl;
    StandardCell cell;
    init_scl(&scl, &cell, 2);
    cell.output_locs[0] = (Point){.x = 1, .y = 1};
    cell.input_locs[0][0] = (Point){.x = 1, .y = 2};

    CellMapping m;
    memset(&m, 0, sizeof(m));
    m.cell = &cell;
    m.x = 15;
    m.y = 15;

    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    Rect routing_area = {.x = 0, .y = 0, .width = 10, .height = 7};

    int saved_out = -1;
    FILE* tmp_out = NULL;
    char outbuf[8192];
    if (begin_capture(&saved_out, &tmp_out) != 0) return 1;
    r_visualize_routing(routing_area, &scl, &m, 5, 3, &pdn);
    end_capture(saved_out, tmp_out, outbuf, sizeof(outbuf));

    int oob_count = count_substr(outbuf, "OUT OF BOUNDS!");
    if (oob_count != 2) {
        fprintf(stderr, "FAIL test_cell_completely_oob: expected 2 OUT OF BOUNDS! warnings (rect + pin), got %d\n", oob_count);
        return 1;
    }

    printf("PASS test_cell_completely_oob\n");
    return 0;
}
#endif

int main(void) {
#ifdef VISUALIZE
    char orig_cwd[4096];
    if (!getcwd(orig_cwd, sizeof(orig_cwd))) return 1;

    char tmpdir[] = "/tmp/fl-viz-bounds-XXXXXX";
    if (!mkdtemp(tmpdir)) return 1;
    if (chdir(tmpdir) != 0) return 1;
    if (mkdir("renders", 0755) != 0) return 1;

    int failures = 0;
    failures += test_cell_rect_oob_x();
    failures += test_cell_rect_oob_y();
    failures += test_input_pin_oob_x();
    failures += test_input_pin_oob_y();
    failures += test_cell_completely_oob();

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
#else
    SCL scl;
    StandardCell cell;
    memset(&scl, 0, sizeof(scl));
    memset(&cell, 0, sizeof(cell));
    CellMapping m;
    memset(&m, 0, sizeof(m));
    m.cell = &cell;
    PDN pdn = {.num_stripes = 0, .stripes = NULL};
    Rect routing_area = {.x = 0, .y = 0, .width = 10, .height = 7};
    r_visualize_routing(routing_area, &scl, &m, 0, 3, &pdn);
    printf("SKIP (VISUALIZE disabled)\n");
    return 0;
#endif
}
