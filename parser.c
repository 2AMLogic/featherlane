#include <stdint.h>

#include <stdlib.h> //Remove me

#include "node.h"
#include "logger.h"
#include "stdbridge.h"
#include "parser.h"
#include "utils.h"
#include "dynmem.h"
#include "number_parser.h"
#include "hash_map.h"

const uint16_t operator_precedences[12][5] = {
	{OP_NOT, OP_INVERT, 0, 0, 0},
	{OP_MUL, OP_DIV, 0, 0, 0},
	{OP_PLUS, OP_MINUS, 0, 0, 0},
	{OP_GT, OP_LT, OP_GTE, OP_LTE, 0},
	{OP_EQUALS, OP_NOT_EQUALS, 0, 0, 0},
	{OP_AND, 0, 0, 0, 0},
	{OP_XOR, 0, 0, 0, 0},
	{OP_OR, 0, 0, 0, 0},
	{OP_ANDAND, 0, 0, 0, 0},
	{OP_OROR, 0, 0, 0, 0},
	{255, 255, 255, 255, 255}
};

ftype t_infp;
IntHashMap t_param_map;
IntHashMap t_ref_map;

const char* delimiters = ";:,+-*/&|^!{}[]()~\n \t=<>";
const char* expression_delimeters = ",}]);:";
const char line_end = ';';
const char* begin_str = "begin";
const char* end_str = "end";
const char* if_str = "if";
const char* else_str = "else";
const char* input_def_str = "input";
const char* output_def_str = "output";
const char* wire_def_str = "wire";
const char* reg_def_str = "reg";
const char* clocked_str = "clocked";
const char* param_str = "param";
const char* case_str = "case";
const char* endcase_str = "endcase";
const char* default_str = "default";

char t_buffer[512];
uint16_t t_bpos;
char t_next_char() {
	if(t_bpos < 512) return t_buffer[t_bpos++];
	t_bpos = 0;
	memset_c(t_buffer, 0, 512);
	b_fread((uint8_t *)t_buffer, 512, &t_infp);
	return t_buffer[t_bpos++];
}

inline Token* next_token_f(Token* curr_token) {
	Token* temp = curr_token->next_token;
	free_c(curr_token);
	return temp;
}

char* copy_token_str(Token* t) {
	char* new_str = (char *)malloc_c((t->value_size + 1) * sizeof(char));
	memcpy_c(new_str, t->value, t->value_size + 1);
	return new_str;
}

uint8_t is_token_char(Token* t, const char c) {
	if(t == NULL) return 0;
	return t->value_size == 1 && t->value[0] == c;
}

uint8_t is_delimiting_token(Token* t) {
	if(t->value_size != 1) return 0;
	const char* temp = expression_delimeters;
	while(*temp) {
		if(t->value[0] == temp[0]) return 1;
		temp++;
	}
	return 0;
}

Token* parse_expression(Token* last_token, Node** result, uint8_t* err_ret);

Token* parse_reg_size(Token* last_token, uint8_t* res, uint8_t* err_ret, uint8_t allow_colon) {
	*res = 0;
	last_token = next_token_f(last_token);
	uint32_t beg_line = last_token->file_line;
	Node* result;
	last_token = parse_expression(last_token, &result, err_ret);
	if(*err_ret != NO_ERROR) return last_token;
	if(result->type != NODE_TYPE_INTEGER) {
		LOG_ERROR("L%u: Expression does not resolve to a constant", beg_line);
		node_free_recursive(result);
		*err_ret = SYNTAX_ERROR;
		return last_token;
	}
	if(last_token->value_size != 1 || last_token->value[0] != ']') {
		if(!allow_colon || !is_token_char(last_token, ':')) {
			print_expect_error_msg(last_token->file_line, allow_colon ? "]/:" : "]", last_token->value);
			node_free_recursive(result);
			*err_ret = SYNTAX_ERROR;
			return last_token;
		}
	}
	if(result->int_value > 64) {
		LOG_ERROR("L%u: Registers with more than 64 bits are not supported", beg_line);
		node_free_recursive(result);
		*err_ret = SYNTAX_ERROR;
		return last_token;
	}
	*res = result->int_value;
	node_free_recursive(result);
	return last_token;
}

void t_try_parse_identifier(Token** tlist, Node** output, uint8_t* err_ret) {
	Token* last_token = *tlist;
	Token* peek = last_token->next_token;
	Node* res = node_new(NODE_TYPE_IDENTIFIER);
	res->file_line = last_token->file_line;
	*err_ret = NO_ERROR;
	
	if(map_contains(&t_param_map, last_token->value, &res->int_value)) {
		res->type = NODE_TYPE_INTEGER;
		res->bits_start = bits_required(res->int_value);
	}else {
		res->str_value = copy_token_str(last_token);
		if(is_token_char(peek, '[')) {
			last_token = next_token_f(last_token);
			uint8_t temp;
			last_token = parse_reg_size(last_token, &temp, err_ret, 1);
			res->bits_end = res->bits_start = temp;
			if(*err_ret != NO_ERROR) goto try_parse_bad_ret;
			if(!is_token_char(last_token, ']')) {
				if(!is_token_char(last_token, ':')) {
					print_expect_error_msg(last_token->file_line, ":", last_token->value);
					*err_ret = SYNTAX_ERROR;
					goto try_parse_bad_ret;
				}
				last_token = parse_reg_size(last_token, &temp, err_ret, 0);
				res->bits_start = temp;
				if(*err_ret != NO_ERROR) goto try_parse_bad_ret;
			}
		}
	}
	*output = res;
	*tlist = last_token;
	return;
try_parse_bad_ret:
	*tlist = last_token;
	free_c(res);
	return;
}

