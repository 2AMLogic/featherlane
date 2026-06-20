#ifndef NODE_H_
#define NODE_H_

#define OP_PLUS 1
#define OP_MINUS 2
#define OP_MUL 3
#define OP_DIV 4
#define OP_AND 5
#define OP_OR 6
#define OP_XOR 7
#define OP_ANDAND 8
#define OP_OROR 9
#define OP_NOT 10
#define OP_EQUALS 11
#define OP_NOT_EQUALS 12
#define OP_INVERT 13
#define OP_GT 14
#define OP_LT 15
#define OP_GTE 16
#define OP_LTE 17

typedef struct Node {
	enum NodeType {
		NODE_TYPE_NONE = 0, //0
		NODE_TYPE_INTEGER, //1
		NODE_TYPE_LOGIC, //2
		NODE_TYPE_ARITHMATIC, //3
		NODE_TYPE_COMPARISON, //4
		NODE_TYPE_UNARY, //5
		NODE_TYPE_CONCAT, //6
		NODE_TYPE_INPUT, //7
		NODE_TYPE_OUTPUT, //8
		NODE_TYPE_REG, //9
		NODE_TYPE_WIRE, //10
		NODE_TYPE_EXPRESSION, //11
		NODE_TYPE_IDENTIFIER, //12
		NODE_TYPE_IF, //13
		NODE_TYPE_ENDIF, //14
		NODE_TYPE_ASSIGN, //15
		NODE_TYPE_CASE, //16
		NODE_TYPE_TRINARY //17
	} type;
	uint64_t int_value;
	uint64_t case_idx;
	char* str_value;
	struct Node* children[4];
	struct Node* next_node;
	struct Node* prev_node;
	uint32_t file_line; //TODO
	uint8_t bits_start;
	uint8_t bits_end;
} Node;

Node* node_new(enum NodeType type);
void node_free_recursive(Node* n);
void node_free_list(Node* n);
void node_debug_print(Node* n);

#endif
