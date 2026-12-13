#include <stdint.h>

#include "xorshift.h"
#include "logger.h"
#include "dynmem.h"
#include "logic.h"
#include "techmap.h"
#include "utils.h"
#include "pdn.h"
#include "placer.h"
#include "stdbridge.h"

#ifdef VISUALIZE
#include <png.h>
#include <math.h>
#endif

void p_build_cell_list(CellMapping* m, CellMapping** placement_list) {
    if(m->tag == 0x12345678) return;
    m->tag = 0x12345678;
    if(*placement_list == NULL) *placement_list = m;
    else {
        (*placement_list)->next_node = m;
        m->prev_node = *placement_list;
        *placement_list = m;
    }
    for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
        if(m->cell_inputs[i] == NULL) continue;
        p_build_cell_list(m->cell_inputs[i], placement_list);
    }
    for(uint32_t i = 0; i < m->num_outputs; i++) {
        p_build_cell_list(m->cell_outputs[i], placement_list);
    }
    return;
}

void p_update_wirelength_of(CellMapping* placement, uint32_t* wl, uint8_t recurse_inputs, uint8_t recurse_outputs) {
    uint32_t max_horiz = 0;
    uint32_t max_vert = 0;
    placement->force.x = 0;
    placement->force.y = 0;
    const uint32_t placement_endx = placement->x + placement->cell->widths[placement->size_idx];
    for(uint32_t i = 0; i < placement->num_outputs; i++) {
        CellMapping* output = placement->cell_outputs[i];
        //Note: standard cell outputs are usually to the right of the cell, so the width is added to the X-Position
        int32_t signed_diff = (int32_t)output->x - (int32_t)placement_endx;
        uint32_t l = signed_diff < 0 ? -signed_diff : signed_diff;
        placement->force.x += signed_diff;
        if(l > max_horiz) max_horiz = l;
        signed_diff = (int32_t)output->y - placement->y;
        l = signed_diff < 0 ? -signed_diff : signed_diff;
        placement->force.y += signed_diff;
        if(l > max_vert) max_vert = l;
    }
    for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
        CellMapping* input = placement->cell_inputs[i];
        if(input == NULL) continue;
        int32_t signed_diff = (int32_t)input->x - (int32_t)placement_endx;
        placement->force.x += signed_diff;
        signed_diff = (int32_t)input->y - placement->y;
        placement->force.y += signed_diff;
    }

    if(wl) *wl = *wl - placement->wire_len;
    placement->wire_len = max_horiz + max_vert;
    if(wl) *wl = *wl + placement->wire_len;
    placement->dirty = 0;
    if(recurse_inputs) for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) if(placement->cell_inputs[i] && placement->cell_inputs[i]->dirty) p_update_wirelength_of(placement->cell_inputs[i], wl, 0, 0);
    if(recurse_outputs) for(uint32_t i = 0; i < placement->num_outputs; i++) if(placement->cell_outputs[i]->dirty) p_update_wirelength_of(placement->cell_outputs[i], wl, 0, 0);
}

uint32_t p_update_all_wirelengths(CellMapping* placements) {
    uint32_t total_wirelength = 0;
    while(placements) {
        if(placements->dirty) p_update_wirelength_of(placements, NULL, 0, 0);
        total_wirelength += placements->wire_len;
        placements = placements->next_node;
    }
    return total_wirelength;
}

#ifdef VISUALIZE
uint32_t p_get_color(float temperature) {
    float temperatureD = temperature / 100.0;
    uint32_t red;
    if(temperatureD <= 66) red = 255;
    else {
        float t = temperatureD - 60;
        t = 329.698727446f * pow(t, -0.1332047592f);
        red = (uint8_t)fmin(255, fmax(0, t));
    }

    uint32_t green;
    if(temperatureD <= 66) {
        float t = temperatureD;
        t = 99.4708025861f * log(t) - 161.1195681661f;
        green = (uint8_t)fmin(255, fmax(0, t));
    }else {
        float t = temperatureD - 60;
        t = 288.1221695283 * pow(t, -0.0755148492);
        green = (uint8_t)fmin(255, fmax(0, t));
    }

    uint32_t blue;
    if(temperatureD >= 66) blue = 255;
    else {
        float t = temperatureD - 10;
        t = 138.5177312231 * log(t) - 305.0447927307;
        blue = (uint8_t)fmin(255, fmax(0, t));
    }

    return (red << 16) | (green << 8) | blue;
}
#endif

void p_visualize_placement(Rect core_area, SCL* scl, CellMapping* placements, uint32_t file_no) {
#ifdef VISUALIZE
    LOG_DEBUG("Visualize start...");
    const uint16_t margin = 50;
    const uint64_t img_width = (core_area.width * scl->cell_width) + margin * 2;
    const uint64_t img_height = (core_area.height * scl->cell_height) + margin * 2;
    const float pixels_per_cell_x = (float)(img_width - margin * 2) / (float)core_area.width;
    const float pixels_per_cell_y = (float)(img_height - margin * 2) / (float)core_area.height;
    png_infop info_ptr = NULL;
    png_structp png_ptr = NULL;
    png_byte** row_pointers = NULL;
    ftype fp;
    float* heatValues = (float*)malloc_c(sizeof(float) * core_area.width * core_area.height);
    if(heatValues == NULL) goto place_render_failed;
    char filename[24];
    sprintf(filename, "renders/%04u.png", file_no);
    png_ptr = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if(!png_ptr) goto place_render_failed;
    info_ptr = png_create_info_struct(png_ptr);
    if(!info_ptr) goto place_render_failed;
    if(setjmp(png_jmpbuf(png_ptr))) goto place_render_failed;
    png_set_IHDR(png_ptr, info_ptr, img_width, img_height, 8, PNG_COLOR_TYPE_RGB, PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    row_pointers = png_malloc(png_ptr, img_height * sizeof(png_byte *));
    
    memset_c((char*)heatValues, 0, sizeof(float) * core_area.width * core_area.height);
    while(placements) {
        uint32_t heat_idx = placements->y * core_area.width + placements->x;
        for(uint8_t i = 0; i < placements->cell->widths[placements->size_idx]; i++) {
            float newHeat = (float)placements->wire_len / (float)core_area.width;
            if(newHeat > 1) newHeat = 1;
            newHeat = 1 - newHeat;
            //if(placements->cell == scl->diode_cell) newHeat = 10000;
            if(t_is_cell_connectionless(scl, placements->cell)) newHeat = 10016;
            heatValues[heat_idx] = heatValues[heat_idx] == 0 ? newHeat : 10000;
            heat_idx++;
        }
        placements = placements->next_node;
    }

    for(uint32_t y = 0; y < img_height; y++) {
        png_byte *row = png_malloc(png_ptr, sizeof(uint8_t) * img_width * 3);
        row_pointers[img_height - y - 1] = row;
        for(uint32_t x = 0; x < img_width; x++) {
            uint32_t rowidx = x * 3;
            row[rowidx] = row[rowidx + 1] = row[rowidx + 2] = 0;
            if(x < margin || x >= img_width - margin) continue;
            if(y < margin || y >= img_height - margin) continue;
            uint32_t heat_xpos = (uint32_t)((x - margin) / pixels_per_cell_x);
            uint32_t heat_ypos = (uint32_t)((y - margin) / pixels_per_cell_y);
            float heat = heatValues[heat_ypos * core_area.width + heat_xpos];
            if(heat == 0.0f) continue;
            uint32_t rgb = 0;
            if(heat == 10000) rgb = 0xFF00;
            else if(heat == 10016) rgb = 0xFF0000;
            else rgb = p_get_color(heat * 8000 + 100);
            row[rowidx] = (rgb >> 16) & 0xFF;
            row[rowidx + 1] = (rgb >> 8) & 0xFF;
            row[rowidx + 2] = rgb & 0xFF;
        }
    }

    fp = b_fopen(filename, FILE_DIR_WRITE);
    if(!fp) {
        LOG_WARNING("Placer visualization failed as output file could not be opened");
        return;
    }
    png_init_io(png_ptr, fp);
    png_set_rows(png_ptr, info_ptr, row_pointers);
    png_write_png(png_ptr, info_ptr, PNG_TRANSFORM_IDENTITY, NULL);
    b_fclose(&fp);
    for(uint32_t y = 0; y < img_height; y++) png_free(png_ptr, row_pointers[y]);
    png_free(png_ptr, row_pointers);
    png_destroy_write_struct(&png_ptr, &info_ptr);
    free_c(heatValues);
    LOG_DEBUG("Visualize end");
    return;
place_render_failed:
    if(png_ptr || info_ptr) png_destroy_write_struct(&png_ptr, &info_ptr);
    if(row_pointers) png_free(png_ptr, row_pointers);
    if(heatValues) free_c(heatValues);
    LOG_WARNING("Placer visualization failed as PNG file could not be generated and saved");
#endif
}

int32_t p_overlap_dist(CellMapping* mapping, CellMapping* cell) {
    uint8_t mapping_width = mapping->cell->widths[mapping->size_idx];
    int32_t diff = (int32_t)mapping->x - (int32_t)cell->x;
    uint32_t abs_diff = diff < 0 ? -diff : diff;
    if(diff < 0 && abs_diff < mapping_width) return -(int32_t)(mapping_width - abs_diff);
    uint8_t curr_cell_width = cell->cell->widths[cell->size_idx];
    if(diff >= 0 && abs_diff < curr_cell_width) return curr_cell_width - abs_diff;
    return 0;
}

int32_t p_check_overlap_exhaustive(CellMapping* mapping, RowBufferHead* row_buffer) {
    RowBufferEntry* iter = row_buffer->next_node;
    while(iter) {
        if(iter->cell != mapping) {
            int32_t diff = p_overlap_dist(mapping, iter->cell);
            if(diff != 0) return diff;
        }
        iter = iter->next_node;
    }
    return 0;
}

int32_t p_check_overlap_neighboring(RowBufferEntry* entry) {
    if(entry->prev_node) {
        int32_t diff = p_overlap_dist(entry->cell, entry->prev_node->cell);
        if(diff != 0) return diff;
    }
    if(entry->next_node) {
        int32_t diff = p_overlap_dist(entry->cell, entry->next_node->cell);
        if(diff != 0) return diff;
    }
    return 0;
}

void p_mark_dirty_after_move(CellMapping* placement) {
    placement->dirty = 1;
    for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) if(placement->cell_inputs[i]) placement->cell_inputs[i]->dirty = 1;
    for(uint16_t i = 0; i < placement->num_outputs; i++) placement->cell_outputs[i]->dirty = 1;
}

