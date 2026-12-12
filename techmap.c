#include <stdint.h>

#include "logger.h"
#include "dynmem.h"
#include "logic.h"
#include "techmap.h"
#include "utils.h"
#include "stdbridge.h"
#include "number_parser.h"

uint8_t t_read_line(ftype* infile, char** line) {
    char buff[128];
    uint32_t ptr = 0;
    uint8_t read = 0;
    while(1) {
        uint8_t r = b_fread((uint8_t*)(buff + ptr), 1, infile);
        read += r;
        if(r == 0) break;
        if(buff[ptr] == '\n') break;
        ptr++;
        if(ptr == 128) break;
    }
    if(read == 0) return read;
    if(read != 128) {
        buff[ptr] = 0;
        read--;
    }
    *line = (char*)malloc_c(sizeof(char) * (read + 1));
    memcpy_c(*line, buff, read);
    (*line)[read] = 0;
    return read;
}

uint8_t t_parse_nodes(char** str_ref, LogicNode** output, LogicNode** inputs, uint8_t* num_inputs, uint8_t* num_gates) {
    char* str = *str_ref;
    if(*str == 0) return 1;
    if(*str == '!') {
        str++;
        *str_ref = str;
        LogicNode* to_inv;
        uint8_t r = t_parse_nodes(str_ref, &to_inv, inputs, num_inputs, num_gates);
        if(r) return r;
        *output = logic_node_new(LOGIC_NOT);
        logic_node_add_output(to_inv, *output, 0);
        *num_gates = *num_gates + 1;
        return 0;
    }else if(*str == '~') {
        str++;
        if(*str != '(') {
            LOG_ERROR("Bad cell function syntax: missing '('");
            return 1;
        }
        str++;
        *str_ref = str;
        LogicNode* linputs[4];
        memset_c((char*)linputs, 0, sizeof(LogicNode*) * 4);
        uint8_t num = 0;
        for(uint8_t i = 0; i < 4; i++) {
            if(**str_ref == ')') break;
            uint8_t r = t_parse_nodes(str_ref, &(linputs[i]), inputs, num_inputs, num_gates);
            if(r) return r;
            num++;
        }
        str = *str_ref;
        if(*str != ')') {
            LOG_ERROR("Bad cell function syntax: missing ')'");
            return 1;
        }
        str++;
        *str_ref = str;
        if(num < 2) {
            LOG_ERROR("Bad cell function syntax: NAND must have at least two inputs");
            return 1;
        }
        if(num == 2) {
            *output = logic_node_new(LOGIC_NAND);
            logic_node_add_output(linputs[0], *output, 0);
            logic_node_add_output(linputs[1], *output, 1);
            *num_gates = *num_gates + 1;
            return 0;
        }
        if(num == 3) {
            LogicNode* temp = logic_node_new(LOGIC_NOT);
            LogicNode* temp2 = logic_node_new(LOGIC_NAND);
            logic_node_add_output(linputs[0], temp2, 0);
            logic_node_add_output(linputs[1], temp2, 1);
            logic_node_add_output(temp2, temp, 0);
            *output = logic_node_new(LOGIC_NAND);
            logic_node_add_output(temp, *output, 0);
            logic_node_add_output(linputs[2], *output, 1);
            *num_gates = *num_gates + 3;
            return 0;
        }
        if(num == 4) {
            LogicNode* temp = logic_node_new(LOGIC_NOT);
            LogicNode* temp2 = logic_node_new(LOGIC_NAND);
            LogicNode* temp3 = logic_node_new(LOGIC_NOT);
            LogicNode* temp4 = logic_node_new(LOGIC_NAND);
            logic_node_add_output(temp2, temp, 0);
            logic_node_add_output(temp4, temp3, 0);
            logic_node_add_output(linputs[0], temp2, 0);
            logic_node_add_output(linputs[1], temp2, 1);
            logic_node_add_output(linputs[2], temp4, 0);
            logic_node_add_output(linputs[3], temp4, 1);
            *output = logic_node_new(LOGIC_NAND);
            logic_node_add_output(temp, *output, 0);
            logic_node_add_output(temp3, *output, 1);
            *num_gates = *num_gates + 5;
            return 0;
        }
        return 1;
    }else {
        if(*num_inputs >= CELL_MAX_INPUTS) {
            LOG_ERROR("Cell has more inputs than the maximum permitted (%u)", CELL_MAX_INPUTS);
            return 1;
        }
        LogicNode* res = logic_node_new(LOGIC_INPUT);
        res->printable_name = (char*)malloc_c(2);
        if(res->printable_name == NULL) {
            LOG_ERROR("Out of memory while parsing cell function");
            free_c(res);
            return 1;
        }
        res->printable_name[0] = *str;
        str++;
        *str_ref = str;
        res->printable_name[1] = 0;
        *output = res;
        inputs[*num_inputs] = *output;
        *num_inputs = *num_inputs + 1;
        return 0;
    }
}