Token* parse_expression(Token* last_token, Node** result, uint8_t* err_ret) {
	*err_ret = NO_ERROR;
	if(is_delimiting_token(last_token)) {
		LOG_ERROR("L%u: Expected expression, found.... nothing.", last_token->file_line);
		*err_ret = EMPTY_EXPRESSION;
		return last_token;
	}
	
	Node* node_list = node_new(NODE_TYPE_EXPRESSION);
	Node* curr_node = node_list;
	uint8_t was_op = 1;
	uint8_t defer_trinary = 0;
	goto parse_expression_loop_enter;
	while(1) {
		last_token = next_token_f(last_token);
parse_expression_loop_enter:
		if(is_delimiting_token(last_token)) break;
		Token* peek = last_token->next_token;
		if(!peek) {
			LOG_ERROR("L%u: Unexpected end of file", last_token->file_line);
			*err_ret = SYNTAX_ERROR;
			goto free_tlist_return;
		}
		
		if(last_token->value_size == 1) {
			char c = last_token->value[0];
			if((c == '(' || c == '{') && !was_op) {
				LOG_ERROR("L%u: Expected Identifier, got start of expression", last_token->file_line);
				*err_ret = SYNTAX_ERROR;
				goto free_tlist_return;
			}
			if(c == '(') {
				was_op = 0;
				Node* p_result;
				last_token = next_token_f(last_token);
				last_token = parse_expression(last_token, &p_result, err_ret);
				if(*err_ret != NO_ERROR) {
					goto free_tlist_return;
				}
				if(!is_token_char(last_token, ')')) {
					print_expect_error_msg(last_token->file_line, ")", last_token->value);
					*err_ret = SYNTAX_ERROR;
					goto free_tlist_return;
				}
				curr_node->next_node = p_result;
				p_result->prev_node = curr_node;
				curr_node = p_result;
				continue;
			}
			if(c == '{') {
				was_op = 0;
				Node* concat_result = node_new(NODE_TYPE_CONCAT);
				concat_result->file_line = last_token->file_line;
				Node* curr_concat_node = concat_result;
				uint8_t first = 1;
				uint32_t total_bits = 0;
				uint32_t start_line = last_token->file_line;
				while(1) {
					Node* p_result;
					last_token = next_token_f(last_token);
					last_token = parse_expression(last_token, &p_result, err_ret);
					if(*err_ret != NO_ERROR) {
						node_free_recursive(concat_result);
						goto free_tlist_return;
					}
					if(!is_token_char(last_token, ',') && !is_token_char(last_token, '}')) {
						print_expect_error_msg(last_token->file_line, ",", last_token->value);
						node_free_recursive(concat_result);
						*err_ret = SYNTAX_ERROR;
						goto free_tlist_return;
					}
					if(first) {
						curr_concat_node->children[0] = p_result;
						curr_concat_node = p_result;
						first = 0;
					}else {
						curr_concat_node->next_node = p_result;
						p_result->prev_node = curr_concat_node;
						curr_concat_node = p_result;
					}
					if(p_result->bits_start != 255) total_bits += p_result->bits_start;
					if(total_bits >= 64) {
						LOG_ERROR("L%u: Concatenation exceeds maximum number of bits allowed (64)", start_line);
						node_free_recursive(concat_result);
						*err_ret = SYNTAX_ERROR;
						goto free_tlist_return;
					}
					if(is_token_char(last_token, '}')) break;
				}
				curr_node->next_node = concat_result;
				concat_result->prev_node = curr_node;
				curr_node = concat_result;
				continue;
			}
			if(c == '?') {
				defer_trinary = 1;
				break;
			}
		}
		
		if(last_token->value_size == 1) {
			//Decode operator
			int op_type = 0;
			Node* operator_node = node_new(NODE_TYPE_INTEGER);
			operator_node->file_line = last_token->file_line;
			switch(last_token->value[0]) {
				case '+':
					op_type = OP_PLUS;
					operator_node->type = NODE_TYPE_ARITHMATIC;
					break;
				case '-':
					op_type = OP_MINUS;
					operator_node->type = NODE_TYPE_ARITHMATIC;
					break;
				case '*':
					op_type = OP_MUL;
					operator_node->type = NODE_TYPE_ARITHMATIC;
					break;
				case '/':
					op_type = OP_DIV;
					operator_node->type = NODE_TYPE_ARITHMATIC;
					break;
				case '&':
					op_type = OP_AND;
					operator_node->type = NODE_TYPE_LOGIC;
					if(is_token_char(peek, '&')) {
						op_type = OP_ANDAND;
						last_token = next_token_f(last_token);
						operator_node->type = NODE_TYPE_COMPARISON;
					}
					break;
				case '|':
					op_type = OP_OR;
					operator_node->type = NODE_TYPE_LOGIC;
					if(is_token_char(peek, '|')) {
						op_type = OP_OROR;
						last_token = next_token_f(last_token);
						operator_node->type = NODE_TYPE_COMPARISON;
					}
					break;
				case '^':
					op_type = OP_XOR;
					operator_node->type = NODE_TYPE_LOGIC;
					break;
				case '~':
					op_type = OP_INVERT;
					operator_node->type = NODE_TYPE_UNARY;
					break;
				case '!':
					op_type = OP_NOT;
					operator_node->type = NODE_TYPE_UNARY;
					if(is_token_char(peek, '=')) {
						op_type = OP_NOT_EQUALS;
						last_token = next_token_f(last_token);
						operator_node->type = NODE_TYPE_COMPARISON;
					}
					break;
				case '=':
					op_type = OP_EQUALS;
					operator_node->type = NODE_TYPE_COMPARISON;
					if(!is_token_char(peek, '=')) op_type = 0;
					else last_token = next_token_f(last_token);
					break;
				case '>':
					op_type = OP_GT;
					operator_node->type = NODE_TYPE_COMPARISON;
					if(is_token_char(peek, '=')) {
						op_type = OP_GTE;
						last_token = next_token_f(last_token);
					}
					break;
				case '<':
					op_type = OP_LT;
					operator_node->type = NODE_TYPE_COMPARISON;
					if(is_token_char(peek, '=')) {
						op_type = OP_LTE;
						last_token = next_token_f(last_token);
					}
					break;
			}
			if(!op_type) {
				node_free_recursive(operator_node);
				goto not_an_operator;
			}
			if(was_op && operator_node->type != NODE_TYPE_UNARY) {
				node_free_recursive(operator_node);
				LOG_ERROR("L%u: Expected Identifier, got \"%s\"", last_token->file_line, last_token->value);
				*err_ret = SYNTAX_ERROR;
				goto free_tlist_return;
			}
			operator_node->int_value = op_type;
			curr_node->next_node = operator_node;
			operator_node->prev_node = curr_node;
			curr_node = operator_node;
			was_op = 1;

			if(op_type == OP_PLUS || op_type == OP_MINUS) {
				if(is_token_char(peek, '[')) {
					Node* p_result;
					last_token = next_token_f(last_token);
					last_token = next_token_f(last_token);
					last_token = parse_expression(last_token, &p_result, err_ret);
					if(*err_ret != NO_ERROR) {
						goto free_tlist_return;
					}
					if(!is_token_char(last_token, ']')) {
						print_expect_error_msg(last_token->file_line, "]", last_token->value);
						node_free_recursive(p_result);
						*err_ret = SYNTAX_ERROR;
						goto free_tlist_return;
					}
					operator_node->children[2] = p_result;
				}
			}
			continue;
		}
		
not_an_operator:
		{
			if(!was_op) {
				LOG_ERROR("L%u: Expected Operator, got \"%s\"", last_token->file_line, last_token->value);
				*err_ret = SYNTAX_ERROR;
				goto free_tlist_return;
			}
			was_op = 0;
			//constant or variable or variable[e:e]
			if(is_const_declr(last_token->value)) {
				Node* res = node_new(NODE_TYPE_INTEGER);
				res->file_line = last_token->file_line;
				parse_const(last_token->value, &res->int_value, &res->bits_start);
				curr_node->next_node = res;
				res->prev_node = curr_node;
				if(res->bits_start == 0 || res->bits_start > 64) res->bits_start = bits_required(res->int_value);
				curr_node = res;
				if(res->bits_start == 0) {
					LOG_ERROR("L%u: Too many bits - the maximum is 64", last_token->file_line);
					*err_ret = SYNTAX_ERROR;
					goto free_tlist_return;
				}
			}else {
				Node* res;
				t_try_parse_identifier(&last_token, &res, err_ret);
				if(*err_ret != NO_ERROR) goto free_tlist_return;
				curr_node->next_node = res;
				res->prev_node = curr_node;
				curr_node = res;
			}
		}
	}
	
	curr_node = node_list;
	if(!curr_node->next_node) {
		LOG_ERROR("L%u: Empty expression", last_token->file_line);
		*err_ret = SYNTAX_ERROR;
		goto free_tlist_return;
	}

	if(was_op) {
		LOG_ERROR("L%u: Unexpected end of expression, expected Identifier", last_token->file_line);
		*err_ret = SYNTAX_ERROR;
		goto free_tlist_return;
	}

	for(uint32_t i = 0; operator_precedences[i][0] != 255; i++) {
		for(uint32_t j = 0; operator_precedences[i][j] != 0; j++) {
			uint16_t op = operator_precedences[i][j];
			Node* check_node = node_list;
			while(check_node) {
				if((check_node->type == NODE_TYPE_ARITHMATIC || check_node->type == NODE_TYPE_COMPARISON || check_node->type == NODE_TYPE_LOGIC) && check_node->int_value == op) {
					check_node->children[0] = check_node->prev_node;
					check_node->children[1] = check_node->next_node;
					Node* temp = check_node->prev_node->prev_node;
					temp->next_node = check_node;
					check_node->next_node = check_node->next_node->next_node;
					if(check_node->next_node) check_node->next_node->prev_node = check_node;
					check_node->prev_node = temp;

					if(check_node->children[0]->type == NODE_TYPE_INTEGER && check_node->children[1]->type == NODE_TYPE_INTEGER) {
						//Apply operator
						uint64_t val1 = check_node->children[0]->int_value;
						uint64_t val2 = check_node->children[1]->int_value;
						uint64_t res = val1;
						switch(check_node->int_value) {
							default:
								LOG_ERROR("Unexpected error: Unknown operator");
								goto free_tlist_return;
							case OP_PLUS:
								res = val1 + val2;
								break;
							case OP_MINUS:
								res = val1 - val2;
								break;
							case OP_MUL:
								res = val1 * val2;
								break;
							case OP_DIV:
								res = val1 / val2;
								break;
							case OP_AND:
								res = val1 & val2;
								break;
							case OP_OR:
								res = val1 | val2;
								break;
							case OP_XOR:
								res = val1 ^ val2;
								break;
							case OP_ANDAND:
								res = val1 && val2;
								break;
							case OP_OROR:
								res = val1 || val2;
								break;
							case OP_EQUALS:
								res = val1 == val2;
								break;
							case OP_NOT_EQUALS:
								res = val1 != val2;
								break;
							case OP_GT:
								res = val1 > val2;
								break;
							case OP_LT:
								res = val1 < val2;
								break;
							case OP_GTE:
								res = val1 >= val2;
								break;
							case OP_LTE:
								res = val1 <= val2;
								break;
						}
						check_node->int_value = res;
						check_node->type = NODE_TYPE_INTEGER;
						check_node->bits_start = bits_required(res);
						node_free_recursive(check_node->children[0]);
						node_free_recursive(check_node->children[1]);
						check_node->children[0] = NULL;
						check_node->children[1] = NULL;
					}
				}else if(check_node->type == NODE_TYPE_UNARY && check_node->int_value == op) {
					check_node->children[0] = check_node->next_node;
					check_node->next_node = check_node->next_node->next_node;
					if(check_node->next_node) check_node->next_node->prev_node = check_node;
					if(check_node->children[0]->type == NODE_TYPE_INTEGER) {
						uint64_t val1 = check_node->children[0]->int_value;
						uint64_t res = val1;
						switch(check_node->int_value) {
							default:
								LOG_ERROR("Unexpected error: Unknown operator");
								goto free_tlist_return;
							case OP_NOT:
								res = !val1;
								break;
							case OP_INVERT:
								res = ~val1;
								break;
						}
						check_node->int_value = res;
						check_node->type = NODE_TYPE_INTEGER;
						node_free_recursive(check_node->children[0]);
						check_node->children[0] = NULL;
					}
				}
				check_node = check_node->next_node;
			}
		}
	}

	if(node_list->next_node->next_node) {
		LOG_ERROR("Unknown error around L%u - unparsable expression", last_token->file_line);
		goto free_tlist_return;
	}

	node_list->children[0] = node_list->next_node;
	node_list->next_node = NULL;
	node_list->children[0]->prev_node = NULL;
	*result = node_list;
	if(node_list->children[0]->type == NODE_TYPE_INTEGER) {
		*result = node_list->children[0];
		free_c(node_list);
	}
	
	if(defer_trinary) {
		//What we just parsed is the conditional, so lets make that clear
		Node* temp = node_new(NODE_TYPE_COMPARISON);
		Node* rhs;
		temp->int_value = OP_NOT_EQUALS;
		temp->children[0] = *result;
		rhs = node_new(NODE_TYPE_INTEGER);
		rhs->bits_start = 1;
		temp->children[1] = rhs;
		Node* trinary = node_new(NODE_TYPE_TRINARY);
		trinary->children[0] = temp;
		//Parse the two expressions to choose between
		last_token = next_token_f(last_token);
		last_token = parse_expression(last_token, &temp, err_ret);
		if(*err_ret != NO_ERROR) {
			node_free_recursive(trinary);
			return last_token;
		}
		trinary->children[1] = temp;
		if(!is_token_char(last_token, ':')) {
			node_free_recursive(trinary);
			return last_token;
		}
		last_token = next_token_f(last_token);
		last_token = parse_expression(last_token, &rhs, err_ret);
		if(*err_ret != NO_ERROR) {
			node_free_recursive(trinary);
			return last_token;
		}
		trinary->children[2] = rhs;
		*result = trinary;
	}
	
	return last_token;
free_tlist_return:
	node_free_list(node_list);
	return last_token;
}

