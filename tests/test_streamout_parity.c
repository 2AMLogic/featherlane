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

static char *read_entire_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long len = ftell(f);
    if (len < 0) {
        fclose(f);
        return NULL;
    }
    rewind(f);
    char *buf = (char *)malloc((size_t)len + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    size_t n = fread(buf, 1, (size_t)len, f);
    buf[n] = '\0';
    fclose(f);
    return buf;
}

static int check_instance(const char *mag, const char *use_line, const char *expected_transform) {
    const char *p = strstr(mag, use_line);
    if (!p) {
        fprintf(stderr, "FAIL: missing '%s'\n", use_line);
        return 1;
    }
    const char *tf = strstr(p, "transform ");
    if (!tf) {
        fprintf(stderr, "FAIL: missing transform after '%s'\n", use_line);
        return 1;
    }
    if (strncmp(tf, expected_transform, strlen(expected_transform)) != 0) {
        const char *nl = strchr(tf, '\n');
        size_t len = nl ? (size_t)(nl - tf) : strlen(tf);
        fprintf(stderr, "FAIL: after '%s', expected '%s', got '%.*s'\n",
                use_line, expected_transform, (int)len, tf);
        return 1;
    }
    return 0;
}

static int run_case(uint32_t cell_height) {
    const uint16_t routing_w = 56;
    const uint16_t routing_h = 56;
    const uint32_t cell_height_units = cell_height * routing_h;
    const uint32_t offset_x = routing_w * 2 + 28;
    const uint32_t offset_y = routing_h * 2 + 28;

    SCL scl;
    memset(&scl, 0, sizeof(scl));
    scl.cell_width = 1;
    scl.cell_height = cell_height;

    StandardCell std_cell;
    StandardCell io_cell;
    memset(&std_cell, 0, sizeof(std_cell));
    memset(&io_cell, 0, sizeof(io_cell));
    std_cell.name = "INV_";
    std_cell.widths[0] = 2;
    std_cell.size_options[0] = 1;

    io_cell.name = "IO";
    for (uint8_t i = 0; i < 4; i++) {
        io_cell.widths[i] = 1;
        io_cell.size_options[i] = i;
    }
    scl.input_cell = &io_cell;

    CellMapping c_row0, c_row1, io_row0, io_row1;
    memset(&c_row0, 0, sizeof(c_row0));
    memset(&c_row1, 0, sizeof(c_row1));
    memset(&io_row0, 0, sizeof(io_row0));
    memset(&io_row1, 0, sizeof(io_row1));

    c_row0.cell = &std_cell;
    c_row0.x = 2;
    c_row0.y = 0 * cell_height;
    c_row0.size_idx = 0;
    c_row0.next_node = &c_row1;

    c_row1.cell = &std_cell;
    c_row1.x = 2;
    c_row1.y = 1 * cell_height;
    c_row1.size_idx = 0;
    c_row1.prev_node = &c_row0;
    c_row1.next_node = &io_row0;

    io_row0.cell = &io_cell;
    io_row0.x = 6;
    io_row0.y = 0 * cell_height;
    io_row0.size_idx = IO_DIR_NORTH;
    io_row0.prev_node = &c_row1;
    io_row0.next_node = &io_row1;

    io_row1.cell = &io_cell;
    io_row1.x = 6;
    io_row1.y = 1 * cell_height;
    io_row1.size_idx = IO_DIR_NORTH;
    io_row1.prev_node = &io_row0;

    PDN pdn;
    memset(&pdn, 0, sizeof(pdn));

    const char *layer_names[2] = {"metal1", "metal2"};
    const char *via_names[1] = {"via1"};

    StreamoutOpts opts;
    memset(&opts, 0, sizeof(opts));
    opts.magic_layer_names = layer_names;
    opts.magic_contact_name = "mcon";
    opts.magic_li_name = "locali";
    opts.magic_via_names = via_names;
    opts.vdd_name = "VDD";
    opts.vss_name = "VSS";
    opts.track_width = 28;
    opts.track_height = 28;
    opts.routing_width = routing_w;
    opts.routing_height = routing_h;
    opts.via_width = 26;
    opts.contact_width = 22;
    opts.via_enclosure = 36;
    opts.via_eol_enclosure = 40;
    opts.magscale = 2;
    opts.num_layers = 2;

    Rect core_area = {.x = 0, .y = 0, .width = 16, .height = 2};
    const char *out_path = "test_streamout_parity_out.mag";

    uint8_t res = streamout(&c_row0, &scl, core_area, &pdn, opts, out_path, "");
    remove("li.temp.txt");
    remove("contact.temp.txt");
    remove("metal1.temp.txt");
    remove("metal2.temp.txt");
    remove("via1.temp.txt");
    if (res != 0) {
        remove(out_path);
        fprintf(stderr, "FAIL: streamout returned %u for cell_height=%u\n", res, cell_height);
        return 1;
    }

    char *mag = read_entire_file(out_path);
    remove(out_path);
    if (!mag) {
        fprintf(stderr, "FAIL: could not read %s\n", out_path);
        return 1;
    }

    int failures = 0;
    char tf_buf[128];

    snprintf(tf_buf, sizeof(tf_buf), "transform 1 0 %u 0 1 %u\n",
             2u * routing_w + offset_x, 0u * cell_height_units + offset_y);
    failures += check_instance(mag, "use INV_1  cell_1 ./mag\n", tf_buf);

    snprintf(tf_buf, sizeof(tf_buf), "transform 1 0 %u 0 -1 %u\n",
             2u * routing_w + offset_x, 2u * cell_height_units + offset_y);
    failures += check_instance(mag, "use INV_1  cell_2 ./mag\n", tf_buf);

    snprintf(tf_buf, sizeof(tf_buf), "transform 1 0 %u 0 1 %u\n",
             6u * routing_w + offset_x, 0u * cell_height_units + offset_y);
    failures += check_instance(mag, "use io_n  IO_1 ./mag\n", tf_buf);

    snprintf(tf_buf, sizeof(tf_buf), "transform 1 0 %u 0 -1 %u\n",
             6u * routing_w + offset_x, 2u * cell_height_units + offset_y);
    failures += check_instance(mag, "use io_s  IO_2 ./mag\n", tf_buf);

    free(mag);
    if (failures != 0) {
        fprintf(stderr, "FAIL: cell_height=%u had %d failure(s)\n", cell_height, failures);
        return 1;
    }
    return 0;
}

int main(void) {
    if (run_case(6) != 0) return 1;
    if (run_case(7) != 0) return 1;
    printf("PASS: test_streamout_parity\n");
    return 0;
}