uint8_t t_parse_num_array(char* str, uint8_t* arr) {
    char* seek = str;
    char* pos = str;
    for(uint8_t i = 0; i < 4; i++) {
        uint8_t over = 0;
        while(1) {
            over = *seek == 0;
            if(over || *seek == ' ') break;
            seek++;
        }
        *seek = 0;
        if(!is_const_declr(pos)) {
            LOG_ERROR("Error in SCL definition: \"%s\" is not a parseable number", pos);
            return 1;
        }
        uint64_t tempI;
        uint8_t discard;
        parse_const(pos, &tempI, &discard);
        if(tempI >= 256) {
            LOG_ERROR("Error in SCL definition: value \"%lu\" is too large", tempI);
            return 1;
        }
        arr[i] = tempI;
        if(over) break;
        seek++;
        pos = seek;
    }
    return 0;
}

uint8_t t_parse_point_array(char** str_p, struct Point* arr) {
    char* str = *str_p;
    while(*str == ' ' || *str == '-') {
        if(*str == 0) return 1;
        str++;
    }
    char* seek = str;
    char* pos = str;
    for(uint8_t i = 0; i < 4; i++) {
        uint8_t over = 0;
        uint8_t all_over = 0;
        while(1) {
            all_over = *seek == 0;
            over = all_over || *seek == '-';
            if(over || *seek == ' ') break;
            seek++;
        }
        *seek = 0;
        if(!over && *(seek+1) == '-') over = 1;
        char* temp = pos;
        while(temp != seek) {
            if(*temp == ';') break;
            temp++;
        }
        if(temp == seek || temp == pos || temp == seek - 1) {
            LOG_ERROR("Error in SCL definition: bad point list syntax");
            goto t_parse_point_array_bad_ret;
        }
        *temp = 0;
        uint64_t x,y;
        uint8_t discard;
        if(!is_const_declr(pos)) {
            LOG_ERROR("Error in SCL definition: \"%s\" is not a parseable number", pos);
            goto t_parse_point_array_bad_ret;
        }
        if(!is_const_declr(temp + 1)) {
            LOG_ERROR("Error in SCL definition: \"%s\" is not a parseable number", temp + 1);
            goto t_parse_point_array_bad_ret;
        }
        parse_const(pos, &x, &discard);
        parse_const(temp + 1, &y, &discard);
        arr[i].x = x;
        arr[i].y = y;
        if(!all_over) seek++;
        pos = seek;
        if(over) break;
    }
    *str_p = seek;
    return 0;
t_parse_point_array_bad_ret:
    *str_p = seek;
    return 1;
}

