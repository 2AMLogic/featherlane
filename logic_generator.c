#include <stdint.h>

#include "hash_map.h"
#include "logger.h"
#include "dynmem.h"
#include "node.h"
#include "logic.h"
#include "logic_generator.h"
#include "utils.h"
#include "xorshift.h"
#include "adder.h"

typedef struct ConditionStackEntry {
    LogicNode* and_stack;
    LogicNode* condition;
} ConditionStackEntry;

typedef struct RegisterMuxTree {
    GroupedNode* related_output;
    GroupedNode* mux_tree;
} RegisterMuxTree;

void lg_gen_name(const char* original_name, uint32_t unique_id, char** out1, char** out2) {
    uint32_t len = strlen_c(original_name) + 10;
    *out1 = malloc_c(len);
    if(out2) *out2 = malloc_c(len);
    char* out1_c = *out1;
    memset_c(out1_c, 0, len);
    memcpy_c(out1_c, original_name, len - 10);
    out1_c[len - 10] = '_';
    for(uint8_t i = 0; i < 8; i++) {
        char c = unique_id >> 28;
        unique_id <<= 4;
        if(c < 10) c += '0';
        else c = c - 10 + 'A';
        out1_c[len - 9 + i] = c;
    }
    if(out2) memcpy_c(*out2, *out1, len);
}

GroupedNode* lg_append_to_signals_list(GroupedNode* signals_list, char* name, uint8_t num_bits, uint8_t is_input, uint8_t is_reg) {
    signals_list->next_node = (GroupedNode*)malloc_c(sizeof(GroupedNode));
    GroupedNode* prev_node = signals_list;
    signals_list = signals_list->next_node;
    memset_c((char *)signals_list, 0, sizeof(GroupedNode));
    signals_list->num_bits = num_bits;
    signals_list->is_input = is_input;
    signals_list->is_reg = is_reg;
    signals_list->signal_name = name;
    signals_list->prev_node = prev_node;
    signals_list->nodes = (LogicNode**)malloc_c(sizeof(LogicNode*) * num_bits);
    memset_c((char *)signals_list->nodes, 0, sizeof(LogicNode*) * num_bits);
    return signals_list;
}

uint8_t lg_gen_many_inputs_gate(LogicNode** inputs, uint32_t num_inputs, enum LogicType type, uint8_t invert, LogicNode** output);
void lg_gen_comparator(LogicNode** a, uint8_t a_len, LogicNode** b, uint8_t b_len, uint8_t num_bits, LogicNode** gt, LogicNode** lt, LogicNode** eq);
uint8_t lg_convert_node_to_logic(Node* node, GroupedNode** res);
uint8_t lg_const_propagate(LogicNode* n, uint32_t* num_removed, uint16_t iteration);
uint8_t lg_delete_wires(LogicNode* l);
uint8_t lg_connect_references(IntHashMap* bits_map, LogicNode* l, uint32_t* connected);
LogicNode* lg_mux_tree_step(GroupedNode* select_lines, GroupedNode* values, uint64_t curr_value, uint8_t curr_bit, uint8_t total_bits, uint8_t which_bit);

uint8_t lg_const_propagate_pass(GroupedNode* signals_list, uint8_t reg_list) {
    LOG_INFO("Const propagate pass");
    uint32_t total_removed = 0;
    uint32_t removed_gates = 1;
    static uint16_t iteration = 1;
    for(uint32_t i = 0; removed_gates != 0; i++) {
        GroupedNode* curr_signal = signals_list;
        removed_gates = 0;
        while(curr_signal) {
            if(!(curr_signal->is_reg && !reg_list)) for(uint8_t j = 0; j < curr_signal->num_bits; j++) {
                LogicNode* l = curr_signal->nodes[j];
                if(l->type != LOGIC_OUTPUT && l->type != LOGIC_WIRE) continue;
                uint8_t ret = lg_const_propagate(l->inputs[0], &removed_gates, iteration);
                if(ret) {
                    LOG_ERROR("Const propagate failure");
                    return ret;
                }
            }
            curr_signal = curr_signal->next_node;
        }
        total_removed += removed_gates;
        LOG_DEBUG("Iteration %u: removed %u gates", i, removed_gates);
        iteration++;
    }
    LOG_INFO("Removed %u redundant gates", total_removed);
    return 0;
}

