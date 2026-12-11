#include <stdint.h>

#include "logger.h"
#include "dynmem.h"
#include "logic.h"
#include "techmap.h"
#include "utils.h"
#include "stdbridge.h"
#include "pdn.h"
#include "placer.h"
#include "router.h"
#include "streamout.h"

const char magic_header[] = "magic\ntech gf180mcuD\nmagscale 1 ";
const char magic_timestamp[] = "timestamp ";
const char magic_use[] = "use ";
const char magic_transform[] = "transform ";
const char magic_box[] = "box ";
const char magic_properties[] = "<< properties >>\n";
const char magic_end[] = "<< end >>\n";
const char magic_labels[] = "<< labels >>\n";
const char magic_flabel[] = "flabel ";
const char magic_port[] = "port ";
const char default_font_def[] = "0 FreeSans 448 0 0 0 ";
const char magic_rect[] = "rect ";
const char magic_bbox[] = "string FIXED_BBOX ";

void s_gen_via(ftype* via_f, ftype* bm_f, ftype* tp_f, uint32_t x, uint32_t y, uint16_t via_size, uint8_t fill_l, uint8_t fill_r, StreamoutOpts opts) {
    char strbuff[64];
    const uint32_t h_x = x + opts.routing_width / 2;
    const uint32_t h_y = y + opts.routing_height / 2;
    const uint16_t half_size = via_size / 2;
    const uint16_t half_enclosure = opts.via_enclosure / 2;
    const uint32_t bl_x = h_x - half_size;
    const uint32_t bl_y = h_y - half_size;
    const uint32_t tr_x = h_x + half_size;
    const uint32_t tr_y = h_y + half_size;
    const uint16_t enclosure_horizontal_width = (opts.via_enclosure - via_size) / 2;
    const uint32_t enclosure_start_x = bl_x - enclosure_horizontal_width;
    const uint32_t enclosure_end_x = enclosure_start_x + opts.via_enclosure;
    sprintf(strbuff, "%s%u %u %u %u\n", magic_rect, enclosure_start_x, bl_y - half_enclosure, enclosure_end_x, bl_y);
    if(bm_f) b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), bm_f);
    if(tp_f) b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), tp_f);
    sprintf(strbuff, "%s%u %u %u %u\n", magic_rect, enclosure_start_x, tr_y, enclosure_end_x, tr_y + half_enclosure);
    if(bm_f) b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), bm_f);
    if(tp_f) b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), tp_f);
    if(enclosure_horizontal_width > 0) {
        sprintf(strbuff, "%s%u %u %u %u\n", magic_rect, enclosure_start_x, bl_y, bl_x, bl_y + via_size);
        if(bm_f) b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), bm_f);
        if(tp_f) b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), tp_f);
        sprintf(strbuff, "%s%u %u %u %u\n", magic_rect, tr_x, bl_y, tr_x + enclosure_horizontal_width, bl_y + via_size);
        if(bm_f) b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), bm_f);
        if(tp_f) b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), tp_f);
    }
    sprintf(strbuff, "%s%u %u %u %u\n", magic_rect, bl_x, bl_y, tr_x, tr_y);
    if(via_f) b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), via_f);
    if(fill_l) {
        sprintf(strbuff, "%s%u %u %u %u\n", magic_rect, x, y, enclosure_start_x, y + opts.routing_height);
        if(bm_f) b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), bm_f);
        if(tp_f) b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), tp_f);
    }
    if(fill_r) {
        sprintf(strbuff, "%s%u %u %u %u\n", magic_rect, enclosure_end_x, y, x + opts.routing_width, y + opts.routing_height);
        if(bm_f) b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), bm_f);
        if(tp_f) b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), tp_f);
    }
}

void s_copy_to_output(ftype* infile, ftype* outfile, const char* header) {
    if(header) {
        b_fwrite((const uint8_t*)"<< ", 3, outfile);
        b_fwrite((const uint8_t*)header, strlen_c(header), outfile);
        b_fwrite((const uint8_t*)" >>\n", 4, outfile);
    }
    uint8_t buff[32];
    while(1) {
        uint32_t read = b_fread(buff, 32, infile);
        if(read == 0) break;
        b_fwrite(buff, read, outfile);
        if(read != 32) break;
    }
    b_fclose(infile);
}