uint8_t t_load_cell_def(const char* filename, SCL** scl_out) {
    ftype infile = b_fopen(filename, FILE_DIR_READ);
    if(infile == NULL) {
        LOG_ERROR("Could not open cell definition file %s", filename);
        return 1;
    }
    uint8_t flag = 1;
    StandardCell* curr_cell = NULL;
    SCL* scl = (SCL*)malloc_c(sizeof(SCL));
    if(!scl) {
        LOG_ERROR("Out of memory allocating SCL struct");
        goto load_cell_err_ret;
    }
    memset_c((char*)scl, 0, sizeof(SCL));
    scl->input_cell = (StandardCell*)malloc_c(sizeof(StandardCell));
    scl->output_cell = (StandardCell*)malloc_c(sizeof(StandardCell));
    if(scl->input_cell == NULL || scl->output_cell == NULL) {
        LOG_ERROR("Out of memory allocating input/output cells");
        goto load_cell_err_ret;
    }
    memset_c((char*)scl->input_cell, 0, sizeof(StandardCell));
    memset_c((char*)scl->output_cell, 0, sizeof(StandardCell));
    scl->input_cell->name = "input";
    scl->output_cell->name = "output";
    scl->output_cell->num_inputs = 1;
    for(uint8_t i = 0; i < 4; i++) {
        scl->input_cell->widths[i] = 2;
        scl->output_cell->widths[i] = 2;
        scl->input_cell->output_locs[i].x = 1;
        scl->input_cell->output_locs[i].y = 1;
        scl->output_cell->input_locs[i][0].x = 1;
        scl->output_cell->input_locs[i][0].y = 1;
        scl->input_cell->m2blockage[i] = 0x80;
        scl->output_cell->m2blockage[i] = 0x80;
        scl->input_cell->m2blockage_width[i] = 2;
        scl->output_cell->m2blockage_width[i] = 2;
    }
    char* temp;
    uint8_t discard;
    uint8_t res = t_read_line(&infile, &temp);
    if(res == 0 || !is_const_declr(temp)) {
        LOG_ERROR("Error in SCL definition: empty cell height line");
        goto load_cell_err_ret;
    }
    uint64_t cell_height;
    parse_const(temp, &cell_height, &discard);
    if(cell_height == 0 || cell_height > 100) {
        LOG_ERROR("Error in SCL definition: invalid cell height");
        goto load_cell_err_ret;
    }
    scl->cell_height = cell_height;
    free_c(temp);
    res = t_read_line(&infile, &temp);
    if(res == 0 || !is_const_declr(temp)) {
        LOG_ERROR("Error in SCL definition: empty cell height line");
        goto load_cell_err_ret;
    }
    uint64_t cell_width;
    parse_const(temp, &cell_width, &discard);
    if(cell_height == 0 || cell_height > 50) {
        LOG_ERROR("Error in SCL definition: invalid cell height");
        goto load_cell_err_ret;
    }
    scl->cell_width = cell_width;
    free_c(temp);
    scl->cell_height = cell_height;
    uint32_t num_cells = 0;
    while(1) {
        char* name;
        res = t_read_line(&infile, &name);
        if(res == 0) break; //EOF
        res = t_read_line(&infile, &temp);
        if(res == 0) {
            LOG_ERROR("Error in SCL definition: empty size list");
            goto load_cell_err_ret;
        }
        uint8_t sizes[4];
        memset_c((char*)sizes, 0, 4);
        if(t_parse_num_array(temp, sizes)) goto load_cell_err_ret;
        free_c(temp);
        if(sizes[0] == 0) {
            LOG_ERROR("Error in SCL definition: cell cannot have zero size");
            goto load_cell_err_ret;
        }
        res = t_read_line(&infile, &temp);
        if(res == 0) {
            LOG_ERROR("Error in SCL definition: empty function definition");
            goto load_cell_err_ret;
        }

        LogicNode* lfunction = NULL;
        LogicNode* linputs[CELL_MAX_INPUTS];
        memset_c((char*)linputs, 0, sizeof(LogicNode*) * CELL_MAX_INPUTS);
        uint8_t lnum_inputs = 0;
        uint8_t lnum_gates = 0;
        uint8_t is_special = 0;
        {
            char* tempP = temp;
            if(strcmp_c(tempP, "MUX") == 0) {
                is_special = 1;
                lnum_inputs = 3;
            }
            else if(strcmp_c(tempP, "XOR") == 0) {
                is_special = 2;
                lnum_inputs = 2;
            }
            else if(strcmp_c(tempP, "DFF") == 0) {
                is_special = 3;
                lnum_inputs = 3;
            }
            else if(strcmp_c(tempP, "ONE") == 0) is_special = 4;
            else if(strcmp_c(tempP, "ZERO") == 0) is_special = 5;
            else if(strcmp_c(tempP, "FILL") == 0) is_special = 6;
            else if(strcmp_c(tempP, "BUFF") == 0) {
                is_special = 7;
                lnum_inputs = 1;
            }
            else if(strcmp_c(tempP, "TAP") == 0) is_special = 8;
            else if(strcmp_c(tempP, "DIODE") == 0) is_special = 9;
            else if(strcmp_c(tempP, "CLKBUFF") == 0) is_special = 10;
            else {
                res = t_parse_nodes(&tempP, &lfunction, linputs, &lnum_inputs, &lnum_gates);
                if(res) goto load_cell_err_ret;
                if(strlen_c(tempP)) {
                    LOG_ERROR("Bad cell function syntax: garbage at end of expression");
                }
                //printf("%s\r\n", name);
                //logic_node_print_wavedrom_string(lfunction);
                //printf("\r\n\r\n");
            }
        }
        free_c(temp);
        res = t_read_line(&infile, &temp);
        if(res == 0) {
            LOG_ERROR("Error in SCL definition: empty cost line");
            goto load_cell_err_ret;
        }
        if(!is_const_declr(temp)) {
            LOG_ERROR("Error in SCL definition: \"%s\" is not a parseable number", temp);
            goto load_cell_err_ret;
        }
        uint64_t cost;
        parse_const(temp, &cost, &discard);
        if(cost >= 0x100000000UL || (cost == 0 && !is_special)) {
            LOG_ERROR("Error in SCL definition: size \"%lu\" is invalid", cost);
            goto load_cell_err_ret;
        }
        free_c(temp);

        res = t_read_line(&infile, &temp);
        if(res == 0) {
            LOG_ERROR("Error in SCL definition: empty widths list");
            goto load_cell_err_ret;
        }
        uint8_t widths[4];
        memset_c((char*)widths, 0, 4);
        if(t_parse_num_array(temp, widths)) goto load_cell_err_ret;
        free_c(temp);
        if(widths[0] == 0) {
            LOG_ERROR("Error in SCL definition: cell cannot have zero width");
            goto load_cell_err_ret;
        }

        res = t_read_line(&infile, &temp);
        if(res == 0) {
            LOG_ERROR("Error in SCL definition: empty input locations list");
            goto load_cell_err_ret;
        }
        char* temp2 = temp;
        Point input_locs[4][CELL_MAX_INPUTS];
        memset_c((char*)input_locs, 0, 4 * CELL_MAX_INPUTS * sizeof(Point));
        for(uint8_t i = 0; i < 4; i++) {
            if(t_parse_point_array(&temp2, input_locs[i])) goto load_cell_err_ret;
            if(*temp2 == 0) break;
        }
        free_c(temp);
        
        res = t_read_line(&infile, &temp);
        if(res == 0) {
            LOG_ERROR("Error in SCL definition: empty output locations list");
            goto load_cell_err_ret;
        }
        temp2 = temp;
        Point output_locs[4];
        memset_c((char*)output_locs, 0, 4 * sizeof(Point));
        if(t_parse_point_array(&temp2, output_locs)) goto load_cell_err_ret;
        free_c(temp);
        /*LOG_WARNING("%s", name);
        log_warning_line_start();
        for(uint8_t i = 0; i < 4; i++) {
            printf("(%d %d) ", output_locs[i].x, output_locs[i].y);
        }
        log_line_end();*/
        
        res = t_read_line(&infile, &temp);
        if(res == 0) {
            LOG_ERROR("Error in SCL definition: empty blockage settings line");
            goto load_cell_err_ret;
        }
        uint8_t m2blockage[4];
        uint8_t m2blockage_width[4];
        memset_c((char*)m2blockage, 0, 4);
        memset_c((char*)m2blockage_width, 0, 4);
        uint16_t parse_ptr = 0;
        for(uint8_t i = 0; i < 4; i++) {
            if(temp[parse_ptr] == 0) break;
            uint8_t over = temp[parse_ptr+1] == 0;
            if(temp[parse_ptr+1] != ' ' && temp[parse_ptr+1] != '(' && !over) {
                LOG_ERROR("Error in SCL definition: bad blockage settings syntax");
                goto load_cell_err_ret;
            }
            if(temp[parse_ptr] == 't') {
                if(temp[parse_ptr+1] == '(') {
                    char* parse_temp = temp + parse_ptr + 2;
                    char* parse_start = parse_temp;
                    while(*parse_temp && *parse_temp != ')') parse_temp++;
                    if(*parse_temp != ')') {
                        LOG_ERROR("Error in SCL definition: bad blockage settings syntax");
                        goto load_cell_err_ret;
                    }
                    over = *(parse_temp + 1) == 0;
                    parse_ptr += (parse_temp - parse_start) + 4;
                    *parse_temp = 0;
                    uint8_t temp_arr[4];
                    memset_c((char*)temp_arr, 0, 4);
                    if(t_parse_num_array(parse_start, temp_arr)) goto load_cell_err_ret;
                    m2blockage[i] = temp_arr[0] | 0x80;
                    m2blockage_width[i] |= temp_arr[1];
                }else {
                    m2blockage[i] = 0x80;
                    m2blockage_width[i] = widths[i];
                    parse_ptr += 2;
                }
            }else parse_ptr += 2;

            if(over) break;
        }
        free_c(temp);
        //LOG_WARNING("%s", name);
        //LOG_WARNING("%u %u %u %u", m2blockage[0], m2blockage[1], m2blockage[2], m2blockage[3]);
        //LOG_WARNING("%u %u %u %u", m2blockage_width[0], m2blockage_width[1], m2blockage_width[2], m2blockage_width[3]);

        StandardCell* cell = (StandardCell*)malloc_c(sizeof(StandardCell));
        if(cell == NULL) {
            LOG_ERROR("Out of memory allocating StandardCell struct");
            goto load_cell_err_ret;
        }
        cell->name = name;
        memcpy_c((char*)cell->size_options, (char*)sizes, 4);
        memcpy_c((char*)cell->widths, (char*)widths, 4);
        memcpy_c((char*)cell->m2blockage, (char*)m2blockage, 4);
        memcpy_c((char*)cell->m2blockage_width, (char*)m2blockage_width, 4);
        for(uint8_t i = 0; i < 4; i++) {
            cell->output_locs[i].x = output_locs[i].x;
            cell->output_locs[i].y = output_locs[i].y;
            for(uint8_t j = 0; j < CELL_MAX_INPUTS; j++) {
                cell->input_locs[i][j].x = input_locs[i][j].x;
                cell->input_locs[i][j].y = input_locs[i][j].y;
            }
        }
        cell->function = lfunction;
        cell->cost = cost / (lnum_gates == 0 ? 1 : (lnum_gates + lnum_gates / 2));
        cell->next_node = NULL;
        cell->num_inputs = lnum_inputs;
        cell->num_gates = lnum_gates;
        memcpy_c((char*)cell->inputs, (char*)linputs, sizeof(LogicNode*) * CELL_MAX_INPUTS);
        if(is_special == 1) scl->mux_cell = cell;
        else if(is_special == 2) scl->xor_cell = cell;
        else if(is_special == 3) scl->dff_cell = cell;
        else if(is_special == 4) scl->const_one_cell = cell;
        else if(is_special == 5) scl->const_zero_cell = cell;
        else if(is_special == 6) scl->fill_cell = cell;
        else if(is_special == 7) scl->buffer_cell = cell;
        else if(is_special == 8) scl->tap_cell = cell;
        else if(is_special == 9) scl->diode_cell = cell;
        else if(is_special == 10) scl->clockbuffer_cell = cell;
        else {
            if(curr_cell == NULL) {
                curr_cell = cell;
                scl->cells = cell;
            }else {
                curr_cell->next_node = cell;
                curr_cell = cell;
            }
        }
        LOG_DEBUG("%s", cell->name);
        num_cells++;
    }
    b_fclose(&infile);
    flag = 0;
    if(curr_cell == NULL) {
        LOG_ERROR("Error in SCL definition: no cells defined");
        goto load_cell_err_ret;
    }
    if(scl->mux_cell == NULL) {
        LOG_ERROR("Error in SCL definition: missing mux2 cell");
        goto load_cell_err_ret;
    }
    if(scl->xor_cell == NULL) {
        LOG_ERROR("Error in SCL definition: missing xor cell");
        goto load_cell_err_ret;
    }
    if(scl->dff_cell == NULL) {
        LOG_ERROR("Error in SCL definition: missing dff cell");
        goto load_cell_err_ret;
    }
    if(scl->const_one_cell == NULL) {
        LOG_ERROR("Error in SCL definition: missing constant one cell");
        goto load_cell_err_ret;
    }
    if(scl->const_zero_cell == NULL) {
        LOG_ERROR("Error in SCL definition: missing constant zero cell");
        goto load_cell_err_ret;
    }
    if(scl->fill_cell == NULL) {
        LOG_ERROR("Error in SCL definition: missing fill cell");
        goto load_cell_err_ret;
    }
    if(scl->buffer_cell == NULL) {
        LOG_ERROR("Error in SCL definition: missing buffer cell");
        goto load_cell_err_ret;
    }
    if(scl->clockbuffer_cell == NULL) {
        LOG_ERROR("Error in SCL definition: missing clock buffer cell");
        goto load_cell_err_ret;
    }
    if(scl->tap_cell == NULL) {
        LOG_ERROR("Error in SCL definition: missing tap cell");
        goto load_cell_err_ret;
    }
    if(scl->diode_cell == NULL) {
        LOG_ERROR("Error in SCL definition: missing diode cell");
        goto load_cell_err_ret;
    }
    LOG_INFO("SCL contains %u cells", num_cells);
    *scl_out = scl;
    scl->num_cells = num_cells;
    return 0;
load_cell_err_ret:
    if(flag) b_fclose(&infile);
    t_free_scl(scl);
    return 1;
}

