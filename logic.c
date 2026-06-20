#include <stdint.h>

#include "logger.h"
#include "dynmem.h"
#include "logic.h"
#include "utils.h"
#include "hash_map.h"

LogicNode* logic_node_new(enum LogicType type) {
	LogicNode* new_node = (LogicNode *)malloc_c(sizeof(LogicNode));
	memset_c((char *)new_node, 0, sizeof(LogicNode));
	new_node->type = type;
	return new_node;
}

void logic_node_free(LogicNode* n) {
	NodeList* iter = n->outputs.next_node;
	while(iter) {
		NodeList* temp = iter;
		iter = iter->next_node;
		free_c(temp);
	}
	free_c(n);
}

void logic_node_free_recursive_down(LogicNode* n) {
	NodeList* iter = n->outputs.next_node;
	while(iter) {
		logic_node_free_recursive_down(iter->node);
		iter = iter->next_node;
	}
	logic_node_free(n);
}

void logic_node_free_recursive_up(LogicNode* n) {
	if(logic_node_count_outputs(n) != 0) return;
	for(uint8_t i = 0; i < 3; i++) {
		LogicNode* in = n->inputs[i];
		if(in) {
			logic_node_remove_output(in, n);
			logic_node_free_recursive_up(in);
		}
	}
	logic_node_free(n);
}

void logic_node_wavedrom_string_recurse(LogicNode* n) {
	if(n->type == LOGIC_INPUT || n->type == LOGIC_REFERENCE) {
		printf("\"%s[%u]\"", n->printable_name, n->bit_no);
		return;
	}
	if(n->type == LOGIC_BUFF) {
		logic_node_wavedrom_string_recurse(n->inputs[0]);
		return;
	}
	if(n->type == LOGIC_CONST) {
		if(n->solver_inputs[0]) printf("\"1\"");
		else printf("\"0\"");
		return;
	}
	printf("[\"");
	switch(n->type) {
		case LOGIC_OR:
			printf("|\"");
			break;
		case LOGIC_AND:
			printf("&\"");
			break;
		case LOGIC_NAND:
			printf("~&\"");
			break;
		case LOGIC_XOR:
			printf("^\"");
			break;
		case LOGIC_NOT:
			printf("~\", ");
			logic_node_wavedrom_string_recurse(n->inputs[0]);
			printf("]");
			return;
		case LOGIC_MUX:
			printf("mux\"");
			printf(",\r\n");
			logic_node_wavedrom_string_recurse(n->inputs[0]);
			printf(",\r\n");
			logic_node_wavedrom_string_recurse(n->inputs[1]);
			printf(",\r\n");
			logic_node_wavedrom_string_recurse(n->inputs[2]);
			printf("\r\n]");
			return;
		default:
			break;
	}
	printf(",\r\n");
	logic_node_wavedrom_string_recurse(n->inputs[0]);
	printf(",\r\n");
	logic_node_wavedrom_string_recurse(n->inputs[1]);
	printf("\r\n]");
}

void logic_node_print_wavedrom_string(LogicNode* n) {
	printf("{ assign: [ [\"");
	if(n->type == LOGIC_OUTPUT || n->type == LOGIC_WIRE) {
		printf("%s\",\r\n", n->printable_name);
		logic_node_wavedrom_string_recurse(n->inputs[0]);
	}else {
		printf("z\",\r\n");
		logic_node_wavedrom_string_recurse(n);
	}
	printf("] ] }\r\n");
}

NodeList* logic_outputs_tail(LogicNode* n) {
	NodeList* iter = n->outputs.next_node;
	if(iter == NULL) return &(n->outputs);
	while(iter->next_node) iter = iter->next_node;
	return iter;
}

uint8_t logic_node_add_output(LogicNode* n, LogicNode* output, uint8_t input_no) {
	NodeList* tail = logic_outputs_tail(n);
	tail->next_node = (NodeList*)malloc_c(sizeof(NodeList));
	tail->next_node->prev_node = tail;
	tail = tail->next_node;
	tail->next_node = NULL;
	tail->node = output;
	output->inputs[input_no] = n;
	return 0;
}

uint8_t logic_node_remove_output(LogicNode* n, LogicNode* output) {
	uint8_t ret_val = 1;
	NodeList* iter = n->outputs.next_node;
	while(iter) {
		if(iter->node == output) {
			iter->prev_node->next_node = iter->next_node;
			if(iter->next_node) iter->next_node->prev_node = iter->prev_node;
			NodeList* temp = iter;
			iter = iter->prev_node;
			free_c(temp);
			ret_val = 0;
		}
		iter = iter->next_node;
	}
	
	for(uint8_t i = 0; i < 3; i++) {
		if(output->inputs[i] == n) output->inputs[i] = NULL;
	}
	if(ret_val) LOG_WARNING("Output not found when trying to remove output");
	return ret_val;
}

uint32_t logic_node_count_outputs(LogicNode* n) {
	uint32_t count = 0;
	NodeList* iter = n->outputs.next_node;
	while(iter) {
		count++;
		iter = iter->next_node;
	}
	return count;
}

uint8_t logic_node_reroute_outputs(LogicNode* n, LogicNode* ref_node) {
	NodeList* iter = n->outputs.next_node;
    while(iter) {
        LogicNode* out = iter->node;
        uint8_t ret = 0;
        uint8_t check = 1;
        if(out->inputs[0] == n) {
            ret |= logic_node_add_output(ref_node, out, 0);
            check = 0;
        } 
        if(out->inputs[1] == n){
            ret |= logic_node_add_output(ref_node, out, 1);
            check = 0;
        }
        if(out->inputs[2] == n) {
            ret |= logic_node_add_output(ref_node, out, 2);
            check = 0;
        }
		if(ret) return 1;
		NodeList* temp = iter;
		iter = iter->next_node;
		n->outputs.next_node = iter;
		free_c(temp);
		if(check) return 1;
    }
    n->outputs.next_node = NULL;
    return 0;
}

void logic_free_grouped_node(GroupedNode* gn) {
    for(uint8_t i = 0; i < gn->num_bits; i++) if(gn->nodes[i]) {
        //Check if the node has any references
        LogicNode* l = gn->nodes[i];
        if(l->outputs.next_node == NULL) {
            if(l->inputs[0]) logic_node_remove_output(l->inputs[0], l);
            if(l->inputs[1]) logic_node_remove_output(l->inputs[1], l);
            logic_node_free(l);
        }
    }
    free_c(gn->nodes);
    free_c(gn);
}

void logic_free_grouped_node_completely(GroupedNode* gn) {
    for(uint8_t i = 0; i < gn->num_bits; i++) if(gn->nodes[i]) {
        logic_node_free_recursive_up(gn->nodes[i]);
    }
    free_c(gn->nodes);
    free_c(gn);
}

GroupedNode* logic_new_grouped_node(char* name, uint8_t num_bits) {
    GroupedNode* res = (GroupedNode*)malloc_c(sizeof(GroupedNode));
    memset_c((char *)res, 0, sizeof(GroupedNode));
    res->num_bits = num_bits;
    res->signal_name = name;
    res->nodes = (LogicNode**)malloc_c(sizeof(LogicNode*) * num_bits);
    memset_c((char *)res->nodes, 0, sizeof(LogicNode*) * num_bits);
    return res;
}