uint8_t logic_node_from_ast(Node* comb_nodes, Node* seq_nodes, LogicGenRet** conv_res) {
    *conv_res = NULL;
    LogicGenRet* res = (LogicGenRet*)malloc_c(sizeof(LogicGenRet));
    if(!res) {
        LOG_ERROR("Failed to allocate memory for conversion result struct");
        return 1;
    }
    memset_c((char*)res, 0, sizeof(LogicGenRet));
    //Not actually used for RNG purposes, but to obtain a number sequence for naming hidden signals
    uint32_t xorshift_state = 0xCAFFEE00;
	//Count inputs
    uint32_t num_inputs = 0;
    uint32_t num_outputs = 0;
    uint32_t num_regs = 0;
    uint32_t num_wires = 0;
    uint32_t num_io_groups = 0;
    uint32_t num_reg_groups = 0;
    Node* curr_node = comb_nodes;
    while(curr_node) {
        if(curr_node->type == NODE_TYPE_INPUT) {
            num_inputs += curr_node->bits_start;
            num_io_groups++;
        }
        if(curr_node->type == NODE_TYPE_OUTPUT) {
            num_outputs += curr_node->bits_start;
            num_io_groups++;
        }
        if(curr_node->type == NODE_TYPE_WIRE) {
            num_wires += curr_node->bits_start;
            num_io_groups++;
        }
        if(curr_node->type == NODE_TYPE_REG) {
            num_inputs += curr_node->bits_start;
            num_reg_groups++;
            num_io_groups++;
            num_regs += curr_node->bits_start;
        }
        curr_node = curr_node->next_node;
    }
    curr_node = seq_nodes;
    while(curr_node) {
        if(curr_node->type == NODE_TYPE_IF || curr_node->type == NODE_TYPE_ASSIGN) num_io_groups++;
        curr_node = curr_node->next_node;
    }
    LOG_INFO("Design has %u inputs, %u outputs and %u regs", num_inputs, num_outputs, num_regs);
	res->l_bits_map.capacity = num_io_groups + 16;
	map_allocate(&(res->l_bits_map));
    res->l_regs_map.capacity = num_reg_groups + 16;
    map_allocate(&(res->l_regs_map));
    LOG_DEBUG("%lu bytes of memory needed for I/O logic nodes", sizeof(LogicNode) * (num_inputs + num_outputs + num_regs));
    LogicNode* input_nodes = (LogicNode *)malloc_c(sizeof(LogicNode) * num_inputs);
    LogicNode* output_nodes = (LogicNode *)malloc_c(sizeof(LogicNode) * num_outputs);
    LogicNode* wire_nodes = NULL;
    LogicNode* reg_output_nodes = (LogicNode *)malloc_c(sizeof(LogicNode) * num_regs);
    GroupedNode* signals_list = (GroupedNode*)malloc_c(sizeof(GroupedNode));
    GroupedNode* reg_signals_list = (GroupedNode*)malloc_c(sizeof(GroupedNode));

    if(!input_nodes || !output_nodes || !signals_list || !reg_signals_list || !reg_output_nodes) {
        LOG_ERROR("Out of memory allocating I/O logic nodes");
        goto ast_conv_ret;
    }
    memset_c((char *)input_nodes, 0, sizeof(LogicNode) * num_inputs);
    memset_c((char *)output_nodes, 0, sizeof(LogicNode) * num_outputs);
    memset_c((char *)reg_output_nodes, 0, sizeof(LogicNode) * num_regs);
    memset_c((char *)signals_list, 0, sizeof(GroupedNode));
    memset_c((char *)reg_signals_list, 0, sizeof(GroupedNode));
    res->num_outputs = num_outputs;
    res->num_inputs = num_inputs;
    res->num_regs = num_regs;
    res->input_nodes = input_nodes;
    res->output_nodes = output_nodes;
    res->reg_output_nodes = reg_output_nodes;
    res->signals_list = signals_list;
    res->reg_signals_list = reg_signals_list;

    {
        GroupedNode* curr_signal = signals_list;
        GroupedNode* curr_reg_signal = reg_signals_list;

        curr_node = comb_nodes;
        uint32_t curr_input = 0;
        uint32_t curr_output = 0;
        uint32_t curr_reg = 0;
        while(curr_node) {
            if(curr_output > num_outputs || curr_input > num_inputs) {
                LOG_ERROR("Unexpected overflow");
                goto ast_conv_ret;
            }
            if(curr_node->type == NODE_TYPE_INPUT || curr_node->type == NODE_TYPE_REG) {
                curr_signal = lg_append_to_signals_list(curr_signal, curr_node->str_value, curr_node->bits_start, 1, curr_node->type == NODE_TYPE_REG);
                for(uint8_t i = 0; i < curr_node->bits_start; i++) {
                    input_nodes[curr_input].type = LOGIC_INPUT;
                    input_nodes[curr_input].bit_no = i;
                    input_nodes[curr_input].total_bits = curr_node->bits_start;
                    input_nodes[curr_input].printable_name = curr_node->str_value;
                    curr_signal->nodes[i] = input_nodes + curr_input;
                    curr_input++;
                }
                map_insert(&(res->l_bits_map), curr_node->str_value, (uint64_t)curr_signal);
            }
            if(curr_node->type == NODE_TYPE_OUTPUT) {
                curr_signal = lg_append_to_signals_list(curr_signal, curr_node->str_value, curr_node->bits_start, 0, curr_node->type == NODE_TYPE_REG);
                for(uint8_t i = 0; i < curr_node->bits_start; i++) {
                    output_nodes[curr_output].type = LOGIC_OUTPUT;
                    output_nodes[curr_output].bit_no = i;
                    output_nodes[curr_output].total_bits = curr_node->bits_start;
                    output_nodes[curr_output].printable_name = curr_node->str_value;
                    curr_signal->nodes[i] = output_nodes + curr_output;
                    curr_output++;
                }
                map_insert(&(res->l_bits_map), curr_node->str_value, (uint64_t)curr_signal);
            }
            if(curr_node->type == NODE_TYPE_REG) {
                curr_reg_signal = lg_append_to_signals_list(curr_reg_signal, curr_node->str_value, curr_node->bits_start, 0, 1);
                for(uint8_t i = 0; i < curr_node->bits_start; i++) {
                    reg_output_nodes[curr_reg].type = LOGIC_OUTPUT;
                    reg_output_nodes[curr_reg].bit_no = i;
                    reg_output_nodes[curr_reg].total_bits = curr_node->bits_start;
                    reg_output_nodes[curr_reg].printable_name = curr_node->str_value;
                    curr_reg_signal->nodes[i] = reg_output_nodes + curr_reg;
                    curr_reg++;
                }
                map_insert(&(res->l_regs_map), curr_node->str_value, (uint64_t)curr_reg_signal);
            }
            curr_node = curr_node->next_node;
        }
        LOG_INFO("Captured I/O signals");
    }

    //Take the expressions of all IF conditions and reg assignements and factor them out into internal wires
    //i.e.
    //r <= a ^ b;
    //becomes:
    //wire r_wire_0 = a ^ b;
    //r <= r_wire_0;
    curr_node = seq_nodes;
    Node* curr_node_list = comb_nodes;
    while(curr_node_list->next_node) curr_node_list = curr_node_list->next_node;
    uint32_t num_inserted = 0;
    while(curr_node) {
        uint8_t is_assign = curr_node->type == NODE_TYPE_ASSIGN;
        if(is_assign || curr_node->type == NODE_TYPE_IF) {
            uint64_t temp = 0;
            if(is_assign && !map_contains(&(res->l_bits_map), curr_node->str_value, &temp)) {
                LOG_ERROR("Unknown identifier \"%s\" in assignment", curr_node->str_value);
                goto ast_conv_ret;
            }
            Node* wire_node = node_new(NODE_TYPE_WIRE);
            xorshift_state = xorshift32_next(xorshift_state);
            if(is_assign) {
                wire_node->bits_start = temp ? ((GroupedNode*)temp)->num_bits : 1;
                wire_node->children[0] = curr_node->children[0];
                Node* ref_node = node_new(NODE_TYPE_IDENTIFIER);
                lg_gen_name(curr_node->str_value, xorshift_state, &(wire_node->str_value), &(ref_node->str_value));
                if(curr_node->bits_start != 0) {
                    Node* expr_node = node_new(NODE_TYPE_EXPRESSION);
                    Node* concat_node = node_new(NODE_TYPE_CONCAT);
                    expr_node->children[0] = concat_node;
                    concat_node->children[0] = wire_node->children[0];
                    Node* const_node = node_new(NODE_TYPE_INTEGER);
                    const_node->bits_start = curr_node->bits_start;
                    concat_node->children[0]->next_node = const_node;
                    wire_node->children[0] = expr_node;
                }
                curr_node->children[0] = ref_node;
            }else {
                wire_node->bits_start = 1;
                wire_node->children[0] = curr_node->children[0];
                curr_node->children[0] = node_new(NODE_TYPE_IDENTIFIER);
                lg_gen_name("ifcond", xorshift_state, &(wire_node->str_value), &(curr_node->children[0]->str_value));
                //Remind me to never do this again...
                //This is ugly as all hell!
                Node* zero_node = node_new(NODE_TYPE_INTEGER);
                zero_node->int_value = 0;
                zero_node->bits_start = 1;
                Node* comp_node = node_new(NODE_TYPE_COMPARISON);
                comp_node->int_value = OP_NOT_EQUALS;
                comp_node->children[0] = zero_node;
                comp_node->children[1] = wire_node->children[0];
                wire_node->children[0] = comp_node;
                wire_node->bits_start = 1;

                Node* expr_node = node_new(NODE_TYPE_EXPRESSION);
                expr_node->children[0] = wire_node->children[0];
                wire_node->children[0] = expr_node;
            }
            curr_node_list->next_node = wire_node;
            wire_node->prev_node = curr_node_list;
            curr_node_list = wire_node;
            num_inserted++;
            num_wires += wire_node->bits_start;
        }
        curr_node = curr_node->next_node;
    }
    LOG_INFO("Inserted %u internal wires", num_inserted);

    LOG_INFO("Design has %u wire bits", num_wires);
    LOG_DEBUG("%lu bytes of memory needed for wire logic nodes", sizeof(LogicNode) * num_wires);
    wire_nodes = (LogicNode *)malloc_c(sizeof(LogicNode) * num_wires);
    if(!wire_nodes) {
        LOG_ERROR("Out of memory allocation wire logic nodes");
        goto ast_conv_ret;
    }
    memset_c((char *)wire_nodes, 0, sizeof(LogicNode) * num_wires);
    res->num_wires = num_wires;
    res->wire_nodes = wire_nodes;

    {
        curr_node = comb_nodes;
        uint32_t curr_wire = 0;
        GroupedNode* curr_signal = signals_list;
        while(curr_signal->next_node) curr_signal = curr_signal->next_node;
        while(curr_node) {
            if(curr_node->type == NODE_TYPE_WIRE) {
                curr_signal = lg_append_to_signals_list(curr_signal, curr_node->str_value, curr_node->bits_start, 0, 0);
                for(uint8_t i = 0; i < curr_node->bits_start; i++) {
                    wire_nodes[curr_wire].type = LOGIC_WIRE;
                    wire_nodes[curr_wire].bit_no = i;
                    wire_nodes[curr_wire].total_bits = curr_node->bits_start;
                    wire_nodes[curr_wire].printable_name = curr_node->str_value;
                    curr_signal->nodes[i] = wire_nodes + curr_wire;
                    curr_wire++;
                }
                map_insert(&(res->l_bits_map), curr_node->str_value, (uint64_t)curr_signal);
            }
            curr_node = curr_node->next_node;
        }
    }

    /*for(uint8_t i = 0; i < 2; i++) {
        Node* debug = i ? seq_nodes : comb_nodes;
        while(debug) {
            log_debug_line_start();
            node_debug_print(debug);
            log_line_end();
            debug = debug->next_node;
        }
    }*/
    
    LOG_INFO("Gen logic pass");
    curr_node = comb_nodes;
    while(curr_node) {
        if(curr_node->type == NODE_TYPE_OUTPUT || curr_node->type == NODE_TYPE_WIRE) {
            //log_warning_line_start();
            //node_debug_print(curr_node);
            //log_line_end();
            GroupedNode* g;
            uint8_t resp = lg_convert_node_to_logic(curr_node->children[0], &g);
            if(resp) goto ast_conv_ret;
            GroupedNode* iter = NULL;
            if(!map_contains(&(res->l_bits_map), curr_node->str_value, (uint64_t*)&iter) || iter == NULL) {
                LOG_ERROR("What?");
                goto ast_conv_ret;
            }
            for(uint8_t i = 0; i < iter->num_bits; i++) {
                LogicNode* to_link = NULL;
                if(i < g->num_bits) to_link = g->nodes[i];
                else to_link = logic_node_new(LOGIC_CONST);
                logic_node_add_output(to_link, iter->nodes[i], 0);
            }
            if(g->num_bits > iter->num_bits) {
                for(uint8_t i = iter->num_bits; i < g->num_bits; i++) logic_node_free_recursive_up(g->nodes[i]);
            }
            free_c(g->nodes);
            free_c(g);
        }
        curr_node = curr_node->next_node;
    }
    if(lg_const_propagate_pass(signals_list, 0)) goto ast_conv_ret;

    //Deal with IFs
    LOG_INFO("Building mux chains");
    ConditionStackEntry* condition_stack = (ConditionStackEntry*)malloc_c(MAX_NESTING_LEVEL * sizeof(ConditionStackEntry));
    if(condition_stack == NULL) {
        LOG_ERROR("Failed to allocate memory for condition stack");
        goto ast_conv_ret;
    }
    memset_c((char *)condition_stack, 0, MAX_NESTING_LEVEL * sizeof(ConditionStackEntry));
    LOG_DEBUG("Allocated %lu bytes for condition stack", MAX_NESTING_LEVEL * sizeof(ConditionStackEntry));
    RegisterMuxTree* mux_trees = (RegisterMuxTree*)malloc_c(num_reg_groups * sizeof(RegisterMuxTree));
    if(mux_trees == NULL) {
        LOG_ERROR("Failed to allocate memory for mux tree metadata");
        goto ast_conv_ret;
    }
    memset_c((char *)mux_trees, 0, num_reg_groups * sizeof(RegisterMuxTree));
    LOG_DEBUG("Allocated %lu bytes for mux tree metadata", num_reg_groups * sizeof(RegisterMuxTree));

    {
        GroupedNode* iter = reg_signals_list->next_node;
        uint32_t curr_reg = 0;
        while(iter) {
            mux_trees[curr_reg].mux_tree = logic_new_grouped_node(NULL, iter->num_bits);
            for(uint8_t i = 0; i < iter->num_bits; i++) {
                LogicNode* l = logic_node_new(LOGIC_REFERENCE);
                l->bit_no = i;
                l->total_bits = iter->num_bits;
                l->printable_name = iter->signal_name;
                mux_trees[curr_reg].mux_tree->nodes[i] = l;
            }
            mux_trees[curr_reg].related_output = iter;
            curr_reg++;
            iter = iter->next_node;
        }
    }

    uint16_t nesting_depth = 0;
    curr_node = seq_nodes;
    condition_stack[0].and_stack = logic_node_new(LOGIC_CONST);
    condition_stack[0].and_stack->solver_inputs[0] = 1;
    condition_stack[0].condition = condition_stack[0].and_stack;
    while(curr_node) {
        uint8_t is_elseif = curr_node->type == NODE_TYPE_ENDIF && curr_node->int_value == 2;
        LogicNode* ifcond = NULL;
        if(curr_node->type == NODE_TYPE_IF || is_elseif) {
            Node* cond_node = curr_node;
            if(is_elseif) cond_node = curr_node->next_node;
            GroupedNode* found = (GroupedNode*)map_lookup(&(res->l_bits_map), cond_node->children[0]->str_value);
            ifcond = logic_node_new(LOGIC_REFERENCE);
            ifcond->printable_name = found->signal_name;
        }
        if(curr_node->type == NODE_TYPE_IF) {
            if(nesting_depth == MAX_NESTING_LEVEL - 1) {
                LOG_ERROR("L%u: exceeded maximum nesting depth of %u", curr_node->file_line, MAX_NESTING_LEVEL);
                goto ast_conv_ret;
            }
            LogicNode* and_stack_next = logic_node_new(LOGIC_AND);
            LogicNode* condition = ifcond;
            logic_node_add_output(condition_stack[nesting_depth].condition, and_stack_next, 0);
            logic_node_add_output(condition, and_stack_next, 1);
            condition_stack[++nesting_depth].and_stack = and_stack_next;
            condition_stack[nesting_depth].condition = and_stack_next;
        }
        if(curr_node->type == NODE_TYPE_ENDIF) {
            if(curr_node->int_value == 0) {
                nesting_depth--;
            }else {
                LogicNode* and_stack_next = logic_node_new(LOGIC_AND);
                LogicNode* not_gate = logic_node_new(LOGIC_NOT);
                logic_node_add_output(condition_stack[nesting_depth].and_stack->inputs[0], and_stack_next, 0);
                logic_node_add_output(condition_stack[nesting_depth].and_stack->inputs[1], not_gate, 0);
                logic_node_add_output(not_gate, and_stack_next, 1);
                if(is_elseif) {
                    LogicNode* elseif_cond = logic_node_new(LOGIC_AND);
                    logic_node_add_output(and_stack_next, elseif_cond, 0);
                    logic_node_add_output(ifcond, elseif_cond, 1);
                    and_stack_next = elseif_cond;
                }
                condition_stack[nesting_depth].and_stack = and_stack_next;
                condition_stack[nesting_depth].condition = and_stack_next;
            }
            if(is_elseif) curr_node = curr_node->next_node;
        }
        if(curr_node->type == NODE_TYPE_ASSIGN) {
            RegisterMuxTree* found = NULL;
            for(uint32_t i = 0; i < num_reg_groups; i++) {
                if(strcmp_c(mux_trees[i].related_output->signal_name, curr_node->str_value) == 0) {
                    found = mux_trees + i;
                    break;
                }
            }
            GroupedNode* rhs = (GroupedNode*)map_lookup(&(res->l_bits_map), curr_node->children[0]->str_value);
            for(uint8_t i = curr_node->bits_start; i <= curr_node->bits_end; i++) {
                LogicNode* l = logic_node_new(LOGIC_MUX);
                logic_node_add_output(found->mux_tree->nodes[i], l, 0);
                LogicNode* l2 = logic_node_new(LOGIC_REFERENCE);
                l2->bit_no = i;
                l2->printable_name = rhs->signal_name;
                logic_node_add_output(l2, l, 1);
                logic_node_add_output(condition_stack[nesting_depth].condition, l, 2);
                found->mux_tree->nodes[i] = l;

                if(strspn_c(l2->printable_name, "testtest") > 5 && i == 0) {
                    LOG_WARNING("%s", l2->printable_name);
                    log_warning_line_start();
                    logic_node_print_wavedrom_string(l);
                    log_line_end();
                }
            }
        }
        curr_node = curr_node->next_node;
    }
    free_c(condition_stack);
    for(uint32_t i = 0; i < num_reg_groups; i++) {
        GroupedNode* gn = mux_trees[i].related_output;
        for(uint8_t j = 0; j < gn->num_bits; j++) {
            logic_node_add_output(mux_trees[i].mux_tree->nodes[j], gn->nodes[j], 0);
        }
    }
    free_c(mux_trees);
    if(lg_const_propagate_pass(reg_signals_list, 1)) goto ast_conv_ret;

    //Recursively connect references until everything is resolved and all logic networks are
    //Between circuit inputs and outputs
    LOG_INFO("Connect references");
    while(1) {
        uint32_t temp = 0;
        GroupedNode* iter = signals_list;
        while(iter) {
            if(iter->is_input) {
                iter = iter->next_node;
                continue;
            }
            for(uint8_t i = 0; i < iter->num_bits; i++) {
                uint8_t ret = lg_connect_references(&(res->l_bits_map), iter->nodes[i], &temp);
                if(ret) goto ast_conv_ret;
                //LOG_INFO("%s/%u %u", iter->signal_name, i, temp);
            }
            iter = iter->next_node;
        }
        iter = reg_signals_list;
        while(iter) {
            for(uint8_t i = 0; i < iter->num_bits; i++) {
                uint8_t ret = lg_connect_references(&(res->l_bits_map), iter->nodes[i], &temp);
                if(ret) goto ast_conv_ret;
            }
            iter = iter->next_node;
        }
        if(temp) continue;
        if(lg_const_propagate_pass(signals_list, 0)) goto ast_conv_ret;
        if(lg_const_propagate_pass(reg_signals_list, 1)) goto ast_conv_ret;
        break;
    }

    {
        LOG_INFO("Remove unused pass");
        uint32_t removed = 0;
        GroupedNode* iter = signals_list->next_node;
        while(iter) {
            uint8_t group_removed = 0;
            if(!iter->is_input) for(uint8_t i = 0; i < iter->num_bits; i++) {
                if(iter->nodes[i]->type == LOGIC_OUTPUT) break;
                //LOG_INFO("%s %u", iter->signal_name, logic_node_count_outputs(iter->nodes[i]->inputs[0]) - 1);
                if(logic_node_count_outputs(iter->nodes[i]->inputs[0]) == 1) {
                    group_removed++;
                }
            }
            if(group_removed == iter->num_bits) {
                iter->prev_node->next_node = iter->next_node;
                if(iter->next_node) iter->next_node->prev_node = iter->prev_node;
                GroupedNode* temp = iter;
                iter = iter->next_node;
                removed += group_removed;
                for(uint8_t i = 0; i < temp->num_bits; i++) if(temp->nodes[i]) {
                    LogicNode* tempNode = temp->nodes[i]->inputs[0];
                    logic_node_remove_output(tempNode, temp->nodes[i]);
                    logic_node_free_recursive_up(tempNode);
                }
                free_c(temp->nodes);
                free_c(temp);
                continue;
            }
            iter = iter->next_node;
        }
        LOG_INFO("Removed %u unused logic networks", removed);
    }
    for(uint32_t i = 0; i < num_wires; i++) {
        if(logic_node_count_outputs(wire_nodes + i) != 0) {
            lg_delete_wires(wire_nodes + i);
        }
    }

    /*if(verbose_logging) {
        log_debug_line_start();
        printf("Bits map dump:\r\n");
        map_debug_print(&(res->l_bits_map));
        map_debug_print(&(res->l_regs_map));
        log_line_end();
    }*/
    *conv_res = res;
    return 0;
ast_conv_ret:
    lg_free_ret(res);
    return 1;
}