void t_free_scl(SCL* scl) {
    if(scl) {
        if(scl->mux_cell) {
            if(scl->mux_cell->name) free_c(scl->mux_cell->name);
            free_c(scl->mux_cell);
        }
        if(scl->dff_cell) {
            if(scl->dff_cell->name) free_c(scl->dff_cell->name);
            free_c(scl->dff_cell);
        }
        if(scl->xor_cell) {
            if(scl->xor_cell->name) free_c(scl->xor_cell->name);
            free_c(scl->xor_cell);
        }
        if(scl->const_one_cell) {
            if(scl->const_one_cell->name) free_c(scl->const_one_cell->name);
            free_c(scl->const_one_cell);
        }
        if(scl->const_zero_cell) {
            if(scl->const_zero_cell->name) free_c(scl->const_zero_cell->name);
            free_c(scl->const_zero_cell);
        }
        if(scl->fill_cell) {
            if(scl->fill_cell->name) free_c(scl->fill_cell->name);
            free_c(scl->fill_cell);
        }
        if(scl->buffer_cell) {
            if(scl->buffer_cell->name) free_c(scl->buffer_cell->name);
            free_c(scl->buffer_cell);
        }
        if(scl->clockbuffer_cell) {
            if(scl->clockbuffer_cell->name) free_c(scl->clockbuffer_cell->name);
            free_c(scl->clockbuffer_cell);
        }
        if(scl->output_cell) free_c(scl->output_cell);
        if(scl->input_cell) free_c(scl->input_cell);
        if(scl->tap_cell) {
            if(scl->tap_cell->name) free_c(scl->tap_cell->name);
            free_c(scl->tap_cell);
        }
        if(scl->diode_cell) {
            if(scl->diode_cell->name) free_c(scl->diode_cell->name);
            free_c(scl->diode_cell);
        }
        if(scl->cells) {
            StandardCell* curr_cell = scl->cells;
            while(curr_cell) {
                StandardCell* temp = curr_cell->next_node;
                if(curr_cell->name) free_c(curr_cell->name);
                free_c(curr_cell);
                curr_cell = temp;
            }
        }
        free_c(scl);
    }
}