void p_swap_cells(CellMapping* placements, RowBufferHead** row_buffers, RowBufferEntry* cell_a, RowBufferEntry* cell_b) {
    CellMapping* b = cell_a->cell;
    CellMapping* a = cell_b->cell;
    cell_a->cell = a;
    cell_b->cell = b;

    uint32_t temp = a->x;
    a->x = b->x;
    b->x = temp;
    temp = a->y;
    a->y = b->y;
    b->y = temp;
    p_mark_dirty_after_move(a);
    p_mark_dirty_after_move(b);
}

CellMapping* p_mapping_by_idx(CellMapping* mappings, uint32_t idx) {
    for(uint32_t i = 0; mappings != NULL; i++) {
        if(i == idx) return mappings;
        mappings = mappings->next_node;
    }
    return NULL;
}

RowBufferEntry* p_buffer_entry_by_idx(RowBufferHead* entries, uint32_t idx) {
    RowBufferEntry* iter = entries->next_node;
    for(uint32_t i = 0; iter != NULL; i++) {
        if(i == idx) return iter;
        iter = iter->next_node;
    }
    return NULL;
}

RowBufferEntry* p_buffer_entry_by_mapping(RowBufferHead* entries, CellMapping* mapping) {
    RowBufferEntry* iter = entries->next_node;
    while(iter) {
        if(iter->cell == mapping) return iter;
        iter = iter->next_node;
    }
    return NULL;
}

void p_free_space(uint32_t x_limit, CellMapping* mapping, RowBufferHead* row, uint32_t* free_left, uint32_t* free_right) {
    RowBufferEntry* iter = row->next_node;
    uint32_t left = iter->cell->x;
    if(left != 0) left--;
    uint32_t right = 0;
    uint8_t flag = 1;
    while(iter) {
        RowBufferEntry* next = iter->next_node;
        int32_t dist_to_next;
        uint8_t width = iter->cell->cell->widths[iter->cell->size_idx];
        if(next) dist_to_next = next->cell->x - iter->cell->x - width;
        else dist_to_next = x_limit - iter->cell->x - width;
        if(dist_to_next < 0) dist_to_next = 0;
        if(iter->cell == mapping) flag = 0;
        if(flag) left += dist_to_next;
        else right += dist_to_next;
        iter = next;
    }
    if(free_left) *free_left = left;
    if(free_right) *free_right = right;
}

uint8_t p_make_cell_fit_right(uint32_t x_limit, CellMapping* mapping, RowBufferHead* row) {
    RowBufferEntry* to_fit = p_buffer_entry_by_mapping(row, mapping);
    while(1) {
        RowBufferEntry* next = to_fit->next_node;
        RowBufferEntry* prev = to_fit->prev_node;
        uint8_t prev_width = prev ? prev->cell->cell->widths[prev->cell->size_idx] : 0;
        if(prev && prev->cell->x >= to_fit->cell->x) {
            //This happens sometimes
            to_fit->cell->x = prev->cell->x + prev_width;
            continue; //Try again
        }
        if(prev && prev->cell->x + prev_width > to_fit->cell->x) {
            //Yet ANOTHER edge case!
            to_fit->cell->x = prev->cell->x + prev_width;
            continue; //Try again
        }
        if(next == NULL) return 1;
        uint8_t to_fit_width = to_fit->cell->cell->widths[to_fit->cell->size_idx];
        if(next->cell->x <= to_fit->cell->x) {
            //This also happens sometimes
            next->cell->x = to_fit->cell->x + to_fit_width;
            to_fit = next;
            continue; //Try again
        }
        uint32_t diffx = next->cell->x - to_fit->cell->x;
        if(diffx >= to_fit_width) return 1;
        diffx = to_fit_width - diffx;
        uint8_t next_width = next->cell->cell->widths[next->cell->size_idx];
        if(next->cell->x + diffx + next_width >= x_limit) return 0;
        next->cell->x += diffx;
        to_fit = next;
        p_mark_dirty_after_move(next->cell);
    }
    return 0;
}

uint8_t p_make_cell_fit_left(uint32_t x_limit, CellMapping* mapping, RowBufferHead* row) {
    RowBufferEntry* to_fit = p_buffer_entry_by_mapping(row, mapping);
    if(to_fit->next_node && p_overlap_dist(to_fit->cell, to_fit->next_node->cell)) {
        to_fit = to_fit->next_node;
    }
    while(1) {
        RowBufferEntry* prev = to_fit->prev_node;
        if(prev == NULL) return 1;
        uint8_t prev_width = prev->cell->cell->widths[prev->cell->size_idx];
        if(prev->cell->x > to_fit->cell->x) {
            //This happens sometimes
            prev->cell->x = to_fit->cell->x;
            continue;
        }
        uint32_t diffx = to_fit->cell->x - prev->cell->x;
        if(diffx >= prev_width) return 1;
        diffx = prev_width - diffx;
        if(prev->cell->x < diffx + 2) return 0;
        prev->cell->x -= diffx;
        to_fit = prev;
        p_mark_dirty_after_move(prev->cell);
    }
}

uint8_t p_make_cell_fit(uint32_t x_limit, CellMapping* mapping, RowBufferHead* row) {
    uint32_t free_left, free_right;
    p_free_space(x_limit, mapping, row, &free_left, &free_right);
    uint8_t width = mapping->cell->widths[mapping->size_idx];
    if(free_left < width && free_right < width) return 0;
    if(free_left > free_right) return p_make_cell_fit_left(x_limit, mapping, row);
    else return p_make_cell_fit_right(x_limit, mapping, row);
}

uint8_t p_is_clock(CellMapping* mapping, CellMapping** clocks, uint8_t num_clocks) {
    for(uint16_t i = 0; i < num_clocks; i++) if(clocks[i] == mapping) return 1;
    return 0;
}

uint8_t p_is_in_bounds(CellMapping* mapping, Rect bounds) {
    if(bounds.width == 0 || bounds.height == 0) return 0;
    if(mapping->x < bounds.x || mapping->y < bounds.y) return 0;
    uint32_t x_end = bounds.x + bounds.width;
    if(mapping->x >= x_end) return 0;
    uint32_t y_end = bounds.y + bounds.height;
    if(mapping->y >= y_end) return 0;
    return 1;
}

Rect p_area_subdivision(Rect core_area, uint8_t i) {
    Rect considered_area = {.width = 0, .height = 0, .x = 0, .y = 0};
    /*uint8_t row = i >> 2;
    uint8_t col = i & 3;
    uint32_t quarter_w = core_area.width / 4;
    uint32_t quarter_h = core_area.height / 4;
    considered_area.x = core_area.x + quarter_w * col;
    considered_area.y = core_area.y + quarter_h * row;
    if(col == 3) considered_area.width = core_area.width - quarter_w * 3;
    else considered_area.width = quarter_w;
    if(row == 4) considered_area.height = core_area.height - quarter_h * 3;
    else considered_area.height = quarter_h;*/
    switch(i) {
        case 0:
            considered_area.x = core_area.x;
            considered_area.y = core_area.y;
            considered_area.width = core_area.width / 2;
            considered_area.height = core_area.height / 2;
            break;
        case 1:
            considered_area.x = core_area.x + core_area.width / 2;
            considered_area.y = core_area.y;
            considered_area.width = core_area.width - core_area.width / 2;
            considered_area.height = core_area.height / 2;
            break;
        case 2:
            considered_area.x = core_area.x;
            considered_area.y = core_area.y + core_area.height / 2;
            considered_area.width = core_area.width / 2;
            considered_area.height = core_area.height - core_area.height / 2;
            break;
        case 3:
            considered_area.x = core_area.x + core_area.width / 2;
            considered_area.y = core_area.y + core_area.height / 2;
            considered_area.width = core_area.width - core_area.width / 2;
            considered_area.height = core_area.height - core_area.height / 2;
            break;
    }
    return considered_area;
}