uint8_t lg_remove_dangling_nodes(LogicNode* l) {
    if(l->tag == 0xFFFC) return 0;
restart:
    NodeList* iter = l->outputs.next_node;
    while(iter) {
        if(iter->node->type == LOGIC_WIRE && l->printable_name == NULL) {
            l->printable_name = iter->node->printable_name;
            l->bit_no = iter->node->bit_no;
        }
        uint8_t ret = lg_remove_dangling_nodes(iter->node);
        if(ret) goto restart;
        iter = iter->next_node;
    }
    if(l->type == LOGIC_OUTPUT || l->type == LOGIC_WIRE || l->type == LOGIC_INPUT) return 0;
    uint32_t num_outs = logic_node_count_outputs(l);
    uint8_t is_loose_wire = num_outs == 1 && l->outputs.next_node->node->type == LOGIC_WIRE;
    if(num_outs == 0 || is_loose_wire) {
        if(is_loose_wire) logic_node_remove_output(l, l->outputs.next_node->node);
        for(uint8_t i = 0; i < 3; i++) if(l->inputs[i]) logic_node_remove_output(l->inputs[i], l);
        logic_node_free(l);
        return 1;
    }
    l->tag = 0xFFFC;
    return 0;
}

uint8_t lg_transform_node(LogicNode* l) {
    if(l->tag == 0xFFFE) return 0;
    LogicNode* in1 = l->inputs[0];
    LogicNode* in2 = l->inputs[1];
    if(l->type == LOGIC_OR) {
        logic_node_remove_output(in1, l);
        logic_node_remove_output(in2, l);
        LogicNode* inv1 = logic_node_new(LOGIC_NOT);
        LogicNode* inv2 = logic_node_new(LOGIC_NOT);
        l->type = LOGIC_NAND;
        logic_node_add_output(in1, inv1, 0);
        logic_node_add_output(in2, inv2, 0);
        logic_node_add_output(inv1, l, 0);
        logic_node_add_output(inv2, l, 1);
    }
    if(l->type == LOGIC_AND) {
        LogicNode* inv = logic_node_new(LOGIC_NOT);
        l->type = LOGIC_NAND;
        uint8_t res = logic_node_reroute_outputs(l, inv);
        if(res) return res;
        logic_node_add_output(l, inv, 0);
    }
    l->tag = 0xFFFE;
    for(uint8_t i = 0; i < 3; i++) if(l->inputs[i]) {
        uint8_t res = lg_transform_node(l->inputs[i]);
        if(res) return res;
    }
    return 0;
}