uint8_t check_references(Node* n) {
	if(n->type == NODE_TYPE_ASSIGN) {
		uint8_t r = check_references(n->children[0]);
		if(r) return r;
	}
	if(n->type == NODE_TYPE_IDENTIFIER || n->type == NODE_TYPE_ASSIGN) {
		uint64_t temp = 0;
		Node* n2 = NULL;
		if(!map_contains(&t_ref_map, n->str_value, &temp)) {
			LOG_ERROR("L%u: Unknown identifier \"%s\"", n->file_line, n->str_value);
			return SYNTAX_ERROR;
		}
		n2 = (Node*)temp;
		uint8_t bits = n2->bits_start;
		if(n->bits_start == 255) { //The whole thing
			n->bits_start = 0;
			n->bits_end = bits - 1;
			return NO_ERROR;
		}
		if(n->bits_start < 0 || n->bits_end < 0 || n->bits_start >= bits || n->bits_end >= bits) {
			LOG_ERROR("L%u: Selector [%u:%u] is out of range for signal \"%s\"", n->file_line, n->bits_end, n->bits_start, n->str_value);
			return SYNTAX_ERROR;
		}
		return NO_ERROR;
	}
	if(n->type == NODE_TYPE_CONCAT || n->type == NODE_TYPE_NONE || n->type == NODE_TYPE_CASE) {
		Node* curr_node = (n->type == NODE_TYPE_CONCAT || n->type == NODE_TYPE_CASE) ? n->children[0] : n->next_node;
		while(curr_node) {
			uint8_t r = check_references(curr_node);
			if(r) return r;
			curr_node = curr_node->next_node;
		}
	}
	for(uint8_t i = 0; i < 4; i++) {
		if(n->children[i]) {
			uint8_t r = check_references(n->children[i]);
			if(r) return r;
		}
	}
	return NO_ERROR;
}