uint8_t t_check_match(CellMapping* mapping, LogicNode* cell_node, LogicNode* n, uint8_t root) {
    uint8_t r;
    if(cell_node->type == LOGIC_INPUT) {
        if(!mapping) goto positive_match;
        for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
            if(mapping->cell->inputs[i] == cell_node) {
                mapping->input_mappings[i] = n;
                return 1;
            }
        }
        LOG_ERROR("Unknown error during cell matching");
        return 0;
    }
    if(n->mapping != NULL) return 0; //Node is already mapped
    if(n->type == LOGIC_INPUT) return 0; //Can only match inputs to inputs
    uint16_t num_outputs = logic_node_count_outputs(n);
    if(num_outputs != 1 && !(root && num_outputs > 1)) return 0; //Only inputs can match cells with many outputs
    if(n->type == LOGIC_NAND && cell_node->type == LOGIC_NAND) {
        //Matches, recurse
        r = t_check_match(mapping, cell_node->inputs[0], n->inputs[0], 0);
        if(!r) goto match_other_way_around;
        r = t_check_match(mapping, cell_node->inputs[1], n->inputs[1], 0);
        if(r) goto positive_match;
match_other_way_around:
        r = t_check_match(mapping, cell_node->inputs[1], n->inputs[0], 0);
        if(!r) return 0;
        r = t_check_match(mapping, cell_node->inputs[0], n->inputs[1], 0);
        if(r) goto positive_match;
        return 0;
    }
    if(n->type == LOGIC_NOT && cell_node->type == LOGIC_NOT) {
        //Matches, recurse
        r = t_check_match(mapping, cell_node->inputs[0], n->inputs[0], 0);
        if(r) goto positive_match;
        return 0;
    }
    return 0; //No match