uint8_t lg_nand_transform(GroupedNode* signal_list, uint8_t is_reg) {
    LOG_INFO("Transform pass");
    while(signal_list) {
        for(uint32_t i = 0; i < signal_list->num_bits; i++) {
            LogicNode* node = signal_list->nodes[i];
            if(node->type != LOGIC_OUTPUT) continue;
            uint8_t ret = lg_transform_node(node);
            if(ret) {
                LOG_ERROR("Error transforming netlist for techmaping");
                return 1;
            }
        }
        signal_list = signal_list->next_node;
    }
    if(lg_const_propagate_pass(signal_list, is_reg)) return 1;
    return 0;
}

void lg_free_ret(LogicGenRet* ret) {
    map_free(&(ret->l_bits_map));
    map_free(&(ret->l_regs_map));
    for(uint8_t i = 0; i < 4; i++) {
        LogicNode* to_free = NULL;
        uint32_t num = 0;
        switch(i) {
            case 0:
                to_free = ret->input_nodes;
                num = ret->num_inputs;
                break;
            case 1:
                to_free = ret->output_nodes;
                num = ret->num_outputs;
                break;
            case 2:
                to_free = ret->wire_nodes;
                num = ret->num_wires;
                break;
            case 3:
                to_free = ret->reg_output_nodes;
                num = ret->num_regs;
                break;
        }
        if(to_free) {
            for(uint32_t j = 0; j < num; j++) {
                if(i == 0) {
                    while(to_free[j].outputs.next_node) logic_node_remove_output(to_free + j, to_free[j].outputs.next_node->node);
                }else if(to_free[j].inputs[0]) {
                    LogicNode* temp = to_free[j].inputs[0];
                    logic_node_remove_output(temp, to_free + j);
                    logic_node_free_recursive_up(temp);
                }
            }
            logic_node_free(to_free);
        }
    }
    for(uint8_t i = 0; i < 2; i++) {
        GroupedNode* iter = i == 0 ? ret->signals_list : ret->reg_signals_list;
        while(iter) {
            GroupedNode* temp = iter;
            iter = iter->next_node;
            free_c(temp);
        }
    }
    free_c(ret);
}

uint8_t lg_delete_wires(LogicNode* l) {
    if(l->type == LOGIC_WIRE) {
        LogicNode* in = l->inputs[0];
        logic_node_remove_output(in, l);
        uint8_t r = logic_node_reroute_outputs(l, in);
        if(r) return r;
        if(in->printable_name) {
            if(l->printable_name) free_c(l->printable_name);
        }else in->printable_name = l->printable_name;
        l->printable_name = NULL;
        return lg_delete_wires(in);
    }
    for(uint8_t i = 0; i < 3; i++) if(l->inputs[i]) {
        uint8_t r = lg_delete_wires(l->inputs[i]);
        if(r) return r;
    }
    return 0;
}

uint8_t lg_connect_references(IntHashMap* bits_map, LogicNode* l, uint32_t* connected) {
    if(l->tag == 0xFFFF) return 0;
    uint8_t dont_propagate = 0;
    for(uint8_t i = 0; i < 3; i++) if(l->inputs[i] && l->inputs[i]->type == LOGIC_REFERENCE) {
        *connected = *connected + 1;
        LogicNode* n = l->inputs[i];
        uint64_t temp = 0;
        if(!map_contains(bits_map, n->printable_name, &temp)) {
            LOG_ERROR("Unknown reference \"%s\"", n->printable_name);
            return 1;
        }
        GroupedNode* gn = (GroupedNode*)temp;
        logic_node_remove_output(n, l);
        LogicNode* ref = gn->nodes[n->bit_no]->inputs[0];
        if(gn->is_input) {
            ref = gn->nodes[n->bit_no];
            dont_propagate |= 1 << i;
        }
        if(!ref) {
            LOG_ERROR("Incomplete signal \"%s\"", gn->signal_name);
            return 1;
        }
        uint8_t ret = logic_node_add_output(ref, l, i);
        if(logic_node_count_outputs(n) == 0) logic_node_free(n);
        if(ret) return ret;
    }
    l->tag = 0xFFFF;
    for(uint8_t i = 0; i < 3; i++) if((dont_propagate & (1 << i)) == 0 && l->inputs[i]) {
        uint8_t ret = lg_connect_references(bits_map, l->inputs[i], connected);
        if(ret) return ret;
    }
    return 0;
}

