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

#ifdef VISUALIZE
#include <png.h>
#include <math.h>
#include <stdlib.h>
#endif

Point r_effective_input_loc(CellMapping* mapping, SCL* scl, uint8_t idx) {
    uint8_t odd = (mapping->y / scl->cell_height) & 1;
    Point orig = mapping->cell->input_locs[mapping->size_idx][idx];
    if(orig.y == 0 && orig.x == 0) return orig;
    if(!odd) return orig;
    Point ret = {.x = orig.x, .y = scl->cell_height - 1 - orig.y};
    return ret;
}

Point r_effective_output_loc(CellMapping* mapping, SCL* scl) {
    uint8_t odd = (mapping->y / scl->cell_height) & 1;
    Point orig = mapping->cell->output_locs[mapping->size_idx];
    if(orig.y == 0 && orig.x == 0) return orig;
    if(!odd) return orig;
    Point ret = {.x = orig.x, .y = scl->cell_height - 1 - orig.y};
    return ret;
}

uint32_t r_dist_abs(uint32_t x1, uint32_t x2) {
    if(x1 >= x2) return x1 - x2;
    return x2 - x1;
}

uint8_t r_set_grid_cell(RoutingGrid* layer, int32_t x, int32_t y, uint8_t direction, cost_t cost) {
    if(x < 0 || y < 0 || x >= layer->width || y >= layer->height) return 1;
    if(cost >= MAX_COST) {
        cost = MAX_COST;
        LOG_ERROR("Maximum routing cost value exceeded at %d %d!", x, y);
    }
    GridCell* cell = layer->grid + ((uint32_t)y * layer->width + (uint32_t)x);
    cell->cost = cost;
    cell->direction = direction;
    return 0;
}

inline GridCell r_get_grid_cell(RoutingGrid* layer, int32_t x, int32_t y) {
    if(x < 0 || y < 0 || x >= layer->width || y >= layer->height) {
        GridCell ret;
        ret.direction = DIR_SPCL;
        ret.cost = OBS_NORMAL;
        return ret;
    }
    GridCell* cell = layer->grid + ((uint32_t)y * layer->width + (uint32_t)x);
    return *cell;
}

void r_reset_grid(RoutingGrid* layer, uint8_t convert_sources) {
    //Clear temporary values (all that aren’t obstructions)
    //Optionally convert OBS_SOURCE to OBS_NORMAL
    #ifdef GRID_IN_MEMORY
    for(uint32_t i = 0; i < layer->total_cells; i++) {
        GridCell* cell = layer->grid + i;
        if(cell->direction == DIR_SPCL && (cell->cost & ~2) == OBS_SOURCE && convert_sources) cell->cost = cell->cost == OBS_SOURCE ? OBS_NORMAL : OBS_VIA;
        if(cell->direction != DIR_SPCL) {
            cell->direction = 0;
            cell->cost = 0;
        }
    }
    #else
    for(uint32_t i = 0; i < layer->width; i++) {
        for(uint32_t j = 0; j < layer->height; j++) {
            GridCell cell = r_get_grid_cell(layer, i, j);
            if(cell.direction == DIR_SPCL && (cell.cost & ~2) == OBS_SOURCE && convert_sources) r_set_grid_cell(layer, i, j, DIR_SPCL, cell.cost == OBS_SOURCE ? OBS_NORMAL : OBS_VIA);
            if(cell.direction != DIR_SPCL) r_set_grid_cell(layer, i, j, 0, 0);
        }
    }
    #endif
}

void r_place_pin(RoutingGrid* layer, uint32_t offset_x, uint32_t offset_y, Point p) {
    if(p.x == 0 && p.y == 0) return;
    r_set_grid_cell(layer, offset_x + p.x, offset_y + p.y, DIR_SPCL, OBS_PIN);
}