positive_match:
    if(mapping) n->mapping = mapping;
    return 1;
}

uint8_t t_techmap_node(SCL* scl, LogicNode* n, uint8_t is_reg) { //silberv
    if(n->mapping) return 0; //Already mapped
    CellMapping* cheapest_match = (CellMapping*)malloc_c(sizeof(CellMapping));
    if(!cheapest_match) {
        LOG_ERROR("Out of memory during techmapping");
        return 1;
    }
    memset_c((char*)cheapest_match, 0, sizeof(CellMapping));
    if(n->type == LOGIC_INPUT) {
        cheapest_match->cell = scl->input_cell;
        n->mapping = cheapest_match;
        cheapest_match->bit_no = n->bit_no;
        cheapest_match->total_bits = n->total_bits;
    }else if(n->type == LOGIC_OUTPUT) {
        cheapest_match->cell = is_reg ? scl->dff_cell : scl->output_cell;
        n->mapping = cheapest_match;
        cheapest_match->input_mappings[0] = n->inputs[0];
        cheapest_match->bit_no = n->bit_no;
        cheapest_match->total_bits = n->total_bits;
    }else if(n->type == LOGIC_WIRE) {
        if(n->inputs[0] == NULL) return 0;
        return t_techmap_node(scl, n->inputs[0], 0);
    }else if(n->type == LOGIC_CONST) {
        if(n->solver_inputs[0]) cheapest_match->cell = scl->const_one_cell;
        else cheapest_match->cell = scl->const_zero_cell;
        n->mapping = cheapest_match;
    }else if(n->type == LOGIC_MUX) {
        cheapest_match->cell = scl->mux_cell;
        for(uint8_t i = 0; i < 3; i++) cheapest_match->input_mappings[i] = n->inputs[i];
        n->mapping = cheapest_match;
    }else if(n->type == LOGIC_XOR) {
        cheapest_match->cell = scl->xor_cell;
        for(uint8_t i = 0; i < 2; i++) cheapest_match->input_mappings[i] = n->inputs[i];
        n->mapping = cheapest_match;
    }else if(n->type == LOGIC_BUFF) {
        cheapest_match->cell = scl->buffer_cell;
        cheapest_match->input_mappings[0] = n->inputs[0];
        n->mapping = cheapest_match;
    }else {
        StandardCell* curr_cell = scl->cells;
        while(curr_cell) {
            if((cheapest_match->cell == NULL || curr_cell->cost < cheapest_match->cell->cost) && t_check_match(NULL, curr_cell->function, n, 1)) {
                cheapest_match->cell = curr_cell;
            }
            curr_cell = curr_cell->next_node;
        }
        if(cheapest_match->cell == NULL) {
            LOG_ERROR("Techmapper unable to find a valid mapping");
            free_c(cheapest_match);
            return 1;
        }
        t_check_match(cheapest_match, cheapest_match->cell->function, n, 1);
    }
    //LOG_DEBUG("Matched %s", cheapest_match->cell->name);
    for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
        LogicNode* n2 = cheapest_match->input_mappings[i];
        if(n2) {
            uint8_t r = t_techmap_node(scl, n2, 0);
            if(r) {
                if(cheapest_match->printable_name) free_c(cheapest_match->printable_name);
                free_c(cheapest_match);
                return r;
            }
        }
    }
    if(n->printable_name) {
        uint32_t len = strlen_c(n->printable_name) + 1;
        cheapest_match->printable_name = (char*)malloc_c(len);
        memcpy_c(cheapest_match->printable_name, n->printable_name, len);
    }
    return 0;
}

