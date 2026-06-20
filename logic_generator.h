#ifndef LOGIC_GENERATOR_H_
#define LOGIC_GENERATOR_H_

#define MAX_NESTING_LEVEL 16

typedef struct LogicGenRet {
    LogicNode* input_nodes;
    LogicNode* output_nodes;
    LogicNode* wire_nodes;
    LogicNode* reg_output_nodes;
    GroupedNode* signals_list;
    GroupedNode* reg_signals_list;
    uint32_t num_outputs;
    uint32_t num_inputs;
    uint32_t num_wires;
    uint32_t num_regs;
    IntHashMap l_bits_map;
    IntHashMap l_regs_map;
} LogicGenRet;

uint8_t lg_remove_dangling_nodes(LogicNode* l);
uint8_t logic_node_from_ast(Node* comb_nodes, Node* seq_nodes, LogicGenRet** conv_res);
uint8_t lg_nand_transform(GroupedNode* signal_list, uint8_t is_reg);
void lg_free_ret(LogicGenRet* ret);

#endif