void r_visualize_layer(RoutingGrid* layer, WavefrontCell* wavefront, uint32_t wavefront_size, uint32_t layer_no) {
#ifdef VISUALIZE
    const uint64_t img_width = layer->width;
    const uint64_t img_height = layer->height;
    png_infop info_ptr = NULL;
    png_structp png_ptr = NULL;
    png_byte** row_pointers = NULL;
    ftype fp;
    char filename[32];
    sprintf(filename, "renders/layer_%02u.png", layer_no);
    png_ptr = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if(!png_ptr) goto route_render_failed;
    info_ptr = png_create_info_struct(png_ptr);
    if(!info_ptr) goto route_render_failed;
    if(setjmp(png_jmpbuf(png_ptr))) goto route_render_failed;
    png_set_IHDR(png_ptr, info_ptr, img_width, img_height, 8, PNG_COLOR_TYPE_RGB, PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    row_pointers = png_malloc(png_ptr, img_height * sizeof(png_byte *));

    for(uint32_t y = 0; y < img_height; y++) {
        png_byte *row = png_malloc(png_ptr, sizeof(uint8_t) * img_width * 3);
        row_pointers[y] = row;
        memset_c((char*)row, 0, sizeof(uint8_t) * img_width * 3);
    }

    cost_t max_cost = 1;
    cost_t min_cost = -1;
    for(uint64_t i = 0; i < img_width; i++) {
        for(uint64_t j = 0; j < img_height; j++) {
            GridCell cell = r_get_grid_cell(layer, i, j);
            if(cell.direction != DIR_SPCL && cell.direction != 0) {
                if(cell.cost > max_cost) max_cost = cell.cost;
                if(cell.cost < min_cost) min_cost = cell.cost;
            }
        }
    }
    max_cost -= min_cost;
    for(uint64_t i = 0; i < img_width; i++) {
        for(uint64_t j = 0; j < img_height; j++) {
            GridCell cell = r_get_grid_cell(layer, i, j);
            uint8_t r = 0;
            uint8_t g = 0;
            uint8_t b = 0;
            if(cell.direction == DIR_SPCL) {
                if(cell.cost == OBS_NORMAL) {
                    r = 255;
                    g = 255;
                }
                else if((cell.cost & ~3) == OBS_PIN) {
                    g = 255;
                    b = 255;
                }
                else if(cell.cost == OBS_VIA) {
                    r = 255;
                    g = 255;
                }else {
                    r = 255;
                    g = 255;
                    b = 255;
                }
            }else if(cell.direction == 0 || cell.cost == 0) {}
            else {
                float relative_cost = 1.0f - (float)(cell.cost - min_cost) / (float)max_cost;
                uint32_t c = p_get_color(relative_cost * 6000);
                r = c >> 16;
                g = c >> 8;
                b = c;
            }
            row_pointers[img_height - j - 1][i * 3] = r;
            row_pointers[img_height - j - 1][i * 3 + 1] = g;
            row_pointers[img_height - j - 1][i * 3 + 2] = b;
        }
    }

    if(wavefront && wavefront_size) {
        for(uint32_t i = 0; i < wavefront_size; i++) {
            if(wavefront[i].layer != layer_no) continue;
            row_pointers[img_height - 1 - wavefront[i].y][wavefront[i].x * 3] ^= 0xFF;
            row_pointers[img_height - 1 - wavefront[i].y][wavefront[i].x * 3 + 1] ^= 0xFF;
            row_pointers[img_height - 1 - wavefront[i].y][wavefront[i].x * 3 + 2] ^= 0xFF;
        }
    }

    fp = b_fopen(filename, FILE_DIR_WRITE);
    if(!fp) {
        LOG_WARNING("Layer visualization failed as output file could not be opened");
        return;
    }
    png_init_io(png_ptr, fp);
    png_set_rows(png_ptr, info_ptr, row_pointers);
    png_write_png(png_ptr, info_ptr, PNG_TRANSFORM_IDENTITY, NULL);
    b_fclose(&fp);
    for(uint32_t y = 0; y < img_height; y++) png_free(png_ptr, row_pointers[y]);
    png_free(png_ptr, row_pointers);
    png_destroy_write_struct(&png_ptr, &info_ptr);
    return;
route_render_failed:
    if(png_ptr || info_ptr) png_destroy_write_struct(&png_ptr, &info_ptr);
    if(row_pointers) png_free(png_ptr, row_pointers);
    LOG_WARNING("Layer visualization failed as PNG file could not be generated and saved");
#endif
}

void r_visualize_layers(RoutingGrid* layers, uint8_t num_layers, WavefrontCell* wavefront, uint32_t wavefront_size) {
    for(uint8_t i = 0; i < num_layers; i++) {
        r_visualize_layer(layers + i, wavefront, wavefront_size, i);
    }
}

void r_visualize_routing(Rect routing_area, SCL* scl, CellMapping* placements, uint32_t file_no, uint8_t num_layers, PDN* pdn) {
#ifdef VISUALIZE
    const uint64_t img_width = routing_area.width * 3;
    const uint64_t img_height = routing_area.height * 3;
    png_infop info_ptr = NULL;
    png_structp png_ptr = NULL;
    png_byte** row_pointers = NULL;
    uint8_t** row_layer_counts = NULL;
    uint16_t** row_pixels = NULL;
    ftype fp;
    char filename[24];
    sprintf(filename, "renders/%04u.png", file_no);
    png_ptr = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if(!png_ptr) goto route_render_failed;
    info_ptr = png_create_info_struct(png_ptr);
    if(!info_ptr) goto route_render_failed;
    if(setjmp(png_jmpbuf(png_ptr))) goto route_render_failed;
    png_set_IHDR(png_ptr, info_ptr, img_width, img_height, 8, PNG_COLOR_TYPE_RGB, PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    row_pointers = png_malloc(png_ptr, img_height * sizeof(png_byte *));
    memset_c((char*)row_pointers, 0, img_height * sizeof(png_byte *));
    row_layer_counts = malloc(sizeof(uint8_t*) * img_height);
    memset_c((char*)row_layer_counts, 0, sizeof(uint8_t*) * img_height);
    row_pixels = malloc(sizeof(uint16_t*) * img_height);
    memset_c((char*)row_pixels, 0, sizeof(uint16_t*) * img_height);
    
    for(uint32_t y = 0; y < img_height; y++) {
        png_byte *row = png_malloc(png_ptr, sizeof(uint8_t) * img_width * 3);
        row_pointers[y] = row;
        memset_c((char*)row, 0, sizeof(uint8_t) * img_width * 3);
        row_layer_counts[y] = malloc(sizeof(uint8_t) * img_width);
        memset_c((char*)row_layer_counts[y], 0, sizeof(uint8_t) * img_width);
        row_pixels[y] = malloc(sizeof(uint16_t) * img_width * 3);
        memset_c((char*)row_pixels[y], 0, sizeof(uint16_t) * img_width * 3);
    }
    
    CellMapping* iter = placements;
    while(iter) {
        uint8_t faded = iter->cell == scl->tap_cell || iter->cell == scl->fill_cell;
        Rect ref;
        ref.x = iter->x * 3;
        ref.y = iter->y * 3;
        ref.width = iter->cell->widths[iter->size_idx] * scl->cell_width * 3;
        ref.height = scl->cell_height * 3;
        uint8_t is_clock = 0;
        if(iter->printable_name) {
            if(strcmp_c(iter->printable_name, "clk") == 0) is_clock = 1;
            else if(strcmp_c(iter->printable_name, "clk_n") == 0) is_clock = 1;
        }
        uint8_t oob = 0;
        for(uint32_t i = 0; i < ref.height; i++) {
            uint32_t y = i + ref.y;
            for(uint32_t j = 0; j < ref.width; j++) {
                uint32_t x = j + ref.x;
                if(y >= img_height || x >= img_width) {
                    oob = 1;
                    continue;
                }
                if(i == 0 || j == 0 || i == ref.height - 1 || j == ref.width - 1) {
                    row_pointers[img_height - y - 1][x*3] = faded ? 96 : 255;
                    row_pointers[img_height - y - 1][x*3+1] = faded ? 96 : 255;
                    row_pointers[img_height - y - 1][x*3+2] = faded ? 96 : 255;
                }else {
                    row_pointers[img_height - y - 1][x*3] = is_clock ? 64 : (faded ? 24 : 64);
                    row_pointers[img_height - y - 1][x*3+1] = is_clock ? 196 : (faded ? 24 : 64);
                    row_pointers[img_height - y - 1][x*3+2] = is_clock ? 196 : (faded ? 24 : 64);
                }
            }
        }
        if(oob) LOG_WARNING("OUT OF BOUNDS!");
        iter = iter->next_node;
    }

    const uint8_t layer_reds[] = {255, 96, 8, 255, 255, 255, 0};
    const uint8_t layer_greens[] = {64, 128, 255, 255, 255, 255, 0};
    const uint8_t layer_blues[] = {32, 255, 15, 255, 255, 255, 0};

    for(uint32_t i = 0; i < pdn->num_stripes; i++) {
        PDNStripe stripe = pdn->stripes[i];
        for(uint32_t j = 0; j < img_height; j++) {
            for(uint8_t k = 0; k < stripe.width; k++) {
                uint32_t x = (stripe.x + k) * 3;
                for(uint8_t l = 0; l < 3; l++) {
                    row_pixels[j][x*3] += layer_reds[num_layers-1];
                    row_pixels[j][x*3+1] += layer_greens[num_layers-1];
                    row_pixels[j][x*3+2] += layer_blues[num_layers-1];
                    row_layer_counts[j][x]++;
                    x++;
                }
            }
        }
    }

    iter = placements;
    while(iter) {
        for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
            Routing* r = iter->routings[i];
            if(r == NULL) continue;
            Point p = r_effective_input_loc(iter, scl, i);
            p.x += iter->x;
            p.y += iter->y;
            p.x *= 3;
            p.y *= 3;
            p.x += 1;
            p.y += 1;
            uint8_t layer = 0;
            for(uint16_t j = 0; j < r->num_steps; j++) {
                RoutingStep step = r->steps[j];
                for(uint16_t k = 0; k < step.len * 3; k++) {
                    if(p.y < 0 || p.x < 0 || p.y >= img_height || p.x >= img_width) {
                        LOG_WARNING("OUT OF BOUNDS!");
                        continue;
                    }
                    row_pixels[p.y][p.x*3] += layer_reds[layer/3];
                    row_pixels[p.y][p.x*3+1] += layer_greens[layer/3];
                    row_pixels[p.y][p.x*3+2] += layer_blues[layer/3];
                    row_layer_counts[p.y][p.x]++;
                    switch(step.direction) {
                        default:

                            break;
                        case DIR_NORTH:
                            p.y++;
                            break;
                        case DIR_SOUTH:
                            p.y--;
                            break;
                        case DIR_EAST:
                            p.x++;
                            break;
                        case DIR_WEST:
                            p.x--;
                            break;
                        case DIR_UP:
                            layer++;
                            break;
                        case DIR_DOWN:
                            layer--;
                            break;
                    }
                }
            }
        }
        iter = iter->next_node;
    }

    for(uint64_t y = 0; y < img_height; y++) {
        for(uint64_t x = 0; x < img_width; x++) {
            uint8_t div = row_layer_counts[y][x];
            if(div == 0) continue;
            row_pointers[img_height - y - 1][x*3] = row_pixels[y][x*3] / div;
            row_pointers[img_height - y - 1][x*3+1] = row_pixels[y][x*3+1] / div;
            row_pointers[img_height - y - 1][x*3+2] = row_pixels[y][x*3+2] / div;
        }
    }

    iter = placements;
    while(iter) {
        Point p = r_effective_output_loc(iter, scl);
        uint32_t x = (p.x + iter->x) * 3 + 1;
        uint32_t y = (p.y + iter->y) * 3 + 1;
        if(y >= img_height || x >= img_width) {
            LOG_WARNING("OUT OF BOUNDS!");
            iter = iter->next_node;
            continue;
        }
        if(p.x != 0 || p.y != 0) {
            row_pointers[img_height - y - 1][x*3] = 255;
            row_pointers[img_height - y - 1][x*3+1] = 32;
            row_pointers[img_height - y - 1][x*3+2] = 255;
        }
        for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
            p = r_effective_input_loc(iter, scl, i);
            if(p.x == 0 && p.y == 0) continue;
            x = (p.x + iter->x) * 3 + 1;
            y = (p.y + iter->y) * 3 + 1;
            if(y >= img_height || x >= img_width) {
                LOG_WARNING("OUT OF BOUNDS!");
                continue;
            }
            row_pointers[img_height - y - 1][x*3] = 32;
            row_pointers[img_height - y - 1][x*3+1] = 255;
            row_pointers[img_height - y - 1][x*3+2] = 32;
        }
        
        iter = iter->next_node;
    }
    
    fp = b_fopen(filename, FILE_DIR_WRITE);
    if(!fp) {
        LOG_WARNING("Router visualization failed as output file could not be opened");
        return;
    }
    png_init_io(png_ptr, fp);
    png_set_rows(png_ptr, info_ptr, row_pointers);
    png_write_png(png_ptr, info_ptr, PNG_TRANSFORM_IDENTITY, NULL);
    b_fclose(&fp);
    for(uint32_t y = 0; y < img_height; y++) {
        png_free(png_ptr, row_pointers[y]);
        free(row_layer_counts[y]);
        free(row_pixels[y]);
    }
    free(row_layer_counts);
    free(row_pixels);
    png_free(png_ptr, row_pointers);
    png_destroy_write_struct(&png_ptr, &info_ptr);
    return;
route_render_failed:
    if(png_ptr || info_ptr) png_destroy_write_struct(&png_ptr, &info_ptr);
    if(row_pointers) png_free(png_ptr, row_pointers);
    if(row_layer_counts) free_c(row_layer_counts);
    if(row_pixels) free_c(row_pixels);
    LOG_WARNING("Router visualization failed as PNG file could not be generated and saved");
#endif
}