uint8_t t_connect_cell_mappings(SCL* scl, LogicNode* n) {
    if(logic_node_count_outputs(n) == 0 && n->type != LOGIC_OUTPUT) return 0; //Unused
    if(n->tag == 0xFFFB) return 0;
    n->tag = 0xFFFB;
    if(n->mapping == NULL) {
        LOG_ERROR("Found mysteriously unmapped node of type %u", n->type);
        return 1;
    }
    for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
        LogicNode* n2 = n->mapping->input_mappings[i];
        if(n2) {
            n->mapping->cell_inputs[i] = n2->mapping;
            if(n->mapping->tag != 0x80000000) {
                uint8_t dup = 0;
                for(uint8_t j = 0; j < i; j++) if(n->mapping->cell_inputs[j] == n2->mapping) dup = 1;
                if(!dup) n2->mapping->num_outputs++;
            }
        }
    }
    n->mapping->tag = 0x80000000;
    for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
        LogicNode* n2 = n->mapping->input_mappings[i];
        if(n2 == NULL) continue;
        uint8_t r = t_connect_cell_mappings(scl, n2);
        if(r) return r;
    }
    return 0;
}

uint8_t t_allocate_output_list(CellMapping* m) {
    if(m->num_outputs != 0 && m->cell_outputs == NULL) {
        m->cell_outputs = (CellMapping**)malloc_c(sizeof(CellMapping*) * m->num_outputs);
        if(m->cell_outputs == NULL) {
            LOG_ERROR("Out of memory allocation standard cell output arrays");
            return 1;
        }
        memset_c((char*)m->cell_outputs, 0, sizeof(CellMapping*) * m->num_outputs);
    }
    return 0;
}