uint8_t p_append_cell_to_buffers(CellMapping* placements, CellMapping* m, RowBufferHead** row_buffers) {
    if(placements) {
        while(placements->next_node) placements = placements->next_node;
        placements->next_node = m;
        m->prev_node = placements;
    }
    //A little bit of insertion sort, I guess
    RowBufferHead* row = row_buffers[m->y];
    RowBufferEntry* new_entry = (RowBufferEntry*)malloc_c(sizeof(RowBufferEntry));
    if(new_entry == NULL) {
        LOG_ERROR("Out of memory allocating row entry for new cell");
        return 1;
    }
    memset_c((char*)new_entry, 0, sizeof(RowBufferEntry));
    RowBufferEntry* iter = row->next_node;
    new_entry->cell = m;
    if(iter == NULL) {
        row->next_node = new_entry;
    }else if(iter->cell->x > m->x) {
        RowBufferEntry* next = iter;
        row->next_node = new_entry;
        new_entry->next_node = next;
        next->prev_node = new_entry;
    }else {
        while(1) {
            RowBufferEntry* next = iter->next_node;
            if(next == NULL) {
                iter->next_node = new_entry;
                new_entry->prev_node = iter;
                break;
            }
            if(iter->cell->x <= m->x && next->cell->x > m->x) {
                iter->next_node = new_entry;
                new_entry->prev_node = iter;
                new_entry->next_node = next;
                next->prev_node = new_entry;
                break;
            }
            iter = next;
        }
    }
    row->cell_count++;
    return 0;
}

uint8_t p_append_to_output_list(CellMapping* append_to, CellMapping* to_append) {
    CellMapping** new_out_list = (CellMapping**)malloc_c(sizeof(CellMapping*) * (append_to->num_outputs + 1));
    if(new_out_list == NULL) return 1;
    memcpy_c((char*)new_out_list, (char*)(append_to->cell_outputs), sizeof(CellMapping*) * append_to->num_outputs);
    new_out_list[append_to->num_outputs] = to_append;
    append_to->num_outputs++;
    free_c(append_to->cell_outputs);
    append_to->cell_outputs = new_out_list;
    return 0;
}

uint8_t p_cts_is_candidate(CellMapping* m, Rect core_area, CellMapping* clock) {
    if(!p_is_in_bounds(m, core_area)) return 0;
    uint8_t uses_clock = 0;
    for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) if(m->cell_inputs[i] == clock) {
        uses_clock = 1;
        break;
    }
    return uses_clock;
}

void p_determine_clock_depth(CellMapping* mappings, Rect core_area, CellMapping* clock, uint8_t* max_depth) {
    uint8_t found = 0;
    CellMapping* iter = mappings;
    *max_depth = 0;
    if(core_area.width <= 1 && core_area.height <= 1) return;
    while(iter) {
        if(p_cts_is_candidate(iter, core_area, clock)) found++;
        iter = iter->next_node;
    }
    if(found) *max_depth = 1;
    if(found <= 16) return;
    uint8_t max = 0;
    for(uint8_t i = 0; i < 4; i++) {
        uint8_t temp = 0;
        p_determine_clock_depth(mappings, p_area_subdivision(core_area, i), clock, &temp);
        if(temp > max) max = temp;
    }
    *max_depth += max;
}

uint8_t p_cts(uint32_t x_limit, CellMapping* mappings, RowBufferHead** row_buffers, uint8_t depth, uint8_t max_depth, StandardCell* clock_buffer_cell, Rect core_area, CellMapping* clock, CellMapping** result, uint32_t* count) {
    *result = NULL;
    CellMapping* endpoints[16];
    uint8_t num_endpoints = 0;
    memset_c((char*)endpoints, 0, sizeof(CellMapping*) * 16);
    if(depth == max_depth) {
        CellMapping* iter = mappings;
        while(iter) {
            if(p_cts_is_candidate(iter, core_area, clock) && iter->cell != clock_buffer_cell) {
                if(num_endpoints == 16) {
                    LOG_ERROR("CTS reached bottom level, but found more than eight endpoints");
                    return 1;
                }
                endpoints[num_endpoints++] = iter;
            }
            iter = iter->next_node;
        }
    }else {
        for(uint8_t i = 0; i < 4; i++) {
            CellMapping* res;
            uint8_t ret = p_cts(x_limit, mappings, row_buffers, depth + 1, max_depth, clock_buffer_cell, p_area_subdivision(core_area, i), clock, &res, count);
            if(ret) return ret;
            if(res == NULL) continue;
            endpoints[num_endpoints++] = res;
        }
    }
    if(num_endpoints == 0) return 0;
    CellMapping* root_buff = (CellMapping*)malloc_c(sizeof(CellMapping));
    if(root_buff == NULL) goto p_ctr_alloc_err_ret;
    memset_c((char*)root_buff, 0, sizeof(CellMapping));
    root_buff->cell_outputs = (CellMapping**)malloc_c(sizeof(CellMapping*) * num_endpoints);
    if(root_buff->cell_outputs == NULL) goto p_ctr_alloc_err_ret;
    root_buff->cell = clock_buffer_cell;
    root_buff->cell_inputs[0] = clock;
    root_buff->num_outputs = num_endpoints;
    if(depth != max_depth && clock_buffer_cell->widths[1] != 0) root_buff->size_idx++;
    for(uint8_t i = 0; i < num_endpoints; i++) {
        root_buff->cell_outputs[i] = endpoints[i];
        for(uint8_t j = 0; j < CELL_MAX_INPUTS; j++) if(endpoints[i]->cell_inputs[j] == clock) endpoints[i]->cell_inputs[j] = root_buff;
    }
    p_mark_dirty_after_move(root_buff);
    for(uint8_t i = 0; i < num_endpoints; i++) p_mark_dirty_after_move(endpoints[i]);
    root_buff->x = core_area.x + core_area.width / 2;
    root_buff->y = core_area.y + core_area.height / 2;
    *result = root_buff;
    uint8_t ret = p_append_cell_to_buffers(mappings, root_buff, row_buffers);
    if(ret) return ret;
    if(!p_make_cell_fit(x_limit, root_buff, row_buffers[root_buff->y])) {
        LOG_ERROR("Could not fit more cells on row during CTS - try increasing available area");
        return 1;
    }
    (*count)++;
    if(depth == 0) {
        free_c(clock->cell_outputs);
        clock->num_outputs = 1;
        clock->cell_outputs = (CellMapping**)malloc_c(sizeof(CellMapping*));
        if(clock->cell_outputs == NULL) goto p_ctr_alloc_err_ret;
        clock->cell_outputs[0] = root_buff;
    }
    return 0;
p_ctr_alloc_err_ret:
    LOG_ERROR("Failed to allocate memory during CTS");
    return 1;
}

uint8_t p_insert_diode(uint32_t x_limit, CellMapping* mappings, RowBufferHead** row_buffers, CellMapping* target_cell, uint8_t pin_idx, StandardCell* diode_cell) {
    CellMapping* diode = (CellMapping*)malloc_c(sizeof(CellMapping));
    if(diode == NULL) goto p_insert_diode_alloc_err_ret;
    memset_c((char*)diode, 0, sizeof(CellMapping));
    diode->cell_outputs = NULL;
    diode->num_outputs = 0;
    diode->cell = diode_cell;
    diode->y = target_cell->y;
    uint32_t right_placement = target_cell->x + target_cell->cell->widths[target_cell->size_idx];
    int32_t left_placement = target_cell->x - diode_cell->widths[0];
    uint8_t placed = 0;
    diode->cell_inputs[0] = pin_idx == CELL_MAX_INPUTS ? target_cell : target_cell->cell_inputs[pin_idx];
    uint8_t prefer_right = pin_idx == CELL_MAX_INPUTS;
    if(pin_idx < CELL_MAX_INPUTS) {
        StandardCell* cell = target_cell->cell;
        uint8_t cwidth = cell->widths[target_cell->size_idx];
        if(cell->input_locs[target_cell->size_idx][pin_idx].x > cwidth / 2) prefer_right = 1;
    }
    if(prefer_right && right_placement + diode_cell->widths[0] < x_limit) {
        diode->x = right_placement;
        placed = 1;
    }
    if(!placed) {
        if(left_placement > 2 + diode_cell->widths[0]) {
            diode->x = left_placement;
        }else {
            diode->x = right_placement;
        }
        placed = 1;
    }
    if(!placed) {
        LOG_ERROR("Ran out of space to place diode. Try increasing available core area.");
        free_c(diode);
        return 1;
    }
    uint8_t ret = p_append_to_output_list(diode->cell_inputs[0], diode);
    if(ret) goto p_insert_diode_alloc_err_ret;
    ret = p_append_cell_to_buffers(mappings, diode, row_buffers);
    if(ret) return ret;
    if(!p_make_cell_fit(x_limit, diode, row_buffers[diode->y])) goto p_insert_diode_space_err_ret;
    p_mark_dirty_after_move(diode);
    return 0;
p_insert_diode_alloc_err_ret:
    LOG_ERROR("Failed to allocate memory during diode insertion");
    return 1;
p_insert_diode_space_err_ret:
    LOG_ERROR("Could not fit more cells on row during diode placement - try increasing available area");
    return 1;
}