uint8_t lg_check_num_const(LogicNode* n, uint8_t* const_val) {
    uint8_t res = 0;
    for(uint8_t i = 0; i < 3; i++) {
        if(n->inputs[i] && n->inputs[i]->type == LOGIC_CONST) {
            res++;
            *const_val = n->inputs[i]->solver_inputs[0];
        }
    }
    return res;
}

void lg_replace_with_const(LogicNode* n, uint8_t const_val) {
    for(uint8_t i = 0; i < 3; i++) if(n->inputs[i]) {
        LogicNode* temp = n->inputs[i];
        logic_node_remove_output(temp, n);
        logic_node_free_recursive_up(temp);
    }
    n->inputs[0] = NULL;
    n->inputs[1] = NULL;
    n->inputs[2] = NULL;
    n->type = LOGIC_CONST;
    n->printable_name = NULL;
    n->solver_inputs[0] = const_val;
    n->bit_no = 0;
}

uint8_t lg_replace_with_wire(LogicNode* n, uint8_t invert) {
    LogicNode* non_const_input = NULL;
    if(n->inputs[2]) return 1;
    LogicNode* in1 = n->inputs[0];
    LogicNode* in2 = n->inputs[1];
    if(in1->type != LOGIC_CONST && in2->type != LOGIC_CONST) return 1;
    logic_node_remove_output(in1, n);
    logic_node_remove_output(in2, n);
    if(in1->type == LOGIC_CONST) logic_node_free_recursive_up(in1);
    else non_const_input = in1;
    if(in2->type == LOGIC_CONST) logic_node_free_recursive_up(in2);
    else non_const_input = in2;
    if(non_const_input == NULL) return 1;
    LogicNode* ref_node = non_const_input;
    if(invert) {
        LogicNode* inverter = logic_node_new(LOGIC_NOT);
        logic_node_add_output(ref_node, inverter, 0);
        ref_node = inverter;
    }
    uint8_t ret = logic_node_reroute_outputs(n, ref_node);
    logic_node_free(n);
    return ret;
}

uint8_t lg_const_propagate(LogicNode* n, uint32_t* num_removed, uint16_t iteration) {
    if(n->tag == iteration) return 0;
    uint8_t const_val;
    if(n->type == LOGIC_BUFF) {
        if(n->inputs[0]->type == LOGIC_CONST) {
            lg_replace_with_const(n, n->inputs[0]->solver_inputs[0]);
            *num_removed = *num_removed + 1;
            return 0;
        }
        n->tag = iteration;
        return lg_const_propagate(n->inputs[0], num_removed, iteration);
    }
    if(n->type == LOGIC_NOT) {
        if(n->inputs[0]->type == LOGIC_CONST) {
            lg_replace_with_const(n, n->inputs[0]->solver_inputs[0] == 0);
            *num_removed = *num_removed + 1;
            return 0;
        }
        if(n->inputs[0]->type == LOGIC_NOT) {
            LogicNode* in1 = n->inputs[0];
            logic_node_remove_output(in1, n);
            logic_node_reroute_outputs(n, in1->inputs[0]);
            if(logic_node_count_outputs(in1) == 0) logic_node_free_recursive_up(in1);
            logic_node_free(n);
            *num_removed = *num_removed + 1;
            return 0;
        }
        n->tag = iteration;
        return lg_const_propagate(n->inputs[0], num_removed, iteration);
    }
    if(n->type == LOGIC_AND || n->type == LOGIC_OR || n->type == LOGIC_NAND || n->type == LOGIC_XOR) {
        uint8_t num = lg_check_num_const(n, &const_val);
        if(num == 2) {
            if(n->type == LOGIC_AND) lg_replace_with_const(n, n->inputs[0]->solver_inputs[0] && n->inputs[1]->solver_inputs[0]);
            else if(n->type == LOGIC_OR) lg_replace_with_const(n, n->inputs[0]->solver_inputs[0] || n->inputs[1]->solver_inputs[0]);
            else if(n->type == LOGIC_NAND) lg_replace_with_const(n, (n->inputs[0]->solver_inputs[0] && n->inputs[1]->solver_inputs[0]) == 0);
            else lg_replace_with_const(n, n->inputs[0]->solver_inputs[0] != n->inputs[1]->solver_inputs[0]);
            *num_removed = *num_removed + 1;
            return 0;
        }
        if(num == 1) {
            *num_removed = *num_removed + 1;
            if(n->type == LOGIC_AND) {
                if(const_val) return lg_replace_with_wire(n, 0);
                else lg_replace_with_const(n, 0);
            }else if(n->type == LOGIC_OR) {
                if(const_val) lg_replace_with_const(n, 1);
                else return lg_replace_with_wire(n, 0);
            }else if(n->type == LOGIC_NAND) {
                if(const_val) return lg_replace_with_wire(n, 1);
                else lg_replace_with_const(n, 1);
            }else {
                if(const_val) return lg_replace_with_wire(n, 1);
                else return lg_replace_with_wire(n, 0);
            }
            return 0;
        }else {
            if(n->inputs[0] == n->inputs[1]) {
                *num_removed = *num_removed + 1;
                if(n->type == LOGIC_XOR) {
                    LogicNode* l = n->inputs[0];
                    logic_node_remove_output(l, n);
                    if(logic_node_count_outputs(l) == 0) logic_node_free_recursive_up(l);
                    n->inputs[0] = NULL;
                    n->inputs[1] = NULL;
                    lg_replace_with_const(n, 0);
                    return 0;
                }else {
                    return lg_replace_with_wire(n, n->type == LOGIC_NAND);
                }
            }
        }
        n->tag = iteration;
        num = lg_const_propagate(n->inputs[0], num_removed, iteration);
        if(num) return num;
        return lg_const_propagate(n->inputs[1], num_removed, iteration);
    }
    if(n->type == LOGIC_MUX) {
        uint8_t num = lg_check_num_const(n, &const_val);
        uint8_t select_in = n->inputs[2]->solver_inputs[0] != 0;
        if(num == 3) {
            lg_replace_with_const(n, n->inputs[select_in]->solver_inputs[0]);
            *num_removed = *num_removed + 1;
            return 0;
        }
        if(n->inputs[2]->type == LOGIC_CONST) {
            LogicNode* to_wire = n->inputs[select_in];
            LogicNode* in1 = n->inputs[!select_in];
            LogicNode* in2 = n->inputs[2];
            logic_node_remove_output(in1, n);
            logic_node_remove_output(in2, n);
            logic_node_free_recursive_up(in1);
            logic_node_free_recursive_up(in2);
            logic_node_remove_output(to_wire, n);
            num = logic_node_reroute_outputs(n, to_wire);
            if(num) return num;
            logic_node_free(n);
            *num_removed = *num_removed + 1;
            return 0;
        }
        if(num == 2) {
            uint8_t first_in = n->inputs[0]->solver_inputs[0] != 0;
            uint8_t second_in = n->inputs[1]->solver_inputs[0] != 0;
            logic_node_free_recursive_up(n->inputs[0]);
            logic_node_free_recursive_up(n->inputs[1]);
            if(first_in == second_in) {
                *num_removed = *num_removed + 1;
                lg_replace_with_const(n, first_in);
                return 0;
            }
            LogicNode* to_wire = n->inputs[2];
            logic_node_remove_output(to_wire, n);
            if(first_in) {
                LogicNode* a = logic_node_new(LOGIC_NOT);
                logic_node_add_output(to_wire, a, 0);
                to_wire = a;
            }
            num = logic_node_reroute_outputs(n, to_wire);
            if(num) return num;
            logic_node_free(n);
            *num_removed = *num_removed + 1;
            return 0;
        }
        if(num == 1) {
            LogicNode* non_const_input = n->inputs[0];
            LogicNode* const_node = n->inputs[1];
            uint8_t invert_select = 1;
            if(non_const_input->type == LOGIC_CONST) {
                non_const_input = n->inputs[1];
                const_node = n->inputs[0];
                invert_select = 0;
            }
            uint8_t const_val = const_node->solver_inputs[0];
            LogicNode* select = n->inputs[2];
            logic_node_remove_output(select, n);
            logic_node_remove_output(non_const_input, n);
            logic_node_remove_output(const_node, n);
            logic_node_free_recursive_up(const_node);
            if(invert_select != const_val) {
                LogicNode* a = logic_node_new(LOGIC_NOT);
                logic_node_add_output(select, a, 0);
                select = a;
            }
            LogicNode* a = logic_node_new(const_val ? LOGIC_OR : LOGIC_AND);
            logic_node_add_output(non_const_input, a, 0);
            logic_node_add_output(select, a, 1);
            num = logic_node_reroute_outputs(n, a);
            if(num) return num;
            logic_node_free(n);
            *num_removed = *num_removed + 1;
            return 0;
        }
        if(n->inputs[0] == n->inputs[1]) {
            LogicNode* inp = n->inputs[0];
            LogicNode* to_free = n->inputs[2];
            logic_node_remove_output(inp, n);
            logic_node_remove_output(to_free, n);
            logic_node_free_recursive_up(to_free);
            num = logic_node_reroute_outputs(n, inp);
            if(num) return num;
            logic_node_free(n);
            *num_removed = *num_removed + 1;
            return 0;
        }
        n->tag = iteration;
        num = lg_const_propagate(n->inputs[0], num_removed, iteration);
        if(num) return num;
        num = lg_const_propagate(n->inputs[1], num_removed, iteration);
        if(num) return num;
        return lg_const_propagate(n->inputs[2], num_removed, iteration);
    }
    return 0;
}

