#ifndef LOGIC_H_
#define LOGIC_H_

typedef struct NodeList {
	struct LogicNode* node;
	struct NodeList* next_node;
	struct NodeList* prev_node;
} NodeList;

typedef struct LogicNode {
	enum LogicType {
		LOGIC_UNDEF = 0, //0
		LOGIC_OR, //1
		LOGIC_AND, //2
		LOGIC_NAND, //3
		LOGIC_XOR, //4
		LOGIC_NOT, //5
		LOGIC_INPUT, //6
		LOGIC_OUTPUT, //7
		LOGIC_CONST, //8
		LOGIC_REFERENCE, //9
		LOGIC_WIRE, //10
		LOGIC_MUX, //11
		LOGIC_BUFF //12
	} type;
	struct CellMapping* mapping;
	struct LogicNode* inputs[3];
	struct NodeList outputs;
	uint8_t solver_inputs[3];
	uint8_t solver_output;
	char* printable_name;
	uint8_t bit_no;
	uint8_t total_bits;
	uint16_t tag;
} LogicNode;

typedef struct GroupedNode {
	uint64_t tag;
    uint8_t num_bits;
    uint8_t is_reg;
    uint8_t is_input;
    char* signal_name;
    struct LogicNode** nodes;
    struct GroupedNode* next_node;
    struct GroupedNode* prev_node;
} GroupedNode;

LogicNode* logic_node_new(enum LogicType type);
void logic_node_free(LogicNode* n);
void logic_node_free_recursive_down(LogicNode* n);
void logic_node_free_recursive_up(LogicNode* n);
void logic_node_print_wavedrom_string(LogicNode* n);
uint8_t logic_node_add_output(LogicNode* n, LogicNode* output, uint8_t input_no);
uint8_t logic_node_remove_output(LogicNode* n, LogicNode* output);
uint32_t logic_node_count_outputs(LogicNode* n);
void logic_free_grouped_node(GroupedNode* gn);
void logic_free_grouped_node_completely(GroupedNode* gn);
GroupedNode* logic_new_grouped_node(char* name, uint8_t num_bits);
uint8_t logic_node_reroute_outputs(LogicNode* n, LogicNode* ref_node);

#endif