void p_adjust_buffer_entry_after_shift(RowBufferEntry* entry) {
    if(entry->prev_node) {
        RowBufferEntry* prev = entry->prev_node;
        if(prev->cell->x > entry->cell->x) {
            CellMapping* temp = entry->cell;
            entry->cell = prev->cell;
            prev->cell = temp;
        }
    }
    if(entry->next_node) {
        RowBufferEntry* next = entry->next_node;
        if(next->cell->x < entry->cell->x) {
            CellMapping* temp = entry->cell;
            entry->cell = next->cell;
            next->cell = temp;
        }
    }
}

void p_optimization_iterations(const uint64_t initial_temperature, CellMapping* placements, RowBufferHead** row_buffers, uint32_t total_gates, RowBufferHead* io_cells, uint32_t total_ios, const uint32_t x_limit, const SCL* scl, Rect core_area, Xoshiro256ppState* xorshift_state, uint16_t effort, uint8_t inv_temp_decay_rate) {
    LOG_INFO("Optimizing placement");
    CellMapping* iter = placements;
    while(iter) {
        iter->dirty = 1;
        iter = iter->next_node;
    }
    //The most terrible simulated annealing implementation this side of the internet!
    uint64_t temperature = initial_temperature;
    LOG_DEBUG("Initial temperature is %lu", initial_temperature);
    uint32_t counter = 0;
    uint8_t steps_since_last_improvement = 0;
    uint8_t steps_since_last_swap_improvement = 0;
    int32_t swap_improvement = 0;
    int32_t shift_x_improvement = 0;
    int32_t shift_y_improvement = 0;
    const uint8_t run_limit = 4;
    uint32_t total_wirelength = p_update_all_wirelengths(placements);
    while(1) {
        if(steps_since_last_swap_improvement < run_limit || (counter % 10) == 0) {
            log_info_line_start();
            if(steps_since_last_swap_improvement >= run_limit) printf("Iter*");
            else printf("Iter");
            printf(" %u: HPWL %u Temp %lu", counter, total_wirelength, temperature);
            if(steps_since_last_swap_improvement < run_limit) printf(" Run %u", steps_since_last_swap_improvement);
            log_line_end();
        }
        counter++;
        steps_since_last_improvement++;
        swap_improvement = total_wirelength;
        if(steps_since_last_swap_improvement < run_limit) {
            steps_since_last_swap_improvement++;
            for(uint32_t i = 0; i < total_gates * effort; i++) {
                uint32_t random_idx_a_y = xoshiro256pp_next(xorshift_state) % core_area.height;
                if(row_buffers[random_idx_a_y]->cell_count == 0) continue;
                uint32_t random_idx_a_x = xoshiro256pp_next(xorshift_state) % row_buffers[random_idx_a_y]->cell_count;
                uint32_t random_idx_b_y;
                uint32_t random_idx_b_x;
                //uint8_t is_io = 0;
                RowBufferEntry* random_a_entry = NULL;
                RowBufferEntry* random_b_entry = NULL;
                CellMapping* random_a = NULL;
                CellMapping* random_b = NULL;
                random_a_entry = p_buffer_entry_by_idx(row_buffers[random_idx_a_y], random_idx_a_x);
                random_a = random_a_entry->cell;
                if(random_a->cell == scl->input_cell || random_a->cell == scl->output_cell) {
                    //IO cells can only swap with other IO cells
                    random_idx_b_x = xoshiro256pp_next(xorshift_state) % total_ios;
                    random_b = p_buffer_entry_by_idx(io_cells, random_idx_b_x)->cell;
                    random_idx_b_y = random_b->y;
                    random_b_entry = row_buffers[random_idx_b_y]->next_node;
                    random_idx_b_x = 0;
                    while(random_b_entry->cell != random_b) {
                        random_idx_b_x++;
                        random_b_entry = random_b_entry->next_node;
                    }
                    //is_io = 1;
                }else {
                    if(random_a->force.y < 0) {
                        random_idx_b_y = xoshiro256pp_next(xorshift_state) % random_a->y;
                    }else {
                        random_idx_b_y = (xoshiro256pp_next(xorshift_state) % (core_area.height - random_a->y)) + random_a->y;
                    }

                    if(row_buffers[random_idx_b_y]->cell_count == 0) continue;
                    for(uint8_t j = 0; j < 4; j++) {
                        random_idx_b_x = xoshiro256pp_next(xorshift_state) % row_buffers[random_idx_b_y]->cell_count;
                        random_b_entry = p_buffer_entry_by_idx(row_buffers[random_idx_b_y], random_idx_b_x);
                        random_b = random_b_entry->cell;
                        if(random_a->force.x < 0 && random_b->x < random_a->x) break;
                        if(random_a->force.x >= 0 && random_b->x >= random_a->x) break;
                    }

                    if(random_idx_a_x == random_idx_b_x && random_idx_a_y == random_idx_b_y) continue;
                    
                    if(random_b->cell == scl->input_cell || random_b->cell == scl->output_cell) continue;
                }
                if(random_a == random_b) continue;
                
                p_swap_cells(placements, row_buffers, random_a_entry, random_b_entry);
                CellMapping* temp = random_a;
                random_a = random_b;
                random_b = temp;
                int32_t diff_a = p_check_overlap_neighboring(random_a_entry);
                /*uint32_t orig_x_a = random_a->x;
                uint32_t orig_x_b = random_b->x;
                int32_t new_x = (int32_t)random_a->x + diff_a;
                if(!is_io && diff_a != 0 && new_x > 0 && new_x < x_limit) {
                    random_a->x = new_x;
                    diff_a = p_check_overlap_neighboring(random_a_entry);
                }*/
                int32_t diff_b = diff_a != 0 ? 0 : p_check_overlap_neighboring(random_b_entry);
                /*new_x = (int32_t)random_b->x + diff_b;
                if(!is_io && diff_a == 0 && diff_b != 0 && new_x > 0 && new_x < x_limit) {
                    random_b->x = new_x;
                    diff_b = p_check_overlap_neighboring(random_b_entry);
                }*/
                uint32_t old_wirelength = total_wirelength;
                uint8_t accept = diff_a == 0 && diff_b == 0;
                if(accept) {
                    p_update_wirelength_of(random_a, &total_wirelength, 1, 0);
                    p_update_wirelength_of(random_b, &total_wirelength, 1, 0);
                }
                if(total_wirelength >= old_wirelength) {
                    if(accept && temperature && ((xoshiro256pp_next(xorshift_state) % initial_temperature) > temperature)) accept = 0;
                    if(temperature == 0) accept = 0;
                }
                if(accept) {
                    p_adjust_buffer_entry_after_shift(random_a_entry);
                    p_adjust_buffer_entry_after_shift(random_b_entry);
                    p_update_wirelength_of(random_a, &total_wirelength, 0, 1);
                    p_update_wirelength_of(random_b, &total_wirelength, 0, 1);
                    if(total_wirelength < old_wirelength) {
                        steps_since_last_improvement = 0;
                        steps_since_last_swap_improvement = 0;
                    }
                }else {
                    //random_a->x = orig_x_a;
                    //random_b->x = orig_x_b;
                    p_swap_cells(placements, row_buffers, random_a_entry, random_b_entry);
                    p_update_wirelength_of(random_a, &total_wirelength, 1, 1);
                    p_update_wirelength_of(random_b, &total_wirelength, 1, 1);
                }
            }
        }
        swap_improvement = total_wirelength - swap_improvement;
        shift_x_improvement = total_wirelength;
        for(uint32_t i = 0; i < total_gates / 2; i++) {
            //A few iterations of randomly nudging gates horizontally
            uint32_t random_idx_a_y = xoshiro256pp_next(xorshift_state) % core_area.height;
            if(row_buffers[random_idx_a_y]->cell_count == 0) continue;
            uint32_t random_idx_a_x = xoshiro256pp_next(xorshift_state) % row_buffers[random_idx_a_y]->cell_count;
            RowBufferEntry* random_a_entry = p_buffer_entry_by_idx(row_buffers[random_idx_a_y], random_idx_a_x);
            CellMapping* random_a = random_a_entry->cell;
            if(random_a->cell == scl->input_cell || random_a->cell == scl->output_cell) continue;
            int32_t random_offset = (int32_t)(xoshiro256pp_next(xorshift_state) % 4) - 2;
            if(random_offset == 0) continue;
            if(-random_offset + 1 >= random_a->x) continue;
            if(random_a->x + random_offset + random_a->cell->widths[random_a->size_idx] >= core_area.width - 1) continue;
            random_a->x += random_offset;
            if(p_check_overlap_exhaustive(random_a, row_buffers[random_a->y]) != 0) {
                random_a->x -= random_offset;
                continue;
            }
            p_mark_dirty_after_move(random_a);
            uint32_t old_wirelength = total_wirelength;
            p_update_wirelength_of(random_a, &total_wirelength, 1, 0);
            if(total_wirelength >= old_wirelength) {
                random_a->x -= random_offset;
                p_mark_dirty_after_move(random_a);
                p_update_wirelength_of(random_a, &total_wirelength, 1, 1);
                continue;
            }
            p_update_wirelength_of(random_a, &total_wirelength, 0, 1);
            p_adjust_buffer_entry_after_shift(random_a_entry);
            steps_since_last_improvement = 0;
        }
        shift_x_improvement = total_wirelength - shift_x_improvement;
        shift_y_improvement = total_wirelength;
        for(uint32_t i = 0; i < total_gates / 16; i++) {
            //A few iterations of randomly nudging gates vertically
            uint32_t random_idx_a_y = xoshiro256pp_next(xorshift_state) % core_area.height;
            if(row_buffers[random_idx_a_y]->cell_count == 0) continue;
            uint32_t random_idx_a_x = xoshiro256pp_next(xorshift_state) % row_buffers[random_idx_a_y]->cell_count;
            RowBufferEntry* random_a_entry = p_buffer_entry_by_idx(row_buffers[random_idx_a_y], random_idx_a_x);
            CellMapping* random_a = random_a_entry->cell;
            if(random_a->cell == scl->input_cell || random_a->cell == scl->output_cell) continue;
            int8_t random_offset = (xoshiro256pp_next(xorshift_state) & 1) != 0 ? -1 : 1;
            if(random_a->y <= 1 && random_offset == -1) continue;
            if(random_a->y >= core_area.height - 2 && random_offset == 1) continue;
            if(p_check_overlap_exhaustive(random_a, row_buffers[random_a->y + random_offset]) != 0) continue;
            random_a->y += random_offset;
            p_mark_dirty_after_move(random_a);
            uint32_t old_wirelength = total_wirelength;
            p_update_wirelength_of(random_a, &total_wirelength, 1, 1);
            if(total_wirelength >= old_wirelength) {
                random_a->y -= random_offset;
                p_mark_dirty_after_move(random_a);
                p_update_wirelength_of(random_a, &total_wirelength, 1, 1);
                continue;
            }
            //Remove entry from its old row
            if(random_a_entry->prev_node) random_a_entry->prev_node->next_node = random_a_entry->next_node;
            else row_buffers[random_idx_a_y]->next_node = random_a_entry->next_node;
            if(random_a_entry->next_node) random_a_entry->next_node->prev_node = random_a_entry->prev_node;
            row_buffers[random_idx_a_y]->cell_count--;
            //And add it to the new row
            p_append_cell_to_buffers(NULL, random_a_entry->cell, row_buffers);
            free_c(random_a_entry);
            steps_since_last_improvement = 0;
        }
        shift_y_improvement = total_wirelength - shift_y_improvement;
        total_wirelength = p_update_all_wirelengths(placements);
        if(temperature) temperature -= temperature / inv_temp_decay_rate == 0 ? 1 : temperature / inv_temp_decay_rate;
        if(steps_since_last_improvement > 5) break;
    }
}