uint8_t r_inv_direction(uint8_t direction) {
    switch(direction) {
        default:
            return 0; //What?
        case DIR_NORTH:
            return DIR_SOUTH;
        case DIR_SOUTH:
            return DIR_NORTH;
        case DIR_EAST:
            return DIR_WEST;
        case DIR_WEST:
            return DIR_EAST;
        case DIR_UP:
            return DIR_DOWN;
        case DIR_DOWN:
            return DIR_UP;
    }
}

uint32_t r_targ_distance(RoutingTarget target, int16_t x, int16_t y) {
    int32_t dist1 = target.x - x;
    if(dist1 < 0) dist1 = -dist1;
    int32_t dist2 = target.y - y;
    if(dist2 < 0) dist2 = -dist2;
    return dist1 + dist2;
}

uint32_t r_closest_targ_distance(RoutingTarget* target_list, uint16_t num_targets, int16_t x, int16_t y, RoutingTarget** closest) {
    if(closest) *closest = NULL;
    uint32_t closest_dist = 0xFFFFFF;
    for(uint16_t i = 0; i < num_targets; i++) {
        if(target_list[i].reached) continue;
        uint32_t dist = r_targ_distance(target_list[i], x, y);
        if(dist < closest_dist) {
            closest_dist = dist;
            if(closest) *closest = target_list + i;
        }
    }
    return closest_dist;
}

inline void r_apply_dir(uint8_t dir, int16_t* x, int16_t* y, uint8_t* layer) {
    switch(dir) {
        default:
            break; //What?
        case DIR_NORTH:
            *y = *y + 1;
            break;
        case DIR_SOUTH:
            *y = *y - 1;
            break;
        case DIR_EAST:
            *x = *x + 1;
            break;
        case DIR_WEST:
            *x = *x - 1;
            break;
        case DIR_UP:
            *layer = *layer + 1;
            break;
        case DIR_DOWN:
            *layer = *layer - 1;
            break;
    }
}

static inline uint8_t r_is_committed_via(GridCell cell) {
    return cell.direction == DIR_SPCL && (cell.cost == OBS_VIA || cell.cost == OBS_SOURCE_VIA);
}

uint8_t r_is_target_pin(RoutingTarget* target_list, uint16_t num_targets, int16_t x, int16_t y, uint8_t* reached) {
    for(uint16_t i = 0; i < num_targets; i++) {
        if(target_list[i].x == x && target_list[i].y == y) {
            if(reached) *reached = target_list[i].reached;
            return 1;
        }
    }
    return 0;
}

