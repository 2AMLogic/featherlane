#include <stdint.h>

#include "logger.h"
#include "dynmem.h"
#include "node.h"
#include "utils.h"

Node* node_new(enum NodeType type) {
	Node* new_node = (Node *)malloc_c(sizeof(Node));
	memset_c((char *)new_node, 0, sizeof(Node));
	new_node->type = type;
	new_node->next_node = 0;
	new_node->prev_node = 0;
	new_node->bits_start = 0xFF;
	return new_node;
}

void node_free_recursive(Node* n) {
	if(n->type == NODE_TYPE_CONCAT) {
		node_free_list(n->children[0]);
		n->children[0] = 0;
	}
	for(uint8_t i = 0; i < 4; i++) {
		if(n->children[i]) node_free_recursive(n->children[i]);
	}
	if(n->str_value) free_c(n->str_value);
	free_c(n);
}

void node_free_list(Node* n) {
	Node* curr_node = n;
	while(curr_node) {
		Node* temp = curr_node->next_node;
		node_free_recursive(curr_node);
		curr_node = temp;
	}
}

void node_debug_print(Node* n) {
	if(n->type == 0) {
		printf("NULL");
		return;
	}
	if(n->type == NODE_TYPE_CASE) {
		printf("CASE ");
		node_debug_print(n->children[1]);
		printf("\r\nDEFAULT ");
		Node* c = n->children[0];
		node_debug_print(c);
		while(1) {
			c = c->next_node;
			if(c == NULL) break;
			printf("\r\n%lu ", c->case_idx);
			node_debug_print(c);
		}
		return;
	}
	if(n->type == NODE_TYPE_EXPRESSION) {
		printf("EXPR ");
		node_debug_print(n->children[0]);
		return;
	}
	if(n->type == NODE_TYPE_IF) {
		printf("IF ");
	}
	if(n->type == NODE_TYPE_TRINARY) {
		printf("?");
	}
	if(n->type == NODE_TYPE_ASSIGN) {
		if(n->bits_start != 0xFF) {
			printf("ASSING \"%s\" [%u:%u] <= ", n->str_value, n->bits_end, n->bits_start);
		}else printf("ASSIGN \"%s\" <= ", n->str_value);
	}
	if(n->type == NODE_TYPE_ENDIF) {
		if(n->int_value == 1) printf("ELSE");
		else if(n->int_value == 2) printf("ELSEIF");
		else printf("END");
		return;
	}
	if(n->type == NODE_TYPE_CONCAT) {
		printf("CONCAT {");
		Node* curr_node = n->children[0];
		while(curr_node) {
			node_debug_print(curr_node);
			curr_node = curr_node->next_node;
			if(curr_node) printf(", ");
		}
		printf("}");
		return;
	}
	if(n->type == NODE_TYPE_IDENTIFIER) {
		printf("\"%s\"", n->str_value);
		if(n->bits_start != 0xFF) {
			printf(" [%u:%u]", n->bits_end, n->bits_start);
		}
	}else if(n->type == NODE_TYPE_INTEGER) {
		printf("%ud%lu", n->bits_start, n->int_value);
	}else if(n->type == NODE_TYPE_INPUT || n->type == NODE_TYPE_OUTPUT || n->type == NODE_TYPE_REG || n->type == NODE_TYPE_WIRE) {
		switch(n->type) {
			case NODE_TYPE_INPUT:
				printf("INPUT ");
				break;
			case NODE_TYPE_OUTPUT:
				printf("OUTPUT ");
				break;
			case NODE_TYPE_REG:
				printf("REG ");
				break;
			case NODE_TYPE_WIRE:
				printf("WIRE ");
				break;
			default:
				break;
		}
		printf("\"%s\" [%u]", n->str_value, n->bits_start);
		if(n->type == NODE_TYPE_OUTPUT || n->type == NODE_TYPE_WIRE) printf(" = ");
	}else if(n->type == NODE_TYPE_ARITHMATIC || n->type == NODE_TYPE_COMPARISON || n->type == NODE_TYPE_LOGIC || n->type == NODE_TYPE_UNARY) {
		switch(n->int_value) {
			case OP_PLUS:
				printf("+");
				break;
			case OP_MINUS:
				printf("-");
				break;
			case OP_MUL:
				printf("*");
				break;
			case OP_DIV:
				printf("/");
				break;
			case OP_AND:
				printf("&");
				break;
			case OP_OR:
				printf("|");
				break;
			case OP_XOR:
				printf("^");
				break;
			case OP_ANDAND:
				printf("&&");
				break;
			case OP_OROR:
				printf("||");
				break;
			case OP_NOT:
				printf("!");
				break;
			case OP_EQUALS:
				printf("==");
				break;
			case OP_NOT_EQUALS:
				printf("!=");
				break;
			case OP_INVERT:
				printf("~");
				break;
			case OP_GT:
				printf(">");
				break;
			case OP_LT:
				printf("<");
				break;
			case OP_GTE:
				printf(">=");
				break;
			case OP_LTE:
				printf("<=");
				break;
			default:
				printf("Ü");
				break;
		}
	}
	uint8_t i;
	for(i = 0; i < 4; i++) {
		if(!n->children[i]) break;
		if(i == 0) printf("<");
		else printf("|");
		node_debug_print(n->children[i]);
	}
	if(i) printf(">");
}