uint8_t lg_convert_node_to_logic(Node* node, GroupedNode** res) {
    uint8_t ret_val = 0;
    uint8_t bits = 0;
    GroupedNode* lhs = NULL;
    GroupedNode* rhs = NULL;
    GroupedNode* mhs = NULL;
    LogicNode* l;
    switch(node->type) {
        default:
            LOG_ERROR("Unknown node type (%u) when converting to boolean logic. What?", node->type);
            break;
        case NODE_TYPE_LOGIC:
            //1:1 conversion
            ret_val = lg_convert_node_to_logic(node->children[0], &lhs);
            ret_val |= lg_convert_node_to_logic(node->children[1], &rhs);
            if(ret_val) goto converter_free_ret;
            bits = lhs->num_bits;
            if(rhs->num_bits > bits) bits = rhs->num_bits;
            *res = logic_new_grouped_node(NULL, bits);
            for(uint8_t i = 0; i < bits; i++) {
                LogicNode* lhs_node = NULL;
                LogicNode* rhs_node = NULL;
                if(i < lhs->num_bits) lhs_node = lhs->nodes[i];
                if(i < rhs->num_bits) rhs_node = rhs->nodes[i];
                if(lhs_node == NULL || rhs_node == NULL) {
                    uint8_t swapped = 0;
                    if(lhs_node == NULL) {
                        lhs_node = rhs_node;
                        rhs_node = NULL;
                        swapped = 1;
                    }
                    //Assume zero for the RHS and solve
                    switch(node->int_value) {
                        default:
                            LOG_ERROR("Unrecognized logic node logic type");
                            break;
                        case OP_AND:
                            //ANDing with zero always = zero
                            LogicNode* l = logic_node_new(LOGIC_CONST);
                            l->solver_inputs[i] = 0;
                            (*res)->nodes[i] = l;
                            break;
                        case OP_OR:
                        case OP_XOR:
                            //No change
                            (*res)->nodes[i] = lhs_node;
                            if(swapped) rhs->nodes[i] = NULL;
                            else lhs->nodes[i] = NULL;
                            break;
                    }
                    continue;
                }
                l = NULL;
                switch(node->int_value) {
                    default:
                        LOG_ERROR("Unrecognized logic node logic type");
                        break;
                    case OP_AND:
                        l = logic_node_new(LOGIC_AND);
                        break;
                    case OP_OR:
                        l = logic_node_new(LOGIC_OR);
                        break;
                    case OP_XOR:
                        l = logic_node_new(LOGIC_XOR);
                        break;
                }
                l->bit_no = i;
                ret_val = logic_node_add_output(lhs_node, l, 0);
                ret_val |= logic_node_add_output(rhs_node, l, 1);
                (*res)->nodes[i] = l;
                if(ret_val) break;
            }
            break;
        case NODE_TYPE_UNARY:
            if(node->int_value == OP_INVERT) {
                //1:1 conversion
                ret_val = lg_convert_node_to_logic(node->children[0], &lhs);
                if(ret_val) goto converter_free_ret;
                bits = lhs->num_bits;
                *res = logic_new_grouped_node(NULL, bits);
                for(uint8_t i = 0; i < bits; i++) {
                    LogicNode* lhs_node = lhs->nodes[i];
                    LogicNode* l = logic_node_new(LOGIC_NOT);
                    l->bit_no = i;
                    ret_val = logic_node_add_output(lhs_node, l, 0);
                    (*res)->nodes[i] = l;
                    if(ret_val) break;
                }
            }else if(node->int_value == OP_NOT) {
                //More complex
                ret_val = lg_convert_node_to_logic(node->children[0], &lhs);
                if(ret_val) goto converter_free_ret;
                bits = lhs->num_bits;
                *res = logic_new_grouped_node(NULL, 1);
                if(bits == 1) {
                    LogicNode* l = logic_node_new(LOGIC_NOT);
                    ret_val = logic_node_add_output(lhs->nodes[0], l, 0);
                    (*res)->nodes[0] = l;
                }else {
                    //OR everything
                    LogicNode* l;
                    ret_val = lg_gen_many_inputs_gate(lhs->nodes, bits, LOGIC_OR, 1, &l);
                    (*res)->nodes[0] = l;
                }
            }else {
                LOG_ERROR("Unrecognized unary node logic type");
                ret_val = 1;
                goto converter_free_ret;
            }
            break;
        case NODE_TYPE_COMPARISON:
            //More complex
            *res = logic_new_grouped_node(NULL, 1);
            ret_val = lg_convert_node_to_logic(node->children[0], &lhs);
            ret_val |= lg_convert_node_to_logic(node->children[1], &rhs);
            if(ret_val) goto converter_free_ret;
            uint8_t comp_bits = lhs->num_bits;
            if(rhs->num_bits > comp_bits) comp_bits = rhs->num_bits;
            switch(node->int_value) {
                default:
                    LOG_ERROR("Unrecognized comparison node logic type %lu", node->int_value);
                    ret_val = 1;
                    goto converter_free_ret;
                case OP_GT:
                case OP_LT:
                    LogicNode* l;
                    lg_gen_comparator(lhs->nodes, lhs->num_bits, rhs->nodes, rhs->num_bits, comp_bits, node->int_value == OP_GT ? &l : NULL, node->int_value == OP_LT ? &l : NULL, NULL);
                    (*res)->nodes[0] = l;
                    break;
                case OP_GTE:
                case OP_LTE:
                    LogicNode* cond;
                    LogicNode* eq;
                    lg_gen_comparator(lhs->nodes, lhs->num_bits, rhs->nodes, rhs->num_bits, comp_bits, node->int_value == OP_GTE ? &cond : NULL, node->int_value == OP_LTE ? &cond : NULL, &eq);
                    l = logic_node_new(LOGIC_OR);
                    logic_node_add_output(cond, l, 0);
                    logic_node_add_output(eq, l, 1);
                    (*res)->nodes[0] = l;
                    break;
                case OP_EQUALS:
                case OP_NOT_EQUALS:
                    LogicNode** new_arr = (LogicNode**)malloc_c(comp_bits * sizeof(LogicNode*));
                    if(!new_arr) {
                        ret_val = 1;
                        break;
                    }
                    for(uint8_t i = 0; i < comp_bits; i++) {
                        LogicNode* lhs_node = NULL;
                        LogicNode* rhs_node = NULL;
                        if(i < lhs->num_bits) lhs_node = lhs->nodes[i];
                        else lhs_node = logic_node_new(LOGIC_CONST);
                        if(i < rhs->num_bits) rhs_node = rhs->nodes[i];
                        else rhs_node = logic_node_new(LOGIC_CONST);
                        l = logic_node_new(LOGIC_XOR);
                        
                        ret_val |= logic_node_add_output(lhs_node, l, 0);
                        ret_val |= logic_node_add_output(rhs_node, l, 1);
                        new_arr[i] = l;
                    }
                    if(comp_bits == 1) {
                        if(node->int_value == OP_EQUALS) {
                            l = logic_node_new(LOGIC_NOT);
                            logic_node_add_output(new_arr[0], l, 0);
                        }
                    }else ret_val = lg_gen_many_inputs_gate(new_arr, comp_bits, LOGIC_OR, node->int_value == OP_EQUALS, &l);
                    (*res)->nodes[0] = l;
                    free_c(new_arr);
                    break;
            }
            break;
        case NODE_TYPE_ARITHMATIC:
            if(node->int_value != OP_MINUS && node->int_value != OP_PLUS) {
                LOG_ERROR("Unrecognized arithmatic node type %lu", node->int_value);
                ret_val = 1;
                goto converter_free_ret;
            }
            ret_val = lg_convert_node_to_logic(node->children[0], &lhs);
            ret_val |= lg_convert_node_to_logic(node->children[1], &rhs);
            if(ret_val) goto converter_free_ret;
            uint8_t has_carry = node->children[2] != NULL;
            if(has_carry) {
                ret_val = lg_convert_node_to_logic(node->children[2], &mhs);
                if(ret_val) goto converter_free_ret;
                if(mhs->num_bits != 1) {
                    LOG_ERROR("L%u: Carry in to addition/subtraction MUST be a one-bit signal", node->children[2]->file_line);
                    ret_val = 1;
                    goto converter_free_ret;
                }
            }
            bits = lhs->num_bits;
            if(rhs->num_bits > bits) bits = rhs->num_bits;
            *res = logic_new_grouped_node(NULL, bits);
            LogicNode** lhs_adder_ins = (LogicNode**)malloc_c(sizeof(LogicNode*) * bits);
            LogicNode** rhs_adder_ins = (LogicNode**)malloc_c(sizeof(LogicNode*) * bits);
            for(uint32_t i = 0; i < bits; i++) {
                if(i >= lhs->num_bits) lhs_adder_ins[i] = logic_node_new(LOGIC_CONST);
                else lhs_adder_ins[i] = lhs->nodes[i];
                if(i >= rhs->num_bits) rhs_adder_ins[i] = logic_node_new(LOGIC_CONST);
                else rhs_adder_ins[i] = rhs->nodes[i];
            }
            if(node->int_value == OP_MINUS) {
                for(uint32_t i = 0; i < bits; i++) {
                    l = logic_node_new(LOGIC_NOT);
                    logic_node_add_output(rhs_adder_ins[i], l, 0);
                    rhs_adder_ins[i] = l;
                }
            }
            LogicNode* carry_in;
            if(has_carry) {
                carry_in = mhs->nodes[0];
            }else {
                carry_in = logic_node_new(LOGIC_CONST);
                carry_in->solver_inputs[0] = node->int_value == OP_MINUS;
            }
            koggestone(lhs_adder_ins, rhs_adder_ins, (*res)->nodes, carry_in, bits);
            free_c(lhs_adder_ins);
            free_c(rhs_adder_ins);
            break;
        case NODE_TYPE_CONCAT:
            //1:1 conversion
            uint32_t num_entries = 0;
            Node* curr_node = node->children[0];
            while(curr_node) {
                num_entries++;
                curr_node = curr_node->next_node;
            }
            if(num_entries == 0) {
                LOG_ERROR("Unexpectedly empty concatenation expression");
                ret_val = 1;
                goto converter_free_ret;
            }
            GroupedNode** expressions = (GroupedNode**)malloc_c(num_entries * sizeof(GroupedNode*));
            memset_c((char *)expressions, 0, num_entries * sizeof(GroupedNode*));
            curr_node = node->children[0];
            uint32_t total_bits = 0;
            for(uint32_t i = 0; i < num_entries; i++) {
                uint32_t idx = num_entries - 1 - i;
                ret_val = lg_convert_node_to_logic(curr_node, expressions + idx);
                if(ret_val) {
                    LOG_ERROR("Something went wrong...");
                    free_c(expressions);
                    goto converter_free_ret;
                }
                if(expressions[idx] == NULL) {
                    LOG_ERROR("Something went wrong...");
                    free_c(expressions);
                    goto converter_free_ret;
                }
                total_bits += expressions[num_entries - 1 - i]->num_bits;
                curr_node = curr_node->next_node;
            }
            
            if(total_bits > 64) {
                ret_val = 1;
                LOG_ERROR("L%u: Concatenation exceeds maximum number of bits allowed (64)", node->file_line);
                for(uint32_t i = 0; i < num_entries; i++) if(expressions[i]) logic_free_grouped_node_completely(expressions[i]);
                free_c(expressions);
                goto converter_free_ret;
            }

            *res = logic_new_grouped_node(NULL, total_bits);
            uint8_t curr_idx = 0;
            curr_node = node->children[0];
            for(uint32_t i = 0; i < num_entries; i++) {
                for(uint32_t j = 0; j < expressions[i]->num_bits; j++) {
                    (*res)->nodes[curr_idx++] = expressions[i]->nodes[j];
                }
                free_c(expressions[i]->nodes);
                free_c(expressions[i]);
                curr_node = curr_node->next_node;
            }
            free_c(expressions);
            break;
        case NODE_TYPE_TRINARY:
            ret_val = lg_convert_node_to_logic(node->children[0], &lhs);
            ret_val |= lg_convert_node_to_logic(node->children[1], &mhs);
            ret_val |= lg_convert_node_to_logic(node->children[2], &rhs);
            if(ret_val) goto converter_free_ret;
            if(lhs->num_bits != 1) {
                LOG_ERROR("Conditional of trinary has more than one bit. What?");
                ret_val = 1;
                goto converter_free_ret;
            }
            bits = mhs->num_bits;
            if(rhs->num_bits > bits) bits = rhs->num_bits;
            *res = logic_new_grouped_node(NULL, bits);
            for(uint32_t i = 0; i < bits; i++) {
                LogicNode* mux_in_0;
                LogicNode* mux_in_1;
                if(i >= mhs->num_bits) mux_in_1 = logic_node_new(LOGIC_CONST);
                else mux_in_1 = mhs->nodes[i];
                if(i >= rhs->num_bits) mux_in_0 = logic_node_new(LOGIC_CONST);
                else mux_in_0 = rhs->nodes[i];
                l = logic_node_new(LOGIC_MUX);
                logic_node_add_output(lhs->nodes[0], l, 2);
                logic_node_add_output(mux_in_0, l, 0);
                logic_node_add_output(mux_in_1, l, 1);
                (*res)->nodes[i] = l;
            }
            break;
        case NODE_TYPE_CASE:
            ret_val = lg_convert_node_to_logic(node->children[1], &lhs); //Condition
            if(ret_val) goto converter_free_ret;
            uint8_t case_sel_bits = lhs->num_bits;
            ret_val = lg_convert_node_to_logic(node->children[0], &rhs); //Default case
            if(ret_val) goto converter_free_ret;
            Node* iter = node->children[0]->next_node;
            GroupedNode* iter2 = rhs;
            bits = 1;
            while(iter) {
                ret_val = lg_convert_node_to_logic(iter, &mhs);
                if(ret_val) goto converter_free_ret;
                if(mhs->num_bits > bits) bits = mhs->num_bits;
                mhs->tag = iter->case_idx;
                iter2->next_node = mhs;
                iter2 = mhs;
                iter = iter->next_node;
            }
            GroupedNode** condition_bits = (GroupedNode**)malloc_c(sizeof(GroupedNode*) * bits);
            for(uint8_t i = 0; i < bits; i++) {
                condition_bits[i] = logic_new_grouped_node(NULL, case_sel_bits);
                for(uint8_t j = 0; j < case_sel_bits; j++) {
                    //Buffer selectors
                    LogicNode* buff = logic_node_new(LOGIC_BUFF);
                    buff->bit_no = j;
                    logic_node_add_output(lhs->nodes[j], buff, 0);
                    condition_bits[i]->nodes[j] = buff;
                }
            }
            *res = logic_new_grouped_node(NULL, bits);
            for(uint8_t i = 0; i < bits; i++) {
                (*res)->nodes[i] = lg_mux_tree_step(condition_bits[i], rhs, 0, 0, case_sel_bits, i);
            }
            free_c(condition_bits);
            break;
        case NODE_TYPE_EXPRESSION:
            //Just pass
            ret_val = lg_convert_node_to_logic(node->children[0], res);
            goto converter_free_ret;
            break;
        case NODE_TYPE_IDENTIFIER:
            //Blackboxed during this pass
            bits = node->bits_end - node->bits_start + 1;
            if(node->bits_start == 255) {
                LOG_ERROR("L%u: Unresolved bit length on reference to \"%s\"", node->file_line, node->str_value);
                ret_val = 1;
                goto converter_free_ret;
            }
            *res = logic_new_grouped_node(node->str_value, bits);
            for(uint8_t i = 0; i < bits; i++) {
                LogicNode* l = logic_node_new(LOGIC_REFERENCE);
                l->bit_no = node->bits_start + i;
                l->printable_name = node->str_value;
                (*res)->nodes[i] = l;
            }
            break;
        case NODE_TYPE_INTEGER:
            //1:1 conversion
            bits = node->bits_start;
            *res = logic_new_grouped_node(NULL, bits);
            for(uint8_t i = 0; i < bits; i++) {
                LogicNode* l = logic_node_new(LOGIC_CONST);
                l->bit_no = i;
                l->solver_inputs[0] = (node->int_value >> i) & 1;
                (*res)->nodes[i] = l;
            }
            break;
    }
converter_free_ret:
    if(ret_val) {
        if(lhs) logic_free_grouped_node_completely(lhs);
        if(rhs) logic_free_grouped_node_completely(rhs);
        if(mhs) logic_free_grouped_node_completely(mhs);
    }else {
        if(lhs) logic_free_grouped_node(lhs);
        if(rhs) logic_free_grouped_node(rhs);
        if(mhs) logic_free_grouped_node(mhs);
    }
    return ret_val;
}