uint8_t r_try_expand(RoutingGrid* layers, uint8_t num_layers, uint8_t direction, WavefrontCell source, cost_t cost, RoutingTarget* target_list, uint16_t num_targets, WavefrontCell* wavefront, uint32_t* wavefront_size_p, WavefrontCell* match_out, Point routing_source, cost_t pin_penalty, cost_t against_target_penalty, uint16_t* target_idx_out) {
    int16_t x = source.x;
    int16_t y = source.y;
    uint8_t layer = source.layer;
    if(x < 0 || y < 0) return 1;
    if(direction == DIR_UP && layer >= num_layers - 1) return 1;
    if(direction == DIR_DOWN && layer == 0) return 1;
    const uint8_t is_updown = direction == DIR_UP || direction == DIR_DOWN;
    RoutingTarget* closest_target = NULL;
    uint32_t old_distance = is_updown ? 0 : r_closest_targ_distance(target_list, num_targets, x, y, &closest_target);
    r_apply_dir(direction, &x, &y, &layer);
    if(x < 0 || y < 0) return 1;
    if(match_out) {
        match_out->x = x;
        match_out->y = y;
        match_out->layer = layer;
    }

    GridCell cell,below_cell,above_cell;
    above_cell = r_get_grid_cell(layers + layer, x, y + 1);
    if(above_cell.cost == OBS_VIA && above_cell.direction == DIR_SPCL) return 1;
    below_cell = r_get_grid_cell(layers + layer, x, y - 1);
    if(below_cell.cost == OBS_VIA && below_cell.direction == DIR_SPCL) return 1;
    uint8_t above_target_reached = 0;
    uint8_t below_target_reached = 0;
    uint8_t is_above_cell_target = r_is_target_pin(target_list, num_targets, x, y + 1, &above_target_reached);
    uint8_t is_below_cell_target = r_is_target_pin(target_list, num_targets, x, y - 1, &below_target_reached);
    if(below_cell.cost == OBS_SOURCE_VIA && below_cell.direction == DIR_SPCL && direction != DIR_NORTH) return 1;
    if(above_cell.cost == OBS_SOURCE_VIA && above_cell.direction == DIR_SPCL && direction != DIR_SOUTH) return 1;
    above_cell = r_get_grid_cell(layers, x, y + 1);
    below_cell = r_get_grid_cell(layers, x, y - 1);
    if(below_cell.cost == OBS_PIN && below_cell.direction == DIR_SPCL) {
        if(!is_below_cell_target && (x != routing_source.x || y - 1 != routing_source.y)) return 1;
        if(x == routing_source.x && y - 1 == routing_source.y && direction != DIR_NORTH) return 1;
        if(is_below_cell_target && below_target_reached && direction != DIR_NORTH) return 1;
    }
    if(above_cell.cost == OBS_PIN && above_cell.direction == DIR_SPCL) {
        if(!is_above_cell_target && (x != routing_source.x || y + 1 != routing_source.y)) return 1;
        if(x == routing_source.x && y + 1 == routing_source.y && direction != DIR_SOUTH) return 1;
        if(is_above_cell_target && above_target_reached && direction != DIR_SOUTH) return 1;
    }

    cell = r_get_grid_cell(layers + layer, x, y);
    if(cell.direction == DIR_SPCL) {
        for(uint16_t i = 0; i < num_targets; i++) {
            if(target_list[i].x == x && target_list[i].y == y && !target_list[i].reached && layer == 0) {
                //Only report the hit: the caller marks the target reached once it builds the route to it,
                //otherwise a hit that is not routed (a second hit from the same cell, or a hit while seeding)
                //leaves the target marked reached with no wire to it.
                if(target_idx_out) *target_idx_out = i;
                return 2; //Reached a target
            }
        }
        return 1; //Obstruction
    }

    if(layer == 1) {
        below_cell = r_get_grid_cell(layers, x, y);
        if(below_cell.direction == DIR_SPCL && below_cell.cost == OBS_PIN) {
            uint8_t is_okay = x == routing_source.x && y == routing_source.y;
            if(!is_okay) is_okay = r_is_target_pin(target_list, num_targets, x, y, NULL);
            if(!is_okay) return 1;
        }
    }

    int32_t dist_diff = 0;
    if(is_updown) dist_diff = direction == DIR_DOWN ? -1 : 1;
    else if(closest_target) {
        uint32_t new_distance = r_targ_distance(*closest_target, x, y);
        dist_diff = new_distance - old_distance;
    }

    for(uint8_t i = 0; i < 2; i++) {
        int16_t x_1 = i == 0 ? x - 1 : x + 1;
        GridCell cell3 = r_get_grid_cell(layers, x_1, y);
        if(cell3.direction != DIR_SPCL || cell3.cost != OBS_PIN) continue;
        uint8_t is_fine = x_1 == routing_source.x && y == routing_source.y;
        if(!is_fine) is_fine = r_is_target_pin(target_list, num_targets, x_1, y, NULL);
        if(is_fine) continue;
        cost += pin_penalty; //Penalized for getting too close to a pin
        //return 1;
    }
    //if(dist_diff < 0 && cost > -dist_diff + 1 && layer == 0) cost += dist_diff;
    if(dist_diff > 0) cost += dist_diff * against_target_penalty;
    //Off-grid coordinates should return as obstructions, conveniently early-returning this function
    if(cell.direction != 0 && cell.cost <= cost) return 0; //Cell already expanded into at a lower (or equal) cost
    direction = r_inv_direction(direction);
    if(r_set_grid_cell(layers + layer, x, y, direction, cost)) return 1; //Probably just out of bounds, but still odd

    uint32_t wavefront_size = *wavefront_size_p;
    if(cell.direction != 0) {
        //Only run this if we expanded into an existing cell
        for(uint32_t i = 0; i < wavefront_size; i++) {
            WavefrontCell cell2 = wavefront[i];
            if(cell2.layer == layer && cell2.x == x && cell2.y == y) {
                //Already in wavefront, applying bubblesort
                for(uint32_t j = i; j < wavefront_size - 1; j++) {
                    cell2 = wavefront[j + 1];
                    cell = r_get_grid_cell(layers + cell2.layer, cell2.x, cell2.y);
                    if(cell.cost < cost) return 0;
                    wavefront[j + 1] = wavefront[j];
                    wavefront[j] = cell2;
                }
                return 0;
            }
        }
    }
    *wavefront_size_p = wavefront_size + 1;
    if(wavefront_size == 0) {
        wavefront->x = x;
        wavefront->y = y;
        wavefront->layer = layer;
        return 0;
    }

    uint32_t idx;
    if(wavefront_size < 8) {
        for(idx = 0; idx < wavefront_size; idx++) {
            WavefrontCell cell2 = wavefront[idx];
            cell = r_get_grid_cell(layers + cell2.layer, cell2.x, cell2.y);
            if(cell.direction == DIR_SPCL) continue; //What?
            if(cell.cost < cost) break;
        }
    }else {
        WavefrontCell cell2 = wavefront[wavefront_size - 1];
        cell = r_get_grid_cell(layers + cell2.layer, cell2.x, cell2.y);
        if(cell.cost >= cost) idx = wavefront_size;
        else {
            uint32_t idx_l = 0;
            uint32_t idx_r = wavefront_size - 1;
            while(idx_l < idx_r) {
                uint32_t mid = (idx_r - idx_l) / 2 + idx_l;
                cell2 = wavefront[mid];
                cell = r_get_grid_cell(layers + cell2.layer, cell2.x, cell2.y);
                if(cell.cost < cost) {
                    idx_r = mid;
                }else {
                    idx_l = mid + 1;
                }
            }
            idx = idx_l;
        }
    }
    
    if(idx == wavefront_size) {
        wavefront[idx].x = x;
        wavefront[idx].y = y;
        wavefront[idx].layer = layer;
    }else {
        //Insert before the marked cell
        for(uint32_t j = wavefront_size; j > idx; j--) {
            wavefront[j] = wavefront[j - 1];
        }
        wavefront[idx].x = x;
        wavefront[idx].y = y;
        wavefront[idx].layer = layer;
    }
    return 0; //Expansion complete
}

//Count input pins whose driver lists this cell as a fanout target, yet which received no routing.
//Every such pin should have been connected; a non-zero result means an open net in the output.
uint32_t r_count_unrouted_inputs(CellMapping* placements) {
    uint32_t unrouted = 0;
    for(CellMapping* iter = placements; iter; iter = iter->next_node) {
        for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
            CellMapping* driver = iter->cell_inputs[i];
            if(driver == NULL || iter->routings[i] != NULL) continue;
            uint8_t is_target = 0;
            for(uint16_t j = 0; j < driver->num_outputs; j++) if(driver->cell_outputs[j] == iter) is_target = 1;
            if(!is_target) continue;
            unrouted++;
        }
    }
    return unrouted;
}