uint8_t streamout(CellMapping* placements, SCL* scl, Rect core_area, PDN* pdn, StreamoutOpts opts, const char* filename, const char* info_str) {
    if(opts.num_layers == 0) return 1;
    LOG_INFO("Streaming out to \"%s\"", filename);
    ftype outfile = b_fopen(filename, FILE_DIR_WRITE);
    if(outfile == NULL) {
        LOG_ERROR("Unable to open output file");
        return 1;
    }
    
    Rect routing_area = {.x = 0, .y = 0, .width = core_area.width * scl->cell_width, .height = core_area.height * scl->cell_height};
    const uint32_t offset_x = opts.routing_width * 2 + opts.track_width;
    const uint32_t offset_y = opts.routing_height * 2 + opts.track_height;

    char strbuff[512];
    b_fwrite((const uint8_t *)magic_header, strlen_c(magic_header), &outfile);
    sprintf(strbuff, "%u\n%s%lu\n", opts.magscale, magic_timestamp, b_time());
    b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), &outfile);

    ftype layer_fs[opts.num_layers];
    for(uint8_t i = 0; i < opts.num_layers; i++) {
        sprintf(strbuff, "%s.temp.txt", opts.magic_layer_names[i]);
        layer_fs[i] = b_fopen(strbuff, FILE_DIR_WRITE);
    }
    ftype via_fs[opts.num_layers - 1];
    for(uint8_t i = 0; i < opts.num_layers - 1; i++) {
        sprintf(strbuff, "%s.temp.txt", opts.magic_via_names[i]);
        via_fs[i] = b_fopen(strbuff, FILE_DIR_WRITE);
    }
    ftype li_f = b_fopen("li.temp.txt", FILE_DIR_WRITE);
    ftype contact_f = b_fopen("contact.temp.txt", FILE_DIR_WRITE);

    CellMapping* iter = placements;
    const uint32_t margin_x = (opts.routing_width - opts.track_width) / 2;
    const uint32_t margin_y = (opts.routing_height - opts.track_height) / 2;
    while(iter) {
        Point p = r_effective_output_loc(iter, scl);
        if(p.x != 0 && p.y != 0) {
            p.x += iter->x;
            p.y += iter->y;
            p.x *= opts.routing_width;
            p.y *= opts.routing_height;
            s_gen_via(&contact_f, &li_f, layer_fs + 0, p.x + offset_x, p.y + offset_y, opts.contact_width, 0, 0, opts);
        }
        for(uint8_t i2 = 0; i2 < CELL_MAX_INPUTS; i2++) {
            Routing* r = iter->routings[i2];
            if(r == NULL) continue;
            p = r_effective_input_loc(iter, scl, i2);
            p.x += iter->x;
            p.y += iter->y;
            uint32_t x = p.x * opts.routing_width + offset_x;
            uint32_t y = p.y * opts.routing_height + offset_y;
            s_gen_via(&contact_f, &li_f, layer_fs + 0, x, y, opts.contact_width, 0, 0, opts);
            uint32_t temp;
            uint32_t temp2;
            uint8_t curr_layer = 0;
            uint8_t went_up = 0;
            uint8_t went_down = 0;
            uint8_t just_started = 0;
            for(uint32_t i = 0; i < r->num_steps; i++) {
                RoutingStep step = r->steps[i];
                if(curr_layer >= opts.num_layers) {
                    LOG_ERROR("WHAT???");
                    return 1;
                }
                ftype f = layer_fs[curr_layer];
                switch(step.direction) {
                    default:
                        LOG_ERROR("WHAT???");
                        return 1;
                    case DIR_NORTH:
                        temp = (int32_t)step.len * opts.routing_height;
                        temp2 = y;
                        if(went_up || went_down || just_started) temp2 += margin_y;
                        sprintf(strbuff, "%s%d %d %d %d\n", magic_rect, x + margin_x, temp2 + margin_y, x + margin_x + opts.track_width, y + temp + margin_y);
                        b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), &f);
                        y += temp;
                        break;
                    case DIR_SOUTH:
                        temp = (int32_t)step.len * opts.routing_height;
                        temp2 = y;
                        if(went_up || went_down || just_started) temp2 -= margin_y;
                        sprintf(strbuff, "%s%d %d %d %d\n", magic_rect, x + margin_x, y + opts.routing_height - temp - margin_y, x + margin_x + opts.track_width, temp2 + opts.routing_height - margin_y);
                        b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), &f);
                        y -= temp;
                        break;
                    case DIR_EAST:
                        temp = (int32_t)step.len * opts.routing_width;
                        temp2 = x;
                        if(went_up || went_down || just_started) temp2 += opts.via_width / 2;
                        sprintf(strbuff, "%s%d %d %d %d\n", magic_rect, temp2 + margin_x, y + margin_y, x + temp + margin_x, y + margin_y + opts.track_height);
                        b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), &f);
                        x += temp;
                        break;
                    case DIR_WEST:
                        temp = (int32_t)step.len * opts.routing_width;
                        temp2 = x;
                        if(went_up || went_down || just_started) temp2 -= opts.via_width / 2;
                        sprintf(strbuff, "%s%d %d %d %d\n", magic_rect, x + opts.routing_width - temp - margin_x, y + margin_y, temp2 + opts.routing_width - margin_x, y + margin_y + opts.track_height);
                        b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), &f);
                        x -= temp;
                        break;
                    case DIR_UP:
                        for(uint8_t i = 0; i < step.len; i++) {
                            s_gen_via(via_fs + curr_layer, i == 0 ? layer_fs + curr_layer : NULL, layer_fs + curr_layer + 1, x, y, opts.via_width, 0, 0, opts);
                            curr_layer++;
                        }
                        break;
                    case DIR_DOWN:
                        for(uint8_t i = 0; i < step.len; i++) {
                            s_gen_via(via_fs + curr_layer - 1, i == 0 ? layer_fs + curr_layer : NULL, layer_fs + curr_layer - 1, x, y, opts.via_width, 0, 0, opts);
                            curr_layer--;
                        }
                        break;
                }
                went_up = step.direction == DIR_UP;
                went_down = step.direction == DIR_DOWN;
                just_started = 0;
            }
        }
        iter = iter->next_node;
    }

    for(uint16_t i = 0; i < pdn->num_stripes; i++) {
        PDNStripe stripe = pdn->stripes[i];
        const uint32_t j_inc = scl->cell_height * 2;
        uint8_t first_iter = 0;
        if(stripe.type) {
            sprintf(strbuff, "%s%u %u %u %u\n", magic_rect, stripe.x * opts.routing_width + margin_x + offset_x, offset_y, (stripe.x + stripe.width) * opts.routing_width - margin_x + offset_x, j_inc * opts.routing_height + offset_y);
            b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), layer_fs + opts.num_layers - 1);
        }
        for(uint32_t j = stripe.type ? scl->cell_height : 0; j < routing_area.height + (stripe.type ? 0 : scl->cell_height); j += j_inc) {
            for(uint8_t k = 0; k < stripe.width; k++) {
                uint32_t via_x = (stripe.x + k) * opts.routing_width + offset_x;
                uint32_t via_y = j * opts.routing_height - opts.track_height + offset_y;
                s_gen_via(&contact_f, &li_f, layer_fs, via_x, via_y, opts.contact_width, k != 0, k != stripe.width - 1, opts);
                for(uint8_t l = 0; l < opts.num_layers - 1; l++) {
                    s_gen_via(via_fs + l, NULL, layer_fs + l + 1, via_x, via_y, opts.via_width, k != 0, k != stripe.width - 1, opts);
                }
            }
            uint32_t start_y = (j + 1) * opts.routing_height - opts.track_height;
            if(first_iter) start_y = 0;
            first_iter = 0;
            uint32_t end_y = (j + j_inc) * opts.routing_height - opts.track_height;
            if(j + j_inc >= routing_area.height) {
                end_y = routing_area.height * opts.routing_height + opts.track_height;
            }
            sprintf(strbuff, "%s%u %u %u %u\n", magic_rect, stripe.x * opts.routing_width + margin_x + offset_x, start_y + offset_y, (stripe.x + stripe.width) * opts.routing_width - margin_x + offset_x, end_y + offset_y);
            b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), layer_fs + opts.num_layers - 1);
        }
    }

    for(uint8_t i = 0; i < opts.num_layers; i++) {
        b_fclose(layer_fs + i);
        if(i != opts.num_layers - 1) b_fclose(via_fs + i);
    }
    b_fclose(&contact_f);
    b_fclose(&li_f);

    {
        ftype temp = b_fopen("li.temp.txt", FILE_DIR_READ);
        s_copy_to_output(&temp, &outfile, opts.magic_li_name);
        temp = b_fopen("contact.temp.txt", FILE_DIR_READ);
        s_copy_to_output(&temp, &outfile, opts.magic_contact_name);
    }
    for(uint8_t i = 0; i < opts.num_layers; i++) {
        sprintf(strbuff, "%s.temp.txt", opts.magic_layer_names[i]);
        ftype temp = b_fopen(strbuff, FILE_DIR_READ);
        s_copy_to_output(&temp, &outfile, opts.magic_layer_names[i]);
        if(i != opts.num_layers - 1) {
            sprintf(strbuff, "%s.temp.txt", opts.magic_via_names[i]);
            temp = b_fopen(strbuff, FILE_DIR_READ);
            s_copy_to_output(&temp, &outfile, opts.magic_via_names[i]);
        }
    }

    const char io_dir_names[4][5] = {"io_w", "io_e", "io_n", "io_s"};
    const uint16_t cell_height_units = scl->cell_height * opts.routing_height;
    uint32_t uid = 0;
    uint32_t filler_uid = 0;
    uint32_t tap_uid = 0;
    uint32_t io_uid = 0;
    uint32_t tie_uid = 0;
    iter = placements;
    while(iter) {
        uint32_t w = iter->cell->widths[iter->size_idx] * opts.routing_width;
        uint8_t w2 = iter->cell->size_options[iter->size_idx];
        if(iter->cell == scl->input_cell || iter->cell == scl->output_cell) {
            uint8_t size_idx_to_use = iter->size_idx;
            if(size_idx_to_use == IO_DIR_NORTH && ((iter->y / scl->cell_height) & 1) != 0) size_idx_to_use = IO_DIR_SOUTH;
            b_fwrite((const uint8_t *)magic_use, strlen_c(magic_use), &outfile);
            b_fwrite((const uint8_t *)io_dir_names[size_idx_to_use], strlen_c(io_dir_names[w2]), &outfile);
            b_fwrite((const uint8_t *)"  ", 2, &outfile);
        }else {
            sprintf(strbuff, "%s%s%u  ", magic_use, iter->cell->name, w2);
            b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), &outfile);
        }
        if(iter->cell == scl->fill_cell) {
            filler_uid++;
            sprintf(strbuff, "FILLER_%u ", filler_uid);
            b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), &outfile);
        }else if(iter->cell == scl->tap_cell) {
            tap_uid++;
            sprintf(strbuff, "TAP_%u ", tap_uid);
            b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), &outfile);
        }else if(iter->cell == scl->input_cell || iter->cell == scl->output_cell) {
            io_uid++;
            sprintf(strbuff, "IO_%u ", io_uid);
            b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), &outfile);
        }else if(iter->cell == scl->const_one_cell || iter->cell == scl->const_zero_cell) {
            tie_uid++;
            sprintf(strbuff, "TIE_%u ", tie_uid);
            b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), &outfile);
        }else {
            uid++;
            sprintf(strbuff, "cell_%u ", uid);
            b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), &outfile);
        }
        sprintf(strbuff, "./mag\n");
        b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), &outfile);
        sprintf(strbuff, "%s%lu\n", magic_timestamp, b_time());
        b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), &outfile);
        int8_t flip = ((iter->y / scl->cell_height) & 1) ? -1 : 1;
        uint32_t effective_ypos = iter->y * opts.routing_height;
        if(flip < 0) effective_ypos += cell_height_units;
        effective_ypos += offset_y;
        sprintf(strbuff, "%s1 0 %u 0 %d %u\n", magic_transform, iter->x * opts.routing_width + offset_x, flip, effective_ypos);
        b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), &outfile);
        sprintf(strbuff, "%s%d %d %d %d\n", magic_box, opts.cell_overhang[0], opts.cell_overhang[1], (int32_t)w + opts.cell_overhang[2], (int32_t)cell_height_units + opts.cell_overhang[3]);
        b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), &outfile);
        iter = iter->next_node;
    }

    b_fwrite((const uint8_t *)magic_labels, strlen_c(magic_labels), &outfile);

    for(uint16_t i = 0; i < pdn->num_stripes; i++) {
        PDNStripe stripe = pdn->stripes[i];

        sprintf(strbuff, "%s%s s ", magic_flabel, opts.magic_layer_names[opts.num_layers - 1]);
        b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), &outfile);
        sprintf(strbuff, "%u %u %u %u ", stripe.x * opts.routing_width + margin_x + offset_x, offset_y, (stripe.x + stripe.width) * opts.routing_width - margin_x + offset_x, routing_area.height * opts.routing_height + offset_y);
        b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), &outfile);
        b_fwrite((const uint8_t *)default_font_def, strlen_c(default_font_def), &outfile);
        sprintf(strbuff, "%s\n", stripe.type == TYPE_PWR ? opts.vdd_name : opts.vss_name);
        b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), &outfile);

        sprintf(strbuff, "%s%u nsew %s bidirectional\n", magic_port, stripe.type + 1, stripe.type == TYPE_PWR ? "power" : "ground");
        b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), &outfile);
    }

    iter = placements;
    uint32_t port_counter = 3;
    while(iter) {
        if(iter->cell == scl->input_cell || iter->cell == scl->output_cell) {
            sprintf(strbuff, "%s%s s ", magic_flabel, opts.magic_layer_names[2]);
            b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), &outfile);
            int32_t xpos = iter->x * opts.routing_width;
            int32_t ypos = iter->y * opts.routing_height;
            uint32_t width = opts.routing_width;
            uint32_t height = opts.routing_height;
            switch(iter->size_idx) {
                case IO_DIR_WEST:
                    height = opts.routing_height * 5;
                    ypos += opts.routing_height;
                    xpos -= opts.routing_width * 2 + opts.track_width;
                    break;
                case IO_DIR_EAST:
                    height = opts.routing_height * 5;
                    ypos += opts.routing_height;
                    xpos += opts.routing_width * 3 + opts.track_width;
                    break;
                case IO_DIR_NORTH:
                    xpos += opts.track_width;
                    ypos += opts.cell_size_units.height + opts.routing_height + opts.track_height;
                    break;
                case IO_DIR_SOUTH:
                    xpos += opts.track_width;
                    ypos -= opts.routing_height * 2 + opts.track_height;
                    break;
                default:
                    xpos += opts.track_width;
                    ypos += opts.routing_height;
                    height = opts.routing_height * 5;
                    break;
            }
            xpos += offset_x;
            ypos += offset_y;
            sprintf(strbuff, "%d %d %u %u ", xpos, ypos, xpos + width, ypos + height);
            b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), &outfile);
            b_fwrite((const uint8_t *)default_font_def, strlen_c(default_font_def), &outfile);
            if(iter->total_bits != 1) sprintf(strbuff, "%s[%u]\n", iter->printable_name, iter->bit_no);
            else sprintf(strbuff, "%s\n", iter->printable_name);
            b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), &outfile);

            sprintf(strbuff, "%s%u nsew signal %s\n", magic_port, port_counter, iter->cell->name);
            port_counter++;
            b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), &outfile);
        }
        iter = iter->next_node;
    }
    b_fwrite((const uint8_t *)magic_properties, strlen_c(magic_properties), &outfile);
    b_fwrite((const uint8_t *)magic_bbox, strlen_c(magic_bbox), &outfile);
    sprintf(strbuff, "%d %d %u %u\n", 0, 0, (routing_area.width + 2) * opts.routing_width + offset_x + opts.track_width, (routing_area.height + 2) * opts.routing_height + offset_y + opts.track_height);
    b_fwrite((uint8_t *)strbuff, strlen_c(strbuff), &outfile);
    if(info_str) b_fwrite((const uint8_t *)info_str, strlen_c(info_str), &outfile);
    b_fwrite((const uint8_t *)magic_end, strlen_c(magic_end), &outfile);
    b_fclose(&outfile);
    return 0;
}