void p_sort_rows(Rect core_area, RowBufferHead** row_buffers) {
    for(uint32_t i = 0; i < core_area.height; i++) {
        RowBufferEntry* to_sort = row_buffers[i]->next_node;
        RowBufferEntry* sort_iter = to_sort;
        if(to_sort == NULL) continue;
        uint32_t count = 0;
        while(sort_iter) {
            count++;
            sort_iter = sort_iter->next_node;
        }
        if(count == 1) continue;
        //Bubblesort is probably not the most optimal on a linked list...
        for(uint32_t j = count - 1; j != 0; j--) {
            sort_iter = to_sort;
            for(uint32_t k = 0; k < j; k++) {
                if(sort_iter->next_node->cell->x < sort_iter->cell->x) {
                    //Swap - these only contain a single datapoint, so its faster to swap the data
                    CellMapping* temp = sort_iter->cell;
                    sort_iter->cell = sort_iter->next_node->cell;
                    sort_iter->next_node->cell = temp;
                }
                sort_iter = sort_iter->next_node;
            }
        }
    }
}

uint8_t place(SCL* scl, PDN* pdn, Rect core_area, uint32_t resizer_cutoff, uint32_t fanout_weight, uint32_t diode_cutoff, uint8_t aggressive_diode_insertion, uint32_t tap_spacing, uint16_t effort, uint8_t inv_temp_decay_rate, NetlistEntry* circuit_inputs, NetlistEntry* circuit_outputs, CellMapping** clocks, uint8_t num_clocks, CellMapping** f_placements, uint64_t seed) {
    uint8_t ret_val;
    if(core_area.width < 50 || core_area.height < 50) {
        LOG_ERROR("Core area is too small");
        return 1;
    }
    LOG_INFO("Generating initial placement");
    CellMapping* placements = NULL;
    {
        NetlistEntry* iter = circuit_outputs;
        while(iter) {
            p_build_cell_list(iter->value, &placements);
            iter = iter->next_node;
        }
        while(placements->prev_node) placements = placements->prev_node; //Rewind
    }
    *f_placements = placements;
    //Random initial placements
    Xoshiro256ppState xorshift_state = {.s = {seed, 0x2512200, 0x999999999, 0x11111111}};
    xoshiro256pp_next(&xorshift_state);
    xoshiro256pp_next(&xorshift_state);
    xoshiro256pp_next(&xorshift_state);
    xoshiro256pp_next(&xorshift_state);
    CellMapping* iter = placements;
    uint32_t total_gates = 0;
    uint32_t total_ios = 0;
    uint8_t widest_cell = 0;
    while(iter) {
        for(uint8_t i = 0; i < 4; i++) if(iter->cell->widths[i] > widest_cell) widest_cell = iter->cell->widths[i];
        iter = iter->next_node;
    }
    const uint8_t io_width = scl->input_cell->widths[0] > scl->output_cell->widths[0] ? scl->input_cell->widths[0] : scl->output_cell->widths[0];
    uint32_t x_limit = core_area.width - widest_cell * 2 - io_width;
    iter = placements;

    RowBufferHead** row_buffers = (RowBufferHead**)malloc_c(sizeof(RowBufferHead*) * (core_area.height + 1));
    RowBufferEntry** row_buffer_temps = (RowBufferEntry**)malloc_c(sizeof(RowBufferEntry*) * core_area.height);
    if(row_buffers == NULL || row_buffer_temps == NULL) {
        LOG_ERROR("Placer out of memory allocating row buffers");
        goto place_free_ret;
    }
    memset_c((char*)row_buffers, 0, sizeof(RowBufferHead*) * (core_area.height + 1));
    for(uint32_t i = 0; i < (core_area.height + 1); i++) {
        row_buffers[i] = (RowBufferHead*)malloc_c(sizeof(RowBufferHead));
        if(row_buffers[i] == NULL) {
            LOG_ERROR("Placer out of memory allocating row buffers");
            goto place_free_ret;
        }
        memset_c((char*)(row_buffers[i]), 0, sizeof(RowBufferHead));
    }
    memset_c((char*)row_buffer_temps, 0, sizeof(RowBufferEntry*) * core_area.height);
    RowBufferHead* io_cells = row_buffers[core_area.height];
    RowBufferEntry* io_cells_temp = NULL;

    uint8_t widest_buffer = 1;
    for(uint8_t i = 0; i < 4; i++) if(scl->buffer_cell->widths[i] > widest_buffer) widest_buffer = scl->buffer_cell->widths[i];
    widest_buffer++;
    while(iter) {
        total_gates++;
        while(1) {
            iter->x = xoshiro256pp_next(&xorshift_state) % (x_limit - widest_cell) + widest_cell;
            iter->y = xoshiro256pp_next(&xorshift_state) % (core_area.height - 2) + 1;
            if(iter->cell == scl->input_cell || iter->cell == scl->output_cell) {
                uint8_t side = xoshiro256pp_next(&xorshift_state) & 3;
                if((side & 1) != 0) {
                    side &= 2;
                    iter->x = side ? 0 : core_area.width - 2;
                }else {
                    side &= 2;
                    iter->y = side ? 0 : core_area.height - 1;
                }
            }
            if(p_check_overlap_exhaustive(iter, row_buffers[iter->y]) == 0) break;
        }
        iter->dirty = 1;

        RowBufferEntry* new_entry = (RowBufferEntry*)malloc_c(sizeof(RowBufferEntry));
        new_entry->cell = iter;
        if(row_buffer_temps[iter->y] == NULL) {
            row_buffers[iter->y]->next_node = new_entry;
            row_buffer_temps[iter->y] = new_entry;
            new_entry->prev_node = NULL;
        }else {
            new_entry->prev_node = row_buffer_temps[iter->y];
            row_buffer_temps[iter->y]->next_node = new_entry;
            row_buffer_temps[iter->y] = new_entry;
        }
        row_buffers[iter->y]->cell_count++;
        new_entry->next_node = NULL;

        if(iter->cell == scl->input_cell || iter->cell == scl->output_cell) {
            new_entry = (RowBufferEntry*)malloc_c(sizeof(RowBufferEntry));
            if(io_cells_temp == NULL) {
                io_cells->next_node = new_entry;
                io_cells_temp = new_entry;
                new_entry->prev_node = NULL;
            }else {
                new_entry->prev_node = io_cells_temp;
                io_cells_temp->next_node = new_entry;
                io_cells_temp = new_entry;
            }
            io_cells->cell_count++;
            new_entry->cell = iter;
            new_entry->next_node = NULL;
            total_ios++;
        }

        iter = iter->next_node;
    }
    free_c(row_buffer_temps);
    uint32_t total_wirelength = p_update_all_wirelengths(placements);
    p_visualize_placement(core_area, scl, placements, 0);
    p_sort_rows(core_area, row_buffers);
    p_optimization_iterations(50000, placements, row_buffers, total_gates, io_cells, total_ios, x_limit, scl, core_area, &xorshift_state, effort, inv_temp_decay_rate);
    p_visualize_placement(core_area, scl, placements, 400);
    p_sort_rows(core_area, row_buffers);
    uint8_t errors_found = 0;
    for(uint32_t i = 0; i < core_area.height; i++) {
        uint16_t cells_counted = 0;
        RowBufferEntry* row = row_buffers[i]->next_node;
        if(row) {
            while(row) {
                cells_counted++;
                row = row->next_node;
            }
        }
        if(cells_counted != row_buffers[i]->cell_count) {
            LOG_ERROR("Cell count inaccurate at row %u", i);
            LOG_DEBUG("%u != %u", cells_counted, row_buffers[i]->cell_count);
            errors_found = 1;
        }
    }
    if(errors_found) goto place_free_ret;

    LOG_INFO("Cell resize pass");
    iter = placements;
    uint32_t resized_count = 0;
    while(iter) {
        if(!p_is_clock(iter, clocks, num_clocks) && iter->cell != scl->input_cell && iter->cell != scl->output_cell) {
            StandardCell* cell = iter->cell;
            uint32_t wpf = iter->wire_len + iter->num_outputs * fanout_weight;
            for(uint8_t i = 1; i <= iter->size_idx; i++) wpf /= cell->size_options[i] - cell->size_options[i - 1];
            uint8_t flag = 0;
            while(wpf >= resizer_cutoff) {
                if(iter->size_idx == 3) break;
                if(cell->size_options[iter->size_idx + 1] == 0) break;
                iter->size_idx++;
                wpf /= cell->size_options[iter->size_idx] - cell->size_options[iter->size_idx - 1];
                flag = 1;
            }
            if(iter->x + cell->widths[iter->size_idx] > x_limit) {
                iter->x -= cell->widths[iter->size_idx];
                RowBufferEntry* entry = p_buffer_entry_by_mapping(row_buffers[iter->y], iter);
                if(entry->prev_node && entry->prev_node->cell->x > iter->x) {
                    CellMapping* temp = entry->prev_node->cell;
                    entry->prev_node->cell = iter;
                    entry->cell = temp;
                }
            }
            if(flag) resized_count++;
            flag = p_make_cell_fit(x_limit, iter, row_buffers[iter->y]);
            if(!flag) goto place_fitter_error;
            p_mark_dirty_after_move(iter);
        }
        iter = iter->next_node;
    }
    LOG_INFO("Resized %u cells", resized_count);
    total_wirelength = p_update_all_wirelengths(placements);
    LOG_INFO("HPWL %u", total_wirelength);
    p_visualize_placement(core_area, scl, placements, 401);

    LOG_INFO("Buffer insertion pass");
    iter = placements;
    //Need to stop the following loop at the end of the list *before* buffers were inserted
    CellMapping* orig_end = iter;
    while(orig_end->next_node) orig_end = orig_end->next_node;
    resized_count = 0;
    uint32_t too_much_count = 0;
    StandardCell* buffer_cell = scl->buffer_cell;
    while(1) {
        if(!p_is_clock(iter, clocks, num_clocks)) {
            StandardCell* cell = iter->cell;
            uint32_t wpf = iter->wire_len + iter->num_outputs * fanout_weight;
            uint32_t wpf_div = wpf;
            for(uint8_t i = 1; i <= iter->size_idx; i++) wpf_div /= cell->size_options[i] - cell->size_options[i - 1];
            if(wpf_div >= resizer_cutoff) {
                resized_count++;
                iter->size_idx = 0;
                CellMapping* buffer = (CellMapping*)malloc_c(sizeof(CellMapping));
                if(buffer == NULL) {
                    LOG_ERROR("Out of memory allocating buffer placement");
                    goto place_free_ret;
                }
                memset_c((char*)buffer, 0, sizeof(CellMapping));
                buffer->cell = buffer_cell;
                while(wpf >= resizer_cutoff) {
                    if(buffer->size_idx == 3) {
                        too_much_count++;
                        break;
                    }
                    if(buffer_cell->size_options[iter->size_idx + 1] == 0) {
                        too_much_count++;
                        break;
                    }
                    buffer->size_idx++;
                    wpf /= buffer_cell->size_options[buffer->size_idx] - buffer_cell->size_options[buffer->size_idx - 1];
                }
                //Might need a stronger cell just to drive the buffer
                if(buffer_cell->size_options[buffer->size_idx] > 8 && iter->cell->widths[1] != 0) iter->size_idx = 1;
                uint8_t ret = p_make_cell_fit(x_limit, iter, row_buffers[iter->y]);
                if(!ret) goto place_fitter_error;

                uint8_t buff_width = buffer->cell->widths[buffer->size_idx];
                buffer->x = iter->x + iter->cell->widths[iter->size_idx];
                uint8_t force_left = 0;
                if(buffer->x + buff_width >= x_limit) {
                    buffer->x = iter->x - buff_width - 2;
                    force_left = 1;
                }
                if((iter->cell == scl->input_cell || iter->cell == scl->output_cell) && buffer->x > widest_cell * 2) {
                    buffer->x -= widest_buffer + scl->tap_cell->widths[0];
                }
                buffer->y = iter->y;
                if(p_append_cell_to_buffers(placements, buffer, row_buffers)) goto place_free_ret;
                buffer->num_outputs = iter->num_outputs;
                buffer->cell_outputs = iter->cell_outputs;
                for(uint16_t i = 0; i < buffer->num_outputs; i++) {
                    CellMapping* output = buffer->cell_outputs[i];
                    for(uint8_t j = 0; j < CELL_MAX_INPUTS; j++) if(output->cell_inputs[j] == iter) output->cell_inputs[j] = buffer;
                }
                iter->num_outputs = 1;
                iter->cell_outputs = (CellMapping**)malloc_c(sizeof(CellMapping*));
                if(iter->cell_outputs == NULL) {
                    LOG_ERROR("Out of memory allocating cell outputs for buffer");
                    goto place_free_ret;
                }
                iter->cell_outputs[0] = buffer;
                buffer->cell_inputs[0] = iter;
                p_mark_dirty_after_move(buffer);
                p_mark_dirty_after_move(iter);
                //And now, we finally try to make it fit!
                if(force_left) ret = p_make_cell_fit_left(x_limit, buffer, row_buffers[buffer->y]);
                else ret = p_make_cell_fit(x_limit, buffer, row_buffers[buffer->y]);
                if(!ret) goto place_fitter_error;
            }
        }
        if(iter == orig_end) break;
        iter = iter->next_node;
    }
    LOG_INFO("Inserted %u buffers", resized_count);
    if(too_much_count) LOG_WARNING("%u nets may not have enough drive strength", too_much_count);
    total_wirelength = p_update_all_wirelengths(placements);
    LOG_INFO("HPWL %u", total_wirelength);
    p_visualize_placement(core_area, scl, placements, 402);

    LOG_INFO("Out of bounds check");
    iter = placements;
    while(iter) {
        if((int32_t)iter->x < 0 || (int32_t)iter->y < 0 || iter->x >= core_area.width || iter->y >= core_area.height) {
            LOG_ERROR("FAIL");
            goto place_free_ret;
        }
        iter = iter->next_node;
    }
    LOG_INFO("Pass!");
    x_limit += widest_cell;

    LOG_INFO("Clock Tree pass");
    uint32_t count = 0;
    for(uint16_t ci = 0; ci < num_clocks; ci++){
        uint8_t depth = 0;
        p_determine_clock_depth(placements, core_area, clocks[ci], &depth);
        LOG_INFO("Clock %s has depth %u", clocks[ci]->printable_name, depth);
        CellMapping* root_buffer;
        depth = p_cts(x_limit, placements, row_buffers, 0, depth, scl->clockbuffer_cell, core_area, clocks[ci], &root_buffer, &count);
        if(depth) goto place_free_ret;
        p_mark_dirty_after_move(clocks[ci]);
        total_wirelength = p_update_all_wirelengths(placements);
        LOG_DEBUG("HPWL %u", total_wirelength);
        p_visualize_placement(core_area, scl, placements, 403 + ci);
    }
    LOG_INFO("Inserted %u clock buffers", count);
    LOG_INFO("HPWL %u", total_wirelength);

    p_optimization_iterations(0, placements, row_buffers, total_gates, io_cells, total_ios, x_limit, scl, core_area, &xorshift_state, effort, inv_temp_decay_rate);
    p_visualize_placement(core_area, scl, placements, 405);

    iter = placements;
    while(iter) {
        iter->dirty = 1;
        iter = iter->next_node;
    }
    total_wirelength = p_update_all_wirelengths(placements);
    LOG_INFO("HPWL %u", total_wirelength);

    LOG_INFO("Diode pass");
    iter = placements;
    uint32_t diode_count = 0;
    while(iter) {
        iter->dirty = 1;

        if(iter->cell != scl->diode_cell) {
            uint8_t has_output_diode = 0;
            uint8_t do_all = 0;
            int32_t signed_diff;
            uint32_t l;
            uint8_t ret,in_idx;
            const uint32_t placement_endx = iter->x + iter->cell->widths[iter->size_idx];
            for(uint16_t i = 0; i < iter->num_outputs; i++) {
restart_diode_loop:
                CellMapping* output = iter->cell_outputs[i];
                if(output->cell == scl->diode_cell) continue;
                signed_diff = (int32_t)output->x - (int32_t)placement_endx;
                l = signed_diff < 0 ? -signed_diff : signed_diff;
                l *= scl->cell_width;
                signed_diff = (int32_t)output->y - (int32_t)iter->y;
                l += (signed_diff < 0 ? -signed_diff : signed_diff) * scl->cell_height;
                //Force diodes on IO ports for proper LibreLane top-level integration later
                if(do_all || l > diode_cutoff || (iter->cell == scl->input_cell && !has_output_diode) || output->cell == scl->output_cell) {
                    if(aggressive_diode_insertion && !do_all) {
                        do_all = 1;
                        i = 0;
                        goto restart_diode_loop;
                    }
                    if(!has_output_diode) {
                        has_output_diode = 1;
                        ret = p_insert_diode(x_limit, placements, row_buffers, iter, CELL_MAX_INPUTS, scl->diode_cell);
                        if(ret) goto place_free_ret;
                        diode_count++;
                    }
                    for(in_idx = 0; in_idx < CELL_MAX_INPUTS; in_idx++) if(output->cell_inputs[in_idx] == iter) break;
                    ret = p_insert_diode(x_limit, placements, row_buffers, output, in_idx, scl->diode_cell);
                    if(ret) goto place_free_ret;
                    diode_count++;
                }
            }
        }
        iter = iter->next_node;
    }
    total_wirelength = p_update_all_wirelengths(placements);
    LOG_INFO("Inserted %u diodes", diode_count);
    LOG_INFO("HPWL %u", total_wirelength);
    p_visualize_placement(core_area, scl, placements, 500);

    x_limit = core_area.width - 2;
    LOG_INFO("Shift cells out from underneath PDN straps");
    iter = placements;
    while(iter) {
        uint8_t cell_w = iter->cell->widths[iter->size_idx];
        for(uint16_t i = 0; i < pdn->num_stripes; i++) {
            PDNStripe stripe = pdn->stripes[i];
            uint32_t stripe_x = stripe.x / scl->cell_width;
            uint8_t stripe_w = stripe.width / scl->cell_width;
            if((iter->x <= stripe_x && cell_w + iter->x > stripe_x) || (iter->x >= stripe_x && iter->x < stripe_x + stripe_w)) {
                RowBufferEntry* entry = p_buffer_entry_by_mapping(row_buffers[iter->y], iter);
                int32_t diff = stripe_x - iter->x;
                if(stripe.type == TYPE_GND) {
                    if(diff >= 0) {
                        iter->x -= cell_w - diff;
                    }else {
                        iter->x -= cell_w - diff;
                    }
                    while(entry->prev_node && entry->prev_node->cell->x > iter->x) {
                        CellMapping* temp = entry->cell;
                        entry->cell = entry->prev_node->cell;
                        entry->prev_node->cell = temp;
                        entry = entry->prev_node;
                    }
                }else {
                    if(diff >= 0) {
                        iter->x += diff + stripe_w + 1;
                    }else {
                        iter->x += -diff + 1;
                    }
                    while(entry->next_node && entry->next_node->cell->x < iter->x) {
                        CellMapping* temp = entry->cell;
                        entry->cell = entry->next_node->cell;
                        entry->next_node->cell = temp;
                        entry = entry->next_node;
                    }
                }
                uint8_t ret = p_make_cell_fit(x_limit, iter, row_buffers[iter->y]);
                if(!ret) {
                    LOG_ERROR("Unable to make space for PDN straps - try increasing available core area");
                    goto place_free_ret;
                }
            }
        }
        iter = iter->next_node;
    }
    p_visualize_placement(core_area, scl, placements, 501);
    
    LOG_INFO("Tap insertion");
    for(uint32_t i = 0; i < core_area.height; i++) {
        uint32_t xpos = ((i & 1) == 0 ? 0 : tap_spacing >> 1) + (tap_spacing >> 1);
        uint8_t end = tap_spacing >> 2;
        if(end < 4) end = 4;
        while(xpos < core_area.width - end) {
            CellMapping* tapcell = (CellMapping*)malloc_c(sizeof(CellMapping));
            if(tapcell == NULL) {
                LOG_ERROR("Error allocating memory for tap cell placement");
                goto place_free_ret;
            }
            memset_c((char*)tapcell, 0, sizeof(CellMapping));
            tapcell->cell = scl->tap_cell;
            tapcell->x = xpos;
            tapcell->y = i;
            xpos += tap_spacing;
            if(p_append_cell_to_buffers(placements, tapcell, row_buffers)) goto place_free_ret;
            uint8_t ret = p_make_cell_fit(x_limit, tapcell, row_buffers[tapcell->y]);
            if(!ret) {
                LOG_ERROR("Unable to fit tap cell on row %u - try increasing available core area", i);
                goto place_free_ret;
            }
        }
    }
    p_visualize_placement(core_area, scl, placements, 600);

    LOG_INFO("Spacer insertion");
    uint32_t spacer_count = 0;
    for(uint32_t i = 0; i < core_area.height; i++) {
        RowBufferEntry* row = row_buffers[i]->next_node;
        if(row == NULL) continue;
        CellMapping* last_mapping = row->cell;
        row = row->next_node;
        while(row) {
            CellMapping* curr_mapping = row->cell;
            if(!(t_is_cell_connectionless(scl, curr_mapping->cell) || curr_mapping->cell == scl->diode_cell) && !(t_is_cell_connectionless(scl, last_mapping->cell) || last_mapping->cell == scl->diode_cell)) {
                uint32_t xpos = last_mapping->x + last_mapping->cell->widths[last_mapping->size_idx];
                if(xpos == curr_mapping->x) {
                    uint32_t free_left, free_right;
                    p_free_space(x_limit, curr_mapping, row_buffers[i], &free_left, &free_right);
                    if(free_right > 16) {
                        CellMapping* tapcell = (CellMapping*)malloc_c(sizeof(CellMapping));
                        if(tapcell == NULL) {
                            LOG_ERROR("Error allocating memory for spacer cell placement");
                            goto place_free_ret;
                        }
                        memset_c((char*)tapcell, 0, sizeof(CellMapping));
                        tapcell->cell = scl->tap_cell;
                        tapcell->x = xpos;
                        tapcell->y = i;
                        if(p_append_cell_to_buffers(placements, tapcell, row_buffers)) goto place_free_ret;
                        uint8_t ret = p_make_cell_fit(x_limit, tapcell, row_buffers[tapcell->y]);
                        if(!ret) {
                            LOG_ERROR("Unable to fit spacer cell on row - try increasing available core area");
                            goto place_free_ret;
                        }
                        spacer_count++;
                    }
                }
            }
            last_mapping = curr_mapping;
            row = row->next_node;
        }
    }
    LOG_INFO("Inserted %u spacers", spacer_count);
    p_visualize_placement(core_area, scl, placements, 700);

    LOG_INFO("PDN Spacer Insertion");
    spacer_count = 0;
    uint8_t widest_spacer = 0;
    for(uint8_t i = 0; i < 4; i++) if(scl->fill_cell->widths[i] != 0) widest_spacer = i;
    for(uint16_t i = 0; i < pdn->num_stripes; i++) {
        const uint8_t spacer_w = scl->fill_cell->widths[widest_spacer];
        PDNStripe stripe = pdn->stripes[i];
        for(uint32_t j = 1; j < core_area.height; j++) {
            CellMapping* fillcell = (CellMapping*)malloc_c(sizeof(CellMapping));
            if(fillcell == NULL) {
                LOG_ERROR("Error allocating memory for PDN spacer cell placement");
                goto place_free_ret;
            }
            memset_c((char*)fillcell, 0, sizeof(CellMapping));
            fillcell->cell = scl->fill_cell;
            fillcell->size_idx = widest_spacer;
            fillcell->y = j;
            fillcell->x = stripe.x / scl->cell_width - spacer_w / 2;
            if(p_append_cell_to_buffers(placements, fillcell, row_buffers)) goto place_free_ret;
            uint8_t ret = p_make_cell_fit(x_limit, fillcell, row_buffers[fillcell->y]);
            if(!ret) {
                LOG_ERROR("Unable to fit PDN spacer cell on row %u - try increasing available core area", i);
                goto place_free_ret;
            }
            spacer_count++;
        }
    }
    LOG_INFO("Inserted %u PDN spacers", spacer_count);
    p_visualize_placement(core_area, scl, placements, 701);
    p_sort_rows(core_area, row_buffers);
    LOG_INFO("Fixing overlaps");
    uint32_t fixed = 0;
    iter = placements;
    while(iter) {
        int32_t overlap = p_check_overlap_exhaustive(iter, row_buffers[iter->y]);
        if(overlap != 0) {
            uint8_t ret = p_make_cell_fit(x_limit, iter, row_buffers[iter->y]);
            if(!ret) {
                LOG_ERROR("Unable to fix overlap on row %u", iter->y);
                goto place_free_ret;
            }
            fixed++;
        }
        iter = iter->next_node;
    }
    LOG_INFO("Fixed %u overlaps", fixed);
    p_visualize_placement(core_area, scl, placements, 702);

    LOG_INFO("Fill insertion");
    CellMapping* p_tail = placements;
    while(p_tail->next_node) p_tail = p_tail->next_node;
    for(uint32_t i = 0; i < core_area.height; i++) {
        StandardCell* fill_cell = scl->fill_cell;
        RowBufferEntry* row = row_buffers[i]->next_node;
        uint32_t xpos = 0;
        while(1) {
            uint32_t c_x = row == NULL ? core_area.width : row->cell->x;
            while(c_x > xpos) {
                CellMapping* fillcell = (CellMapping*)malloc_c(sizeof(CellMapping));
                if(fillcell == NULL) {
                    LOG_ERROR("Error allocating memory for fill cell placement");
                    goto place_free_ret;
                }
                memset_c((char*)fillcell, 0, sizeof(CellMapping));
                fillcell->cell = fill_cell;
                fillcell->x = xpos;
                fillcell->y = i;
                for(uint8_t j = 0; j < 4; j++) {
                    uint8_t width = fill_cell->widths[j];
                    if(width == 0) break;
                    if(xpos + width > c_x) break;
                    fillcell->size_idx = j;
                }
                //if(p_append_cell_to_buffers(placements, fillcell, row_buffers)) goto place_free_ret;
                p_tail->next_node = fillcell;
                fillcell->prev_node = p_tail;
                p_tail = fillcell;
                xpos += fill_cell->widths[fillcell->size_idx];
            }
            if(row) xpos += row->cell->cell->widths[row->cell->size_idx];
            if(row == NULL) break;
            row = row->next_node;
        }
    }
    p_visualize_placement(core_area, scl, placements, 999);
    
    LOG_INFO("IO direction labeling");
    iter = placements;
    while(iter) {
        if(iter->cell == scl->input_cell || iter->cell == scl->output_cell) {
            if(iter->x == 0) {
                iter->size_idx = IO_DIR_WEST;
            }else if(iter->x == core_area.width - 2) {
                iter->size_idx = IO_DIR_EAST;
            }else if(iter->y == core_area.height - 1) {
                iter->size_idx = IO_DIR_NORTH;
            }else if(iter->y == 0) {
                iter->size_idx = IO_DIR_SOUTH;
            }else {
                LOG_ERROR("Found IO cell not at edge of layout (its not supposed to be where it is!)");
                goto place_free_ret;
            }
        }
        iter = iter->next_node;
    }

    LOG_INFO("Sanity checking netlist...");
    uint8_t sane = 1;
    iter = placements;
    while(iter) {
        if(iter->num_outputs == 0 && iter->cell != scl->output_cell && !t_is_cell_connectionless(scl, iter->cell) && iter->cell != scl->diode_cell) {
            LOG_ERROR("Cell %s%u has no outputs", iter->cell->name, iter->cell->size_options[iter->size_idx]);
            sane = 0;
        }
        for(uint32_t i = 0; i < iter->num_outputs; i++) {
            CellMapping* target_mapping = iter->cell_outputs[i];
            StandardCell* target_mapping_cell = target_mapping->cell;
            CellMapping* iter2 = placements;
            while(iter2 && iter2 != target_mapping) iter2 = iter2->next_node;
            if(iter2 == NULL) {
                LOG_ERROR("An output of cell %s%u is not in the netlist (%s%u)", iter->cell->name, iter->cell->size_options[iter->size_idx], target_mapping_cell->name, target_mapping_cell->size_options[target_mapping->size_idx]);
                sane = 0;
            }
            uint8_t in_idx;
            for(in_idx = 0; in_idx < CELL_MAX_INPUTS; in_idx++) if(target_mapping->cell_inputs[in_idx] == iter) break;
            if(in_idx == CELL_MAX_INPUTS) {
                LOG_ERROR("An output of cell %s%u is not know by its target, %s%u", iter->cell->name, iter->cell->size_options[iter->size_idx], target_mapping_cell->name, target_mapping_cell->size_options[target_mapping->size_idx]);
                sane = 0;
            }
        }
        for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
            if(iter->cell_inputs[i] == NULL) continue;
            CellMapping* target_mapping = iter->cell_inputs[i];
            StandardCell* target_mapping_cell = target_mapping->cell;
            CellMapping* iter2 = placements;
            while(iter2 && iter2 != target_mapping) iter2 = iter2->next_node;
            if(iter2 == NULL) {
                LOG_ERROR("An input of cell %s%u is not in the netlist (%s%u)", iter->cell->name, iter->cell->size_options[iter->size_idx], target_mapping_cell->name, target_mapping_cell->size_options[target_mapping->size_idx]);
                sane = 0;
            }
            uint32_t out_idx;
            for(out_idx = 0; out_idx < target_mapping->num_outputs; out_idx++) if(target_mapping->cell_outputs[out_idx] == iter) break;
            if(out_idx == target_mapping->num_outputs) {
                LOG_ERROR("An input of cell %s%u is not listed in its source’s (%s%u) output list", iter->cell->name, iter->cell->size_options[iter->size_idx], target_mapping_cell->name, target_mapping_cell->size_options[target_mapping->size_idx]);
                sane = 0;
            }
        }
        for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
            if(iter->cell_inputs[i] == NULL) continue;
            CellMapping* target_mapping = iter->cell_inputs[i];
            for(uint8_t j = 0; j < CELL_MAX_INPUTS; j++) {
                if(j == i) continue;
                if(iter->cell_inputs[j] == NULL) continue;
                if(iter->cell_inputs[j] == target_mapping) {
                    LOG_ERROR("Two or more inputs of cell %s%u share the same source", iter->cell->name, iter->cell->size_options[iter->size_idx]);
                }
            }
        }
        iter = iter->next_node;
    }
    if(!sane) goto place_free_ret;
    LOG_INFO("Pass!");

    LOG_INFO("Final overlap check...");
    iter = placements;
    while(iter) {
        int32_t overlap = p_check_overlap_exhaustive(iter, row_buffers[iter->y]);
        if(overlap != 0) {
            LOG_ERROR("FAIL!");
            LOG_DEBUG("%u %u %d", iter->x, iter->y, overlap);
            goto place_free_ret;
        }
        iter = iter->next_node;
    }
    LOG_INFO("Pass!");

    LOG_INFO("Out of bounds check...");
    iter = placements;
    while(iter) {
        if(iter->x >= core_area.width || iter->y >= core_area.height || iter->x + iter->cell->widths[iter->size_idx] > core_area.width) {
            LOG_ERROR("FAIL!");
            LOG_DEBUG("%u %u", iter->x, iter->y);
            LOG_DEBUG("%s", iter->cell->name);
            goto place_free_ret;
        }
        iter = iter->next_node;
    }

    ret_val = 0;
    goto place_free_buffers_ret;
place_free_ret:
    ret_val = 1;
    while(placements) {
        CellMapping* temp = placements->next_node;
        free_c(placements);
        placements = temp;
    }
place_free_buffers_ret:
    if(row_buffers) {
        for(uint32_t i = 0; i < core_area.height; i++) {
            RowBufferEntry* temp1 = row_buffers[i]->next_node;
            if(temp1 == NULL) continue;
            while(temp1) {
                RowBufferEntry* temp2 = temp1->next_node;
                free_c(temp1);
                temp1 = temp2;
            }
        }
        for(uint32_t i = 0; i < core_area.height; i++) if(row_buffers[i]) free_c(row_buffers[i]);
        free_c(row_buffers);
    }
    return ret_val;
place_fitter_error:
    LOG_ERROR("Could not fit more cells on row - try increasing available area");
    goto place_free_ret;
}