char t_token_buffer[128];

uint8_t t_parse(char* infile, uint32_t* last_line, Node** res_combinatorial, Node** res_sequential, char** clock_name_1, char** clock_name_2) {
	t_infp = infile ? b_fopen(infile, FILE_DIR_READ) : NULL;
	if(t_infp == NULL) {
		LOG_ERROR("Could not open input file %s", infile ? infile : "(null)");
		return IO_ERROR;
	}
	t_bpos = 9999;
	*last_line = 1;
	char c = ' ';
	uint8_t err_ret = NO_ERROR;

	t_param_map.capacity = 64;
	t_ref_map.capacity = 128;
	map_allocate(&t_param_map);
	map_allocate(&t_ref_map);
	
	Token* initial_token = NULL;
	Token* last_token = NULL;
	uint32_t num_tokens = 0;
	
	while(1) {
retry_ws_skip:
		uint8_t eof = 0;
		while(is_whitespace(c)) {
			if(c == '\n') *last_line = *last_line + 1;
			c = t_next_char();
			if(c == 0) {
				eof = 1;
				break;
			}
		}
		if(eof) break;
		if(c == '/') {
			if(t_next_char() == '/') {
				while(c != '\n') c = t_next_char();
				goto retry_ws_skip;
			}else {
				err_ret = SYNTAX_ERROR;
				goto close_clean_and_return;
			}
		}
		char* dest = t_token_buffer;
		memset_c(dest, 0, 128);
		char initialChar = c;
		while(1) {
			const char* temp = delimiters;
			uint8_t hit = 0;
			while(*temp) if(c == *temp++) {
				hit = 1;
				break;
			}
			if(hit) break;
			if(!is_whitespace(c)) *dest++ = c;
			c = t_next_char();
			if(c == 0) {
				eof = 1;
				break;
			}
		}
		if(eof) {
			err_ret = UNEXPECTED_EOF;
			goto close_clean_and_return;
		}
		uint16_t len = strlen_c(t_token_buffer);
		if(len == 0) {
			t_token_buffer[0] = initialChar;
			len = 1;
			c = t_next_char();
		}
		Token* new_token = (Token *)malloc_c(sizeof(Token) + len + 1);
		new_token->value = (char *)new_token + sizeof(Token);
		new_token->next_token = NULL;
		new_token->file_line = *last_line;
		new_token->value_size = len;
		if(last_token == NULL) {
			initial_token = new_token;
		}else {
			last_token->next_token = new_token;
		}
		last_token = new_token;
		memcpy_c(new_token->value, t_token_buffer, len);
		new_token->value[len] = 0;
		num_tokens++;
	}
	LOG_INFO("Lexed %u tokens", num_tokens);
	b_fclose(&t_infp);
	
	//TODO: check for tokens of length 0, which shouldn’t be a thing
	
	//Parse lines until EOF
	Node* pgm_combinatorial = node_new(NODE_TYPE_NONE);
	Node* pgm_sequential = node_new(NODE_TYPE_NONE);
	*res_combinatorial = pgm_combinatorial;
	*res_sequential = pgm_sequential;
	Node* curr_node = pgm_combinatorial;
	Node* node_to_add;
	uint8_t in_sequential = 0;
	uint32_t num_nodes = 0;
	uint32_t cond_nesting = 0;
	uint8_t last_cond = 0;

	last_token = initial_token;
	goto t_loop_entry;
	while(1) {
		if(node_to_add) {
			num_nodes++;
			if(verbose_logging) {
				log_debug_line_start();
				node_debug_print(node_to_add);
				log_line_end();
			}
			curr_node->next_node = node_to_add;
			node_to_add->prev_node = curr_node;
			curr_node = node_to_add;
			if(node_to_add->type == NODE_TYPE_WIRE || node_to_add->type == NODE_TYPE_REG || node_to_add->type == NODE_TYPE_INPUT || node_to_add->type == NODE_TYPE_OUTPUT) {
				if(map_contains(&t_ref_map, node_to_add->str_value, NULL)) {
					LOG_ERROR("L%u: Duplicate declaration of %s found", node_to_add->file_line, node_to_add->str_value);
					err_ret = SYNTAX_ERROR;
					goto pgm_clean_and_return;
				}
				map_insert(&t_ref_map, node_to_add->str_value, (uint64_t)node_to_add);
			}
		}
		last_token = next_token_f(last_token);
t_loop_entry:
		if(last_token == NULL) break;
		node_to_add = NULL;

		char isInput = strcmp_c(last_token->value, input_def_str);
		char isReg = strcmp_c(last_token->value, reg_def_str);
		if(isInput == 0 || isReg == 0) {
			if(in_sequential) {
				LOG_ERROR("L%u: Declarations are not permitted in sequential section - move them to the combinatorial section", last_token->file_line);
				err_ret = SYNTAX_ERROR;
				goto pgm_clean_and_return;
			}
			Node* inreg_node = node_new(isInput == 0 ? NODE_TYPE_INPUT : NODE_TYPE_REG);
			inreg_node->file_line = last_token->file_line;
			last_token = next_token_f(last_token);
			if(is_token_char(last_token, '[')) {
				uint8_t temp;
				last_token = parse_reg_size(last_token, &temp, &err_ret, 0);
				inreg_node->bits_start = temp;
				if(err_ret != NO_ERROR) {
					node_free_recursive(inreg_node);
					goto pgm_clean_and_return;
				}
				last_token = next_token_f(last_token);
			}else {
				inreg_node->bits_start = 1;
			}
			inreg_node->str_value = copy_token_str(last_token);
			last_token = next_token_f(last_token);
			if(!is_token_char(last_token, ';')) {
				print_expect_error_msg(last_token->file_line, ";", last_token->value);
				node_free_recursive(inreg_node);
				err_ret = SYNTAX_ERROR;
				goto pgm_clean_and_return;
			}
			node_to_add = inreg_node;
			continue;
		}
		char isWire = strcmp_c(last_token->value, wire_def_str);
		char isOutput = strcmp_c(last_token->value, output_def_str);
		if(isWire == 0 || isOutput == 0) {
			if(in_sequential) {
				LOG_ERROR("L%u: Declarations are not permitted in sequential section - move them to the combinatorial section", last_token->file_line);
				err_ret = SYNTAX_ERROR;
				goto pgm_clean_and_return;
			}
			Node* outwire_node = node_new(isWire == 0 ? NODE_TYPE_WIRE : NODE_TYPE_OUTPUT);
			outwire_node->file_line = last_token->file_line;
			last_token = next_token_f(last_token);

			if(is_token_char(last_token, '[')) {
				last_token = parse_reg_size(last_token, &outwire_node->bits_start, &err_ret, 0);
				if(err_ret != NO_ERROR) {
					node_free_recursive(outwire_node);
					goto pgm_clean_and_return;
				}
				last_token = next_token_f(last_token);
			}else {
				outwire_node->bits_start = 1;
			}
			outwire_node->str_value = copy_token_str(last_token);
			last_token = next_token_f(last_token);
			if(!is_token_char(last_token, '=')) {
				print_expect_error_msg(last_token->file_line, "=", last_token->value);
				node_free_recursive(outwire_node);
				err_ret = SYNTAX_ERROR;
				goto pgm_clean_and_return;
			}
			Node* result;
			last_token = next_token_f(last_token);
			if(strcmp_c(last_token->value, case_str) == 0) {
				last_token = next_token_f(last_token);
				if(!is_token_char(last_token, '(')) {
					print_expect_error_msg(last_token->file_line, "(", last_token->value);
					node_free_recursive(outwire_node);
					err_ret = SYNTAX_ERROR;
					goto pgm_clean_and_return;
				}
				last_token = next_token_f(last_token);
				Node* case_cond;
				uint32_t initial_line = last_token->file_line;
				last_token = parse_expression(last_token, &case_cond, &err_ret);
				if(err_ret != NO_ERROR) {
					node_free_recursive(outwire_node);
					goto pgm_clean_and_return;
				}
				if(case_cond->type == NODE_TYPE_INTEGER) {
					LOG_ERROR("L%u: Case condition may not be a constant", initial_line);
					node_free_recursive(case_cond);
					node_free_recursive(outwire_node);
					err_ret = SYNTAX_ERROR;
					goto pgm_clean_and_return;
				}
				if(!is_token_char(last_token, ')')) {
					print_expect_error_msg(last_token->file_line, ")", last_token->value);
					node_free_recursive(outwire_node);
					err_ret = SYNTAX_ERROR;
					goto pgm_clean_and_return;
				}
				Node* list_head = node_new(NODE_TYPE_INTEGER);
				list_head->bits_start = 1;
				result = node_new(NODE_TYPE_CASE);
				result->children[1] = case_cond;
				result->children[0] = list_head;
				while(1) {
					initial_line = last_token->file_line;
					last_token = next_token_f(last_token);
					if(last_token == NULL) {
						LOG_ERROR("L%u: Unexpected end of file in case expression", initial_line);
						node_free_recursive(outwire_node);
						node_free_recursive(result);
						err_ret = SYNTAX_ERROR;
						goto pgm_clean_and_return;
					}
					if(strcmp_c(last_token->value, endcase_str) == 0) break;
					uint64_t index = 0;
					uint8_t is_default = 0;
					if(strcmp_c(last_token->value, default_str) == 0) {
						is_default = 1;
						last_token = next_token_f(last_token);
					}else {
						Node* temp;
						initial_line = last_token->file_line;
						last_token = parse_expression(last_token, &temp, &err_ret);
						if(err_ret != NO_ERROR) {
							node_free_recursive(outwire_node);
							node_free_recursive(result);
							goto pgm_clean_and_return;
						}
						if(temp->type != NODE_TYPE_INTEGER) {
							LOG_ERROR("L%u: Expected an integer constant for case index", initial_line);
							node_free_recursive(outwire_node);
							node_free_recursive(result);
							err_ret = SYNTAX_ERROR;
							goto pgm_clean_and_return;
						}
						index = temp->int_value;
						node_free_recursive(temp);
					}
					if(!is_token_char(last_token, ':')) {
						print_expect_error_msg(last_token->file_line, ":", last_token->value);
							node_free_recursive(outwire_node);
							node_free_recursive(result);
						err_ret = SYNTAX_ERROR;
						goto pgm_clean_and_return;
					}
					last_token = next_token_f(last_token);
					Node* temp;
					last_token = parse_expression(last_token, &temp, &err_ret);
					if(err_ret != NO_ERROR) {
						node_free_recursive(outwire_node);
						node_free_recursive(result);
						goto pgm_clean_and_return;
					}
					if(is_default) {
						Node* old = result->children[0];
						temp->next_node = result->children[0]->next_node;
						result->children[0] = temp;
						old->next_node = NULL;
						if(list_head == old) list_head = temp;
						node_free_recursive(old);
					}else {
						list_head->next_node = temp;
						list_head = temp;
						temp->case_idx = index;
					}
				}
			}else {
				last_token = parse_expression(last_token, &result, &err_ret);
				if(err_ret != NO_ERROR) {
					node_free_recursive(outwire_node);
					goto pgm_clean_and_return;
				}
				if(!is_token_char(last_token, ';')) {
					print_expect_error_msg(last_token->file_line, ";", last_token->value);
					node_free_recursive(outwire_node);
					goto pgm_clean_and_return;
				}
			}
			outwire_node->children[0] = result;
			node_to_add = outwire_node;
			continue;
		}
		if(strcmp_c(last_token->value, clocked_str) == 0) {
			if(in_sequential) {
				LOG_ERROR("L%u: More than one \"clocked\" statement is not supported", last_token->file_line);
				err_ret = SYNTAX_ERROR;
				goto pgm_clean_and_return;
			}
			last_token = next_token_f(last_token);
			*clock_name_1 = copy_token_str(last_token);
			last_token = next_token_f(last_token);
			if(!is_token_char(last_token, ',')) {
				print_expect_error_msg(last_token->file_line, ",", last_token->value);
				goto pgm_clean_and_return;
			}
			last_token = next_token_f(last_token);
			*clock_name_2 = copy_token_str(last_token);
			last_token = next_token_f(last_token);
			if(!is_token_char(last_token, ';')) {
				print_expect_error_msg(last_token->file_line, ";", last_token->value);
				err_ret = SYNTAX_ERROR;
				goto pgm_clean_and_return;
			}
			LOG_DEBUG("Entering sequential section on L%u w. clock pair \"%s\" + \"%s\"", last_token->file_line, *clock_name_1, *clock_name_2);
			in_sequential = 1;
			curr_node = pgm_sequential;
			continue;
		}
		if(strcmp_c(last_token->value, param_str) == 0) {
			last_token = next_token_f(last_token); //Param name from this
			const char* param_name = copy_token_str(last_token);
			last_token = next_token_f(last_token);
			if(!is_token_char(last_token, '=')) {
				free_c(param_name);
				print_expect_error_msg(last_token->file_line, "=", last_token->value);
				err_ret = SYNTAX_ERROR;
				goto pgm_clean_and_return;
			}
			Node* result;
			last_token = next_token_f(last_token);
			uint32_t beg_line = last_token->file_line;
			last_token = parse_expression(last_token, &result, &err_ret);
			if(err_ret != NO_ERROR) {
				free_c(param_name);
				goto pgm_clean_and_return;
			}
			if(result->type != NODE_TYPE_INTEGER) {
				free_c(param_name);
				LOG_ERROR("L%u: Expression does not resolve to a constant.", beg_line);
				node_free_recursive(result);
				goto pgm_clean_and_return;
			}
			map_insert(&t_param_map, param_name, result->int_value);
			node_free_recursive(result);
			free_c(param_name);
			if(!is_token_char(last_token, ';')) {
				print_expect_error_msg(last_token->file_line, ";", last_token->value);
				goto pgm_clean_and_return;
			}
			continue;
		}
		char isIf = strcmp_c(last_token->value, if_str);
		if(isIf == 0) {
			if(!in_sequential) {
				LOG_ERROR("L%u: Conditionals are not permitted in combinatorial section - move them to the sequential section", last_token->file_line);
				err_ret = SYNTAX_ERROR;
				goto pgm_clean_and_return;
			}
			uint32_t line_start = last_token->file_line;
			last_token = next_token_f(last_token);
			if(!is_token_char(last_token, '(')) {
				print_expect_error_msg(last_token->file_line, "(", last_token->value);
				goto pgm_clean_and_return;
			}
			Node* result;
			last_token = next_token_f(last_token);
			last_token = parse_expression(last_token, &result, &err_ret);
			if(err_ret != NO_ERROR) goto pgm_clean_and_return;
			if(!is_token_char(last_token, ')')) {
				print_expect_error_msg(last_token->file_line, ")", last_token->value);
				node_free_recursive(result);
				goto pgm_clean_and_return;
			}
			last_token = next_token_f(last_token);
			char isBegin = strcmp_c(last_token->value, begin_str);
			if(isBegin) {
				print_expect_error_msg(last_token->file_line, begin_str, last_token->value);
				goto pgm_clean_and_return;
			}
			Node* if_node = node_new(NODE_TYPE_IF);
			if_node->file_line = line_start;
			if_node->children[0] = result;
			node_to_add = if_node;
			cond_nesting++;
			last_cond = 0;
			continue;
		}

		char isEnd = strcmp_c(last_token->value, end_str);
		if(isEnd == 0) {
			if(!in_sequential) {
				LOG_ERROR("L%u: Conditionals are not permitted in combinatorial section - move them to the sequential section", last_token->file_line);
				err_ret = SYNTAX_ERROR;
				goto pgm_clean_and_return;
			}
			if(cond_nesting == 0) {
				LOG_ERROR("L%u: Unexpected \"%s\"", last_token->file_line, end_str);
				err_ret = SYNTAX_ERROR;
				goto pgm_clean_and_return;
			}
			uint32_t start_line = last_token->file_line;
			cond_nesting--;
			Token* peek = last_token->next_token;
			uint8_t int_value = 0;
			char isElse = !peek || strcmp_c(peek->value, else_str);
			if(isElse == 0) {
				int_value = 1;
				last_token = next_token_f(last_token);
				Token* peek = last_token->next_token;
				char isBegin = strcmp_c(peek->value, begin_str);
				char isIf = strcmp_c(peek->value, if_str);
				if(isBegin && isIf) {
					print_expect_error_msg(peek->file_line, begin_str, peek->value);
					goto pgm_clean_and_return;
				}
				if(isIf == 0) int_value = 2;
				else {
					if(last_cond) {
						LOG_ERROR("L%u: Unexpected \"%s\"", last_token->file_line, else_str);
					}
					last_token = next_token_f(last_token);
				}
				cond_nesting++;
			}
			Node* end_node = node_new(NODE_TYPE_ENDIF);
			end_node->file_line = start_line;
			end_node->int_value = int_value;
			node_to_add = end_node;
			if(int_value == 1) last_cond = 1;
			else last_cond = 0;
			continue;
		}

		if(in_sequential) {
			Node* assign_node;
			uint32_t start_line = last_token->file_line;
			t_try_parse_identifier(&last_token, &assign_node, &err_ret);
			if(err_ret != NO_ERROR) goto pgm_clean_and_return;
			if(assign_node->type != NODE_TYPE_IDENTIFIER) {
				LOG_ERROR("L%u: Expected identifier, got integer constant", start_line);
				goto pgm_clean_and_return;
			}
			assign_node->type = NODE_TYPE_ASSIGN;
			assign_node->file_line = last_token->file_line;
			last_token = next_token_f(last_token);
			Token* peek = last_token->next_token;
			if(!is_token_char(last_token, '<') || !is_token_char(peek, '=')) {
				print_expect_error_msg(last_token->file_line, "<=", last_token->value);
				node_free_recursive(assign_node);
				goto pgm_clean_and_return;
			}
			last_token = next_token_f(last_token);
			last_token = next_token_f(last_token);
			Node* result;
			last_token = parse_expression(last_token, &result, &err_ret);
			if(err_ret != NO_ERROR) {
				node_free_recursive(assign_node);
				goto pgm_clean_and_return;
			}
			if(!is_token_char(last_token, ';')) {
				print_expect_error_msg(last_token->file_line, ";", last_token->value);
				node_free_recursive(assign_node);
				node_free_recursive(result);
				goto pgm_clean_and_return;
			}
			assign_node->children[0] = result;
			node_to_add = assign_node;
			continue;
		}

		LOG_ERROR("L%u: Invalid identifier: \"%s\"", last_token->file_line, last_token->value);
		err_ret = SYNTAX_ERROR;
		goto pgm_clean_and_return;
	}

	err_ret = check_references(pgm_combinatorial);
	if(err_ret) goto pgm_clean_and_return;
	err_ret = check_references(pgm_sequential);
	if(err_ret) goto pgm_clean_and_return;

	if(verbose_logging) {
		log_debug_line_start();
		printf("Param map dump:\r\n");
		map_debug_print(&t_param_map);
		log_line_end();
		log_debug_line_start();
		//printf("References map dump:\r\n");
		//map_debug_print(&t_ref_map);
		//log_line_end();
	}
	LOG_INFO("Parsed %u nodes", num_nodes);
	
	err_ret = NO_ERROR;
clean_and_return:
	map_free(&t_param_map);
	map_free(&t_ref_map);
	while(last_token) last_token = next_token_f(last_token);
	//Done!
	return err_ret;
close_clean_and_return:
	b_fclose(&t_infp);
	last_token = initial_token;
	goto clean_and_return;
pgm_clean_and_return:
	node_free_list(pgm_combinatorial);
	node_free_list(pgm_sequential);
	*res_combinatorial = NULL;
	*res_sequential = NULL;
	goto clean_and_return;
}

void free_pgms(Node* pgm_combinatorial, Node* pgm_sequential) {
	node_free_list(pgm_combinatorial);
	node_free_list(pgm_sequential);
}

void t_prerror(int error) {
	switch(error) {
		case NO_ERROR:
			printf("No Error");
			break;
		case IO_ERROR:
			printf("I/O Error");
			break;
		case BUFF_OVERFLOW:
			printf("Input Buffer Overrun");
			break;
		case SYNTAX_ERROR:
			printf("Syntax Error");
			break;
		case UNEXPECTED_EOF:
			printf("Unexpected End Of File");
			break;
	}
}