uint8_t route(CellMapping* placements, SCL* scl, Rect core_area, uint8_t num_layers, cost_t against_dir_penalty, cost_t via_penalty, cost_t pin_penalty, cost_t against_target_penalty, uint8_t min_via_spacing, uint8_t fast_and_ugly, PDN* pdn) {
    Rect routing_area = {.x = 0, .y = 0, .width = core_area.width * scl->cell_width, .height = core_area.height * scl->cell_height};
    if(routing_area.width >= MAX_GRID_SIZE || routing_area.height >= MAX_GRID_SIZE) {
        LOG_ERROR("Max grid size exceeded!");
        LOG_ERROR("Grid size is %u %u, maximum is %u %u", routing_area.width, routing_area.height, MAX_GRID_SIZE, MAX_GRID_SIZE);
        return 1;
    }
    WavefrontCell* wavefront = NULL;
    uint64_t total_alloc = sizeof(RoutingGrid) * num_layers;
    RoutingGrid* layers = (RoutingGrid*)malloc_c(total_alloc);
    if(layers == NULL) goto route_early_malloc_ret;
    memset_c((char*)layers, 0, total_alloc);
    for(uint8_t i = 0; i < num_layers; i++) {
        layers[i].width = routing_area.width;
        layers[i].height = routing_area.height;
        layers[i].total_cells = (uint32_t)layers[i].width * (uint32_t)layers[i].height;
        uint32_t s = sizeof(GridCell) * layers[i].total_cells;
        layers[i].grid = (GridCell*)malloc_c(s);
        if(layers[i].grid == NULL) goto route_early_malloc_ret;
        memset_c((char*)layers[i].grid, 0, s);
        total_alloc += s;
    }
    uint32_t wavefont_elems = (routing_area.width * routing_area.height);
    uint64_t wavefront_bytes = (wavefont_elems + 16) * sizeof(WavefrontCell);
    total_alloc += wavefront_bytes;
    wavefront = (WavefrontCell*)malloc_c(wavefront_bytes);
    if(wavefront == NULL) goto route_early_malloc_ret;
    LOG_INFO("Allocated %lu KiB for routing of which %lu KiB is for the wavefront", total_alloc>>10, wavefront_bytes>>10);
    dynmem_stat();
    CellMapping* iter = placements;
    uint32_t total_count = 0; //Used later during sorting
    while(iter) {
        total_count++;
        //Adjust cell positions to routing grid coordinates
        iter->x *= scl->cell_width;
        iter->y *= scl->cell_height;
        iter = iter->next_node;
    }
    LOG_INFO("Sorting by estimated wire length");
    while(total_count > 2) {
        uint32_t swapped = 0;
        total_count--;
        iter = placements->next_node;
        uint32_t i = 0;
        while(iter) {
            i++;
            if(i == total_count) break;
            if(iter->next_node->wire_len < iter->wire_len) {
                CellMapping* prev = iter->prev_node;
                CellMapping* next = iter->next_node;
                CellMapping* nextnext = next->next_node;
                if(nextnext) nextnext->prev_node = iter;
                if(prev) prev->next_node = next;
                iter->prev_node = next;
                next->next_node = iter;
                iter->next_node = nextnext;
                next->prev_node = prev;
                swapped++;
                continue;
            }
            iter = iter->next_node;
        }
        if(swapped == 0) break;
    }
    LOG_INFO("Obstruction placement");
    for(iter = placements; iter; iter = iter->next_node) {
        StandardCell* cell = iter->cell;
        uint8_t blockage_val = cell->m2blockage[iter->size_idx];
        if(blockage_val) {
            blockage_val &= 0x7F;
            uint8_t blockage_w = cell->m2blockage_width[iter->size_idx];
            if(blockage_w == 0) continue;
            uint32_t start_x = iter->x + blockage_val * scl->cell_width;
            for(uint32_t i = start_x; i < start_x + blockage_w * scl->cell_width; i++) {
                for(uint32_t j = iter->y; j < iter->y + scl->cell_height; j++) {
                    r_set_grid_cell(layers, i, j, DIR_SPCL, OBS_NORMAL);
                }
            }
        }
    }
    LOG_INFO("Pin placement");
    iter = placements;
    while(iter) {
        Point p = r_effective_output_loc(iter, scl);
        r_place_pin(layers, iter->x, iter->y, p);
        for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
            p = r_effective_input_loc(iter, scl, i);
            r_place_pin(layers, iter->x, iter->y, p);
        }
        iter = iter->next_node;
    }
    LOG_INFO("PDN Obstruction placement");
    for(uint16_t i = 0; i < pdn->num_stripes; i++) {
        PDNStripe stripe = pdn->stripes[i];
        for(uint32_t j = 0; j < routing_area.height; j++) {
            for(uint8_t k = 0; k < stripe.width; k++) r_set_grid_cell(layers + num_layers - 1, stripe.x + k, j, DIR_SPCL, OBS_NORMAL);
        }
        for(uint32_t j = 0; j < routing_area.height; j += scl->cell_height) {
            if(((j / scl->cell_height) & 1) == stripe.type) {
                for(uint8_t k = 0; k < stripe.width; k++) for(uint8_t l = 0; l < num_layers - 1; l++) r_set_grid_cell(layers + l, stripe.x + k, j, DIR_SPCL, OBS_VIA);
            }
        }
        if(stripe.type == TYPE_GND && routing_area.height > 0 && ((routing_area.height / scl->cell_height) & 1) == 0) {
            for(uint8_t k = 0; k < stripe.width; k++) for(uint8_t l = 0; l < num_layers - 1; l++) r_set_grid_cell(layers + l, stripe.x + k, routing_area.height - 1, DIR_SPCL, OBS_VIA);
        }
    }
    
    r_visualize_routing(routing_area, scl, placements, 1000, num_layers, pdn);
    
    uint32_t total_mappings = 0;
    iter = placements;
    while(iter) {
        if(iter->num_outputs) total_mappings++;
        iter = iter->next_node;
    }

    LOG_INFO("Routing");
    iter = placements;
    uint32_t to_route = 0xFFFFFFFF;
    uint32_t routed = 0;
    float last_percent = 0;
    uint64_t total_wl = 0;
    while(iter) {
        StandardCell* cell = iter->cell;
        if(iter->num_outputs) {
            routed++;
            //Route output of this cell
            uint8_t has_m2_targets = 0;
            uint16_t num_targets = 0;
            for(uint32_t i = 0; i < iter->num_outputs; i++) {
                CellMapping* target_mapping = iter->cell_outputs[i];
                uint8_t seen = 0;
                for(uint32_t k = 0; k < i; k++) if(iter->cell_outputs[k] == target_mapping) {
                    seen = 1;
                    break;
                }
                if(seen) continue;
                uint8_t found = 0;
                for(uint8_t in_idx = 0; in_idx < CELL_MAX_INPUTS; in_idx++) {
                    if(target_mapping->cell_inputs[in_idx] == iter) {
                        num_targets++;
                        found = 1;
                    }
                }
                if(!found) {
                    LOG_ERROR("Driving cell %s is not listed in cell_inputs[] of target cell %s", cell->name, target_mapping->cell->name);
                    goto route_dealloc_ret;
                }
            }
            RoutingTarget* target_list = (RoutingTarget*)malloc_c(sizeof(RoutingTarget) * num_targets);
            if(target_list == NULL) goto route_early_malloc_ret;
            uint16_t targ_i = 0;
            for(uint32_t i = 0; i < iter->num_outputs; i++) {
                CellMapping* target_mapping = iter->cell_outputs[i];
                uint8_t seen = 0;
                for(uint32_t k = 0; k < i; k++) if(iter->cell_outputs[k] == target_mapping) {
                    seen = 1;
                    break;
                }
                if(seen) continue;
                if(target_mapping->cell->m2blockage[target_mapping->size_idx]) has_m2_targets = 1;
                for(uint8_t in_idx = 0; in_idx < CELL_MAX_INPUTS; in_idx++) {
                    if(target_mapping->cell_inputs[in_idx] != iter) continue;
                    Point input_loc = r_effective_input_loc(target_mapping, scl, in_idx);
                    target_list[targ_i].x = target_mapping->x + input_loc.x;
                    target_list[targ_i].y = target_mapping->y + input_loc.y;
                    target_list[targ_i].mapping = target_mapping;
                    target_list[targ_i].in_idx = in_idx;
                    target_list[targ_i].reached = 0;
                    if(target_list[targ_i].x < 0 || target_list[targ_i].y < 0 || target_list[targ_i].x >= (int32_t)routing_area.width || target_list[targ_i].y >= (int32_t)routing_area.height) {
                        LOG_ERROR("Routing target is outside of layout area");
                        free_c(target_list);
                        goto route_dealloc_ret;
                    }
                    targ_i++;
                }
            }
            memset_c((char*)wavefront, 0, wavefront_bytes);

            Point output_loc = r_effective_output_loc(iter, scl);
            Point source_location;
            source_location.x = iter->x + output_loc.x;
            source_location.y = iter->y + output_loc.y;
            //LOG_WARNING("(%ld %ld) ->", source_location.x, source_location.y);
            if(source_location.x < 0 || source_location.y < 0 || source_location.x >= (int32_t)routing_area.width || source_location.y >= (int32_t)routing_area.height) {
                LOG_ERROR("Routing source is outside of layout area");
                free_c(target_list);
                goto route_dealloc_ret;
            }
            uint32_t wavefront_size = 1;
            wavefront[0].x = source_location.x;
            wavefront[0].y = source_location.y;

            for(uint8_t i = 0; i < num_layers; i++) r_reset_grid(layers + i, 0);
            //LOG_DEBUG("Net has a fanout of %u", iter->num_outputs);
            //uint8_t route_counter = 0;
            uint8_t trying_harder = !fast_and_ugly;
            //A seeding expansion below can land directly on an unreached target. That target may have no other free
            //neighbour, so the hit is kept and routed as a one-step connection instead of being searched for again.
            uint16_t seed_hit_idx = 0xFFFF;
            uint8_t seed_hit_dir = 0;
            while(1) {
                //LOG_DEBUG("Route next (%u/%u)", route_counter, iter->num_outputs);
                //uint64_t start_time = b_time();
                //route_counter++;
                
                //Expand
                uint16_t target_idx = 0xFFFF;
                uint8_t run_dir = 0;
                if(seed_hit_idx != 0xFFFF) {
                    target_idx = seed_hit_idx;
                    run_dir = seed_hit_dir;
                    seed_hit_idx = 0xFFFF;
                }else while(1) {
                    if(wavefront_size == 0/* || b_time() - start_time > 60*/) {
                        if(trying_harder) {
                            LOG_ERROR("Unable to find connection");
                            r_visualize_layers(layers, num_layers, wavefront, wavefront_size);
                            log_error_line_start();
                            printf("(%d %d) -> ", source_location.x, source_location.y);
                            for(uint16_t i = 0; i < num_targets; i++) {
                                if(target_list[i].reached == 0) printf("(%d %d) ", target_list[i].x, target_list[i].y);
                            }
                            printf("\r\n");
                            log_line_end();
                            free_c(target_list);
                            goto route_dealloc_ret;
                        }
                        LOG_WARNING("Retrying with extra sources...");
                        trying_harder = 1;
                        //route_counter--;
                        for(uint8_t i = 0; i < num_layers; i++) r_reset_grid(layers + i, 0);
                        goto retry_route;
                    }
                    if(wavefront_size >= wavefont_elems - 16) {
                        LOG_ERROR("Wavefront overflow");
                        r_visualize_layers(layers, num_layers, wavefront, 0);
                        free_c(target_list);
                        goto route_dealloc_ret;
                    }
                    WavefrontCell top = wavefront[--wavefront_size];
                    
                    GridCell cell = r_get_grid_cell(layers + top.layer, top.x, top.y);
                    RoutingTarget* closest = NULL;
                    r_closest_targ_distance(target_list, num_targets, top.x, top.y, &closest);
                    //if(top.layer == 0) { LOG_WARNING("%u %u %u", top.x, top.y, cell.cost); }
                    uint8_t on_source_pin = top.x == source_location.x && top.y == source_location.y && top.layer == 0;
                    if(on_source_pin) cell.cost = 1;
                    if(cell.direction == DIR_SPCL && (cell.cost & ~2) == OBS_SOURCE) cell.cost = r_closest_targ_distance(target_list, num_targets, top.x, top.y, NULL);
                    uint8_t preferred_dir = top.layer & 1;
                    cost_t cost_horizontal = cell.cost + 1 + top.layer + (preferred_dir ? 0 : against_dir_penalty);
                    cost_t cost_vertical = cell.cost + 1 + top.layer + (preferred_dir ? against_dir_penalty : 0);
                    uint8_t above_pin = 0;
                    if(top.layer > 0) {
                        for(uint16_t i = 0; i < num_targets; i++) {
                            RoutingTarget targ = target_list[i];
                            if(targ.reached) continue;
                            if(targ.x == top.x && targ.y == top.y) above_pin = 1;
                        }
                    }
                    uint8_t can_via_here = 1;
                    uint8_t can_via_up = top.layer < num_layers - 1;
                    uint8_t can_via_down = top.layer > 0;
                    if(can_via_here && !on_source_pin && !above_pin) {
                        GridCell cell2 = r_get_grid_cell(layers + top.layer, top.x, top.y - 1);
                        if(cell2.direction == DIR_SPCL && top.y != 0) can_via_here = 0;
                        cell2 = r_get_grid_cell(layers + top.layer, top.x, top.y + 1);
                        if(cell2.direction == DIR_SPCL && top.y != routing_area.height - 1) can_via_here = 0;
                        can_via_up &= can_via_here;
                        can_via_down &= can_via_here;
                        if(can_via_up) {
                            cell2 = r_get_grid_cell(layers + top.layer + 1, top.x, top.y - 1);
                            if(cell2.direction == DIR_SPCL && top.y != 0) can_via_up = 0;
                            cell2 = r_get_grid_cell(layers + top.layer + 1, top.x, top.y + 1);
                            if(cell2.direction == DIR_SPCL && top.y != routing_area.height - 1) can_via_up = 0;
                        }
                        if(can_via_down) {
                            cell2 = r_get_grid_cell(layers + top.layer - 1, top.x, top.y - 1);
                            if(cell2.direction == DIR_SPCL && top.y != 0) can_via_down = 0;
                            cell2 = r_get_grid_cell(layers + top.layer - 1, top.x, top.y + 1);
                            if(cell2.direction == DIR_SPCL && top.y != routing_area.height - 1) can_via_down = 0;
                        }

                        can_via_here &= can_via_down || can_via_up;

                        if(can_via_here && min_via_spacing) {
                            int32_t x_min = (int32_t)top.x - min_via_spacing;
                            if(x_min < 0) x_min = 0;
                            int32_t y_min = (int32_t)top.y - min_via_spacing;
                            if(y_min < 0) y_min = 0;
                            int32_t x_max = (int32_t)top.x + min_via_spacing;
                            if(x_max >= (int32_t)routing_area.width) x_max = (int32_t)routing_area.width - 1;
                            int32_t y_max = (int32_t)top.y + min_via_spacing;
                            if(y_max >= (int32_t)routing_area.height) y_max = (int32_t)routing_area.height - 1;
                            for(int32_t i = x_min; i <= x_max && (can_via_up || can_via_down); i++) {
                                for(int32_t j = y_min; j <= y_max && (can_via_up || can_via_down); j++) {
                                    GridCell cur = r_get_grid_cell(layers + top.layer, i, j);
                                    uint8_t cur_via = r_is_committed_via(cur);
                                    if(can_via_down) {
                                        GridCell below = r_get_grid_cell(layers + top.layer - 1, i, j);
                                        uint8_t below_via = r_is_committed_via(below) || (top.layer == 1 && below.direction == DIR_SPCL && below.cost == OBS_PIN);
                                        if(cur.direction == DIR_DOWN || below.direction == DIR_UP || (cur_via && below_via)) {
                                            can_via_down = 0;
                                        }
                                    }
                                    if(can_via_up) {
                                        GridCell above = r_get_grid_cell(layers + top.layer + 1, i, j);
                                        uint8_t cur_or_pin = cur_via || (top.layer == 0 && cur.direction == DIR_SPCL && cur.cost == OBS_PIN);
                                        if(cur.direction == DIR_UP || above.direction == DIR_DOWN || (cur_or_pin && r_is_committed_via(above))) {
                                            can_via_up = 0;
                                        }
                                    }
                                }
                            }
                            can_via_here &= can_via_down || can_via_up;
                        }
                    }
                    can_via_up &= can_via_here;
                    can_via_down &= can_via_here;
                    cost_t via_cost_up = 0;
                    cost_t via_cost_down = 0;
                    //Each direction is priced on its own: on the bottom layer can_via_down is always 0 and on the top layer
                    //can_via_up is, so requiring both left those vias without via_penalty.
                    if(can_via_up || can_via_down) {
                        if(on_source_pin || above_pin) via_cost_up = via_cost_down = 1;
                        else {
                            via_cost_up = via_penalty;
                            via_cost_down = via_penalty;
                        }
                        if(has_m2_targets && top.layer == 0) via_cost_up /= 2;
                    }
                    cost_t lowest_target_cost = MAX_COST + 1;
                    target_idx = 0xFFFF;
                    for(uint8_t i = DIR_NORTH; i <= DIR_DOWN; i++) {
                        if(i == DIR_UP && !can_via_up) continue;
                        if(i == DIR_DOWN && !can_via_down) continue;
                        cost_t cost = (i == DIR_NORTH || i == DIR_SOUTH) ? cost_vertical : cost_horizontal;
                        if(i == DIR_UP) cost = cell.cost + 1 + via_cost_up;
                        if(i == DIR_DOWN) cost = cell.cost + 1 + via_cost_down;
                        WavefrontCell temp;
                        uint16_t hit_idx = 0;
                        uint8_t ret = r_try_expand(layers, num_layers, i, top, cost, target_list, num_targets, wavefront, &wavefront_size, &temp, source_location, pin_penalty, against_target_penalty, &hit_idx);
                        if(ret == 2 && cost < lowest_target_cost) {
                            lowest_target_cost = cost;
                            target_idx = hit_idx;
                            run_dir = r_inv_direction(i);
                        }
                    }
                    if(lowest_target_cost != MAX_COST + 1) {
                        //LOG_DEBUG("Connection found");
                        //r_visualize_layers(layers, num_layers, wavefront, 0);
                        break;
                    }
                }

                target_list[target_idx].reached = 1;
                RoutingTarget target_m = target_list[target_idx];
                Routing* r = (Routing*)malloc_c(sizeof(Routing));
                if(r == NULL) {
                    free_c(target_list);
                    goto route_early_malloc_ret;
                }
                r->num_steps = 1;
                uint8_t run_dir_initial = run_dir;
                int16_t run_x = target_m.x;
                int16_t run_y = target_m.y;
                uint8_t run_layer = 0;
                while(1) {
                    r_apply_dir(run_dir, &run_x, &run_y, &run_layer);
                    GridCell cell = r_get_grid_cell(layers + run_layer, run_x, run_y);
                    if(cell.direction == 0) {
                        LOG_ERROR("Got stuck during backtrace");
                        free_c(r);
                        free_c(target_list);
                        goto route_dealloc_ret;
                    }
                    if(cell.direction == DIR_SPCL && (cell.cost & ~3) == OBS_PIN) break;
                    else if(cell.direction == DIR_SPCL) {
                        LOG_ERROR("Ran into obstruction during backtrace at %u(%d %d) %u", run_layer, run_x, run_y, cell.cost);
                        r_visualize_layers(layers, num_layers, wavefront, 0);
                        free_c(r);
                        free_c(target_list);
                        goto route_dealloc_ret;
                    }
                    if(cell.direction != run_dir) {
                        r->num_steps++;
                        run_dir = cell.direction;
                    }
                }
                r->steps = (RoutingStep*)malloc_c(sizeof(RoutingStep) * r->num_steps);
                if(r->steps == NULL) {
                    free_c(r);
                    free_c(target_list);
                    goto route_early_malloc_ret;
                }
                uint16_t run_length = 1;
                run_x = target_m.x;
                run_y = target_m.y;
                run_layer = 0;
                run_dir = run_dir_initial;
                run_length = 1;
                uint16_t run_idx = 0;
                while(1) {
                    r_apply_dir(run_dir, &run_x, &run_y, &run_layer);
                    GridCell cell = r_get_grid_cell(layers + run_layer, run_x, run_y);
                    uint8_t its_over = cell.direction == DIR_SPCL && (cell.cost & ~3) == OBS_PIN;
                    total_wl++;
                    if(cell.direction != run_dir || its_over) {
                        r->steps[run_idx].direction = run_dir;
                        r->steps[run_idx].len = run_length;
                        run_idx++;
                        run_length = 1;
                        run_dir = cell.direction;
                        if(its_over) break;
                    }else run_length++;
                }

                uint8_t all_done = 1;
                for(uint16_t i = 0; i < num_targets; i++) if(target_list[i].reached == 0) {
                    all_done = 0;
                    break;
                }

                if(!all_done) for(uint8_t i = 0; i < num_layers; i++) r_reset_grid(layers + i, 0);
                run_x = target_m.x;
                run_y = target_m.y;
                run_layer = 0;
                wavefront_size = 0;
                for(uint16_t i = 0; i < r->num_steps; i++) {
                    RoutingStep s = r->steps[i];
                    for(uint16_t j = 0; j < s.len; j++) {
                        r_apply_dir(s.direction, &run_x, &run_y, &run_layer);
                        GridCell cell = r_get_grid_cell(layers + run_layer, run_x, run_y);
                        uint8_t is_updown = s.direction == DIR_UP || s.direction == DIR_DOWN;
                        if(!is_updown && cell.direction == DIR_SPCL && (cell.cost & ~3) == OBS_PIN) continue;
                        if(cell.direction != DIR_SPCL || cell.cost != OBS_PIN) {
                            if(r_set_grid_cell(layers + run_layer, run_x, run_y, DIR_SPCL, is_updown ? OBS_SOURCE_VIA : OBS_SOURCE)) {
                                LOG_ERROR("Out-of-bounds access during backtrace %u %u %u", run_x, run_y, run_layer);
                                free_c(r->steps);
                                free_c(r);
                                free_c(target_list);
                                goto route_dealloc_ret;
                            }
                        }
                        if(s.direction == DIR_UP) {
                            if(run_layer <= 0) {
                                LOG_ERROR("Invalid Up-Via found during backtrace %u %u %u", run_x, run_y, run_layer);
                                free_c(r->steps);
                                free_c(r);
                                free_c(target_list);
                                goto route_dealloc_ret;
                            }
                            GridCell prev = r_get_grid_cell(layers + run_layer - 1, run_x, run_y);
                            if(prev.direction != DIR_SPCL || prev.cost != OBS_PIN) {
                                r_set_grid_cell(layers + run_layer - 1, run_x, run_y, DIR_SPCL, OBS_SOURCE_VIA);
                            }
                        }
                        if(s.direction == DIR_DOWN) {
                            if(run_layer + 1 >= num_layers) {
                                LOG_ERROR("Invalid Down-Via found during backtrace %u %u %u", run_x, run_y, run_layer);
                                free_c(r->steps);
                                free_c(r);
                                free_c(target_list);
                                goto route_dealloc_ret;
                            }
                            GridCell prev = r_get_grid_cell(layers + run_layer + 1, run_x, run_y);
                            if(prev.direction != DIR_SPCL || prev.cost != OBS_PIN) {
                                r_set_grid_cell(layers + run_layer + 1, run_x, run_y, DIR_SPCL, OBS_SOURCE_VIA);
                            }
                        }
                    }
                }

                target_m.mapping->routings[target_m.in_idx] = r;

                if(all_done) {
                    float new_percent = (float)routed / (float)total_mappings * 100.0f;
                    if(new_percent - last_percent > 2 || new_percent >= 99.0f) {
                        LOG_INFO("%f%% | %u/%u | WL %lu", new_percent, routed, total_mappings, total_wl);
                        last_percent = new_percent;
                        r_visualize_routing(routing_area, scl, placements, 1000 + routed, num_layers, pdn);
                        r_visualize_layers(layers, num_layers, wavefront, 0);
                    }
                    break;
                }

retry_route:
                for(uint32_t i = 0; i < (uint32_t)num_targets + 1; i++) {
                    WavefrontCell fake_source;
                    fake_source.layer = 0;
                    if(i == num_targets) {
                        fake_source.x = source_location.x;
                        fake_source.y = source_location.y;
                    }else {
                        if(target_list[i].reached == 0) continue;
                        fake_source.x = target_list[i].x;
                        fake_source.y = target_list[i].y;
                    }
                    cost_t cost = r_closest_targ_distance(target_list, num_targets, fake_source.x, fake_source.y, NULL);
                    for(uint8_t i2 = DIR_NORTH; i2 <= DIR_WEST; i2++) {
                        uint16_t hit_idx = 0;
                        uint8_t seed_ret = r_try_expand(layers, num_layers, i2, fake_source, cost, target_list, num_targets, wavefront, &wavefront_size, NULL, source_location, pin_penalty, against_target_penalty, &hit_idx);
                        if(seed_ret == 2 && seed_hit_idx == 0xFFFF) {
                            seed_hit_idx = hit_idx;
                            seed_hit_dir = r_inv_direction(i2);
                        }
                    }
                    r_try_expand(layers, num_layers, DIR_UP, fake_source, cost + 1, target_list, num_targets, wavefront, &wavefront_size, NULL, source_location, pin_penalty, against_target_penalty, NULL);
                }
                uint32_t closest_dist = 0xFFFFFFFF;
                WavefrontCell closest_pos;
                for(uint8_t i = 0; i < num_layers; i++) {
                    RoutingGrid* layer = layers + i;
                    for(uint32_t j = 0; j < layer->height; j++) {
                        for(uint32_t k = 0; k < layer->width; k++) {
                            #ifdef GRID_IN_MEMORY
                            GridCell cell = layer->grid[j * layer->width + k];
                            #else
                            GridCell cell = r_get_grid_cell(layer, k, j);
                            #endif
                            if(cell.direction != DIR_SPCL || (cell.cost & ~2) != OBS_SOURCE) continue;
                            cost_t cost = r_closest_targ_distance(target_list, num_targets, k, j, NULL) + via_penalty * i;
                            if(trying_harder) {
                                WavefrontCell fake_source;
                                fake_source.layer = i;
                                fake_source.x = k;
                                fake_source.y = j;
                                for(uint8_t i2 = DIR_NORTH; i2 <= DIR_WEST; i2++) {
                                    uint16_t hit_idx = 0;
                                    uint8_t seed_ret = r_try_expand(layers, num_layers, i2, fake_source, cost, target_list, num_targets, wavefront, &wavefront_size, NULL, source_location, pin_penalty, against_target_penalty, &hit_idx);
                                    if(seed_ret == 2 && seed_hit_idx == 0xFFFF) {
                                        seed_hit_idx = hit_idx;
                                        seed_hit_dir = r_inv_direction(i2);
                                    }
                                }
                            }
                            if(cost < closest_dist) {
                                closest_dist = cost;
                                closest_pos.layer = i;
                                closest_pos.x = k;
                                closest_pos.y = j;
                            }
                        }
                    }
                }
                if(!trying_harder && closest_dist != 0xFFFFFFFF) {
                    for(uint8_t i2 = DIR_NORTH; i2 <= DIR_WEST; i2++) {
                        uint16_t hit_idx = 0;
                        uint8_t seed_ret = r_try_expand(layers, num_layers, i2, closest_pos, closest_dist, target_list, num_targets, wavefront, &wavefront_size, NULL, source_location, pin_penalty, against_target_penalty, &hit_idx);
                        if(seed_ret == 2 && seed_hit_idx == 0xFFFF) {
                            seed_hit_idx = hit_idx;
                            seed_hit_dir = r_inv_direction(i2);
                        }
                    }
                }
            }
            for(uint8_t i = 0; i < num_layers; i++) r_reset_grid(layers + i, 1);

            free_c(target_list);
            if(to_route < 0xFFFFFFFF) {
                to_route--;
                if(to_route == 0) break;
            }
        }
        iter = iter->next_node;
    }
    r_visualize_routing(routing_area, scl, placements, 1001 + total_mappings, num_layers, pdn);
    r_visualize_layers(layers, num_layers, wavefront, 0);
    uint32_t unrouted = r_count_unrouted_inputs(placements);
    if(unrouted) {
        LOG_ERROR("%u input pins were left without a route", unrouted);
    }else {
        LOG_INFO("All input pins routed");
    }
    for(uint8_t i = 0; i < num_layers; i++) free_c(layers[i].grid);
    free_c(layers);
    free_c(wavefront);
    
    return 0;
route_early_malloc_ret:
LOG_ERROR("Failed to allocate memory for routing grid");
route_dealloc_ret:
    if(layers) {
        for(uint8_t i = 0; i < num_layers; i++) if(layers[i].grid) free_c(layers[i].grid);
        free_c(layers);
    }
    if(wavefront) free_c(wavefront);
    return 1;
}