uint8_t lg_gen_many_inputs_gate(LogicNode** inputs, uint32_t num_inputs, enum LogicType type, uint8_t invert, LogicNode** output) {
    uint8_t temp_bits = num_inputs >> 1;

    uint8_t odd = 0;
    if((num_inputs & 1) != 0) odd = 1;
    LogicNode** temp_arr = NULL;
    while(temp_bits) {
        LogicNode** new_arr = (LogicNode**)malloc_c(temp_bits * sizeof(LogicNode*));
        for(uint8_t i = 0; i < temp_bits; i++) {
            LogicNode* n = logic_node_new(type);
            if(temp_arr) {
                logic_node_add_output(temp_arr[i * 2], n, 0);
                logic_node_add_output(temp_arr[i * 2 + 1], n, 1);
            }else {
                uint8_t ret = logic_node_add_output(inputs[i * 2], n, 0);
                ret |= logic_node_add_output(inputs[i * 2 + 1], n, 1);
                //This is literally the only place where anything can go wrong adding outputs
                //The rest of the gates generated in this only output into one input
                if(ret) {
                    for(uint8_t j = 0; j < i; j++) logic_node_free_recursive_down(new_arr[i]);
                    logic_node_free_recursive_down(n);
                    free_c(new_arr);
                    return 1;
                }
            }
            new_arr[i] = n;

            if(odd && i == temp_bits - 1) {
                n = logic_node_new(type);
                logic_node_add_output(new_arr[i], n, 1);
                if(temp_arr) logic_node_add_output(temp_arr[i * 2 + 2], n, 0);
                else {
                    uint8_t ret = logic_node_add_output(inputs[i * 2 + 2], n, 0);
                    if(ret) {
                        logic_node_free(n);
                        for(uint8_t j = 0; j <= i; j++) logic_node_free_recursive_down(new_arr[i]);
                        free_c(new_arr);
                        return 1;
                    }
                }
                new_arr[i] = n;
            }
        }
        if(temp_arr) free_c(temp_arr);
        temp_arr = new_arr;
        odd = (temp_bits & 1) != 0;
        temp_bits >>= 1;
    }
    if(invert) {
        //Then invert
        LogicNode* l = logic_node_new(LOGIC_NOT);
        logic_node_add_output(temp_arr[0], l, 0);
        *output = l;
    }else *output = temp_arr[0];
    free_c(temp_arr);
    return 0;
}