uint8_t t_create_output_lists(CellMapping* m) {
    if(m->dirty) return 0;
    m->dirty = 1;
    uint8_t ret = t_allocate_output_list(m);
    if(ret) return ret;
    for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
        CellMapping* in = m->cell_inputs[i];
        if(in) {
            ret = t_allocate_output_list(in);
            if(ret) return ret;
            uint8_t found = 0;
            for(uint16_t j = 0; j < in->num_outputs; j++) if(in->cell_outputs[j] == m) {
                found = 1;
                break;
            }
            if(!found) {
                uint32_t tag = in->tag & 0x7FFFFFFF;
                if(tag == in->num_outputs) {
                    LOG_ERROR("A standard cell had more outputs than it claimed, something is horribly wrong here");
                    return 1;
                }
                in->cell_outputs[tag] = m;
                tag++;
                in->tag = tag;
            }
        }
    }
    for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
        CellMapping* in = m->cell_inputs[i];
        if(in) {
            ret = t_create_output_lists(in);
            if(ret) return ret;
        }
    }
    return 0;
}

uint8_t t_is_mapping_clock(CellMapping* m, LogicNode** clock_nodes, uint8_t num_clocks) {
    for(uint16_t i = 0; i < num_clocks; i++) {
        if(clock_nodes[i]->mapping == m) return 1;
    }
    return 0;
}

const uint32_t fanout_limit = 8;

uint8_t t_fanout_buffers(SCL* scl, CellMapping* m, LogicNode** clock_nodes, uint8_t num_clocks, uint32_t* count) {
    if(m->tag == 0x39EF39EF) return 0;
    m->tag = 0x39EF39EF;
    uint32_t num_buffers = 0;
    CellMapping* buffers[32];
    if(!t_is_mapping_clock(m, clock_nodes, num_clocks)) {
        if(m->num_outputs > 32*fanout_limit) {
            LOG_ERROR("Maximum allowed fanout exceeded (%u)", fanout_limit*32);
            return 1;
        }
        while(m->num_outputs > fanout_limit) {
            CellMapping* buff = (CellMapping*)malloc_c(sizeof(CellMapping));
            buffers[num_buffers++] = buff;
            if(buff == NULL) goto t_fanout_alloc_err;
            memset_c((char*)buff, 0, sizeof(CellMapping));
            (*count)++;
            buff->num_outputs = fanout_limit;
            buff->cell_outputs = (CellMapping**)malloc_c(sizeof(CellMapping*) * fanout_limit);
            if(buff->cell_outputs == NULL) goto t_fanout_alloc_err;
            buff->cell = scl->buffer_cell;
            buff->cell_inputs[0] = m;
            buff->size_idx = 1;
            for(uint32_t i = 0; i < fanout_limit; i++) {
                CellMapping* output = m->cell_outputs[m->num_outputs - 1];
                buff->cell_outputs[i] = output;
                for(uint8_t j = 0; j < CELL_MAX_INPUTS; j++) if(output->cell_inputs[j] == m) {
                    output->cell_inputs[j] = buff;
                }
                m->cell_outputs[m->num_outputs - 1] = NULL;
                m->num_outputs--;
            }
        }
        for(uint32_t i = 0; i < num_buffers; i++) {
            m->cell_outputs[m->num_outputs] = buffers[i];
            m->num_outputs++;
        }
    }
    for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
        if(m->cell_inputs[i] == NULL) continue;
        uint8_t r = t_fanout_buffers(scl, m->cell_inputs[i], clock_nodes, num_clocks, count);
        if(r) return r;
    }
    return 0;
t_fanout_alloc_err:
    LOG_ERROR("Out of memory while creating fanout buffers");
    return 1;
}

const char* t_get_cell_input_name(SCL* scl, StandardCell* cell, uint8_t in_no) {
    if(cell == scl->diode_cell) {
        if(in_no == 0) return "DIODE";
        else return "UNK";
    }
    if(cell == scl->dff_cell) {
        switch(in_no) {
            default:
                return "UNK";
            case 0:
                return "D";
            case 1:
                return "PHI1";
            case 2:
                return "PHI2";
        }
    }
    if(cell == scl->mux_cell && in_no == 2) return "S";
    switch(in_no) {
        default:
            return "UNK";
        case 0:
            return "A";
        case 1:
            return "B";
        case 2:
            return "C";
        case 3:
            return "D";
    }
}

const char* t_get_cell_output_name(SCL* scl, StandardCell* cell) {
    if(cell == scl->dff_cell) return "Q";
    return "Y";
}

uint8_t t_is_cell_connectionless(SCL* scl, StandardCell* cell) {
    return cell == scl->tap_cell || cell == scl->fill_cell;
}