void lg_gen_comparator_cell(LogicNode* j, LogicNode* k, LogicNode* eq_carry, LogicNode** j_lt_k, LogicNode** j_gt_k, LogicNode** j_eq_k) {
    LogicNode *j_lt_k_i, *j_gt_k_i, *j_eq_k_i;

    if(!j) j = logic_node_new(LOGIC_CONST);
    if(!k) k = logic_node_new(LOGIC_CONST);
    if(j_eq_k || j_lt_k) {
        LogicNode* not_j = logic_node_new(LOGIC_NOT);
        logic_node_add_output(j, not_j, 0);
        j_lt_k_i = logic_node_new(LOGIC_AND);
        logic_node_add_output(not_j, j_lt_k_i, 0);
        logic_node_add_output(k, j_lt_k_i, 1);
        if(eq_carry) {
            LogicNode* anded_j_lt_k = logic_node_new(LOGIC_AND);
            logic_node_add_output(j_lt_k_i, anded_j_lt_k, 0);
            logic_node_add_output(eq_carry, anded_j_lt_k, 1);
            j_lt_k_i = anded_j_lt_k;
        }
    }

    if(j_eq_k || j_gt_k) {
        LogicNode* not_k = logic_node_new(LOGIC_NOT);
        logic_node_add_output(k, not_k, 0);
        j_gt_k_i = logic_node_new(LOGIC_AND);
        logic_node_add_output(not_k, j_gt_k_i, 0);
        logic_node_add_output(j, j_gt_k_i, 1);
        if(eq_carry) {
            LogicNode* anded_j_gt_k = logic_node_new(LOGIC_AND);
            logic_node_add_output(j_gt_k_i, anded_j_gt_k, 0);
            logic_node_add_output(eq_carry, anded_j_gt_k, 1);
            j_gt_k_i = anded_j_gt_k;
        }
    }

    if(j_eq_k) {
        LogicNode* j_ne_k = logic_node_new(LOGIC_XOR);
        logic_node_add_output(j_lt_k_i, j_ne_k, 0);
        logic_node_add_output(j_gt_k_i, j_ne_k, 1);
        j_eq_k_i = logic_node_new(LOGIC_NOT);
        logic_node_add_output(j_ne_k, j_eq_k_i, 0);
        if(eq_carry) {
            LogicNode* anded_j_eq_k = logic_node_new(LOGIC_AND);
            logic_node_add_output(j_eq_k_i, anded_j_eq_k, 0);
            logic_node_add_output(eq_carry, anded_j_eq_k, 1);
            j_eq_k_i = anded_j_eq_k;
        }
    }

    if(j_eq_k) *j_eq_k = j_eq_k_i;
    if(j_lt_k) *j_lt_k = j_lt_k_i;
    if(j_gt_k) *j_gt_k = j_gt_k_i;
}

void lg_gen_comparator(LogicNode** a, uint8_t a_len, LogicNode** b, uint8_t b_len, uint8_t num_bits, LogicNode** gt, LogicNode** lt, LogicNode** eq) {
    if(num_bits == 1) {
        lg_gen_comparator_cell(a[0], b[0], NULL, lt, gt, eq);
        return;
    }
    LogicNode* eq_carry = NULL;
    LogicNode** or_inputs = (LogicNode**)malloc_c(sizeof(LogicNode*) * num_bits);
    for(uint8_t i = 0; i < num_bits; i++) {
        LogicNode* eq_out;
        uint8_t idx_a = num_bits - i - 1;
        lg_gen_comparator_cell(idx_a >= a_len ? NULL : a[idx_a], idx_a >= b_len ? NULL : b[idx_a], eq_carry, lt != NULL ? or_inputs + i : NULL, gt != NULL ? or_inputs + i : NULL, &eq_out);
        eq_carry = eq_out;
    }
    LogicNode* final_out = NULL;
    lg_gen_many_inputs_gate(or_inputs, num_bits, LOGIC_OR, 0, &final_out);
    if(gt) *gt = final_out;
    if(lt) *lt = final_out;
    if(eq) *eq = eq_carry;
    free_c(or_inputs);
}

LogicNode* lg_mux_tree_step(GroupedNode* select_lines, GroupedNode* values, uint64_t curr_value, uint8_t curr_bit, uint8_t total_bits, uint8_t which_bit) {
    if(curr_bit == total_bits) {
        GroupedNode* selected_case = values;
        values = values->next_node; //Default Case
        while(values) {
            if(values->tag == curr_value) {
                selected_case = values;
                break;
            }
            values = values->next_node;
        }
        if(which_bit >= selected_case->num_bits) return logic_node_new(LOGIC_CONST);
        return selected_case->nodes[which_bit];
    }
    LogicNode* mux = logic_node_new(LOGIC_MUX);
    logic_node_add_output(lg_mux_tree_step(select_lines, values, curr_value, curr_bit + 1, total_bits, which_bit), mux, 0);
    logic_node_add_output(lg_mux_tree_step(select_lines, values, curr_value | (1UL << curr_bit), curr_bit + 1, total_bits, which_bit), mux, 1);
    logic_node_add_output(select_lines->nodes[curr_bit], mux, 2);
    return mux;
}
