#ifndef PARSER_H_
#define PARSER_H_

#define NO_ERROR 0
#define SYNTAX_ERROR 1
#define UNEXPECTED_EOF 2
#define EMPTY_EXPRESSION 3
#define ILLEGAL_OP 4
#define IO_ERROR 5
#define BUFF_OVERFLOW 8
#define FILE_NOT_FOUND 9

typedef struct token_s {
	struct token_s *next_token;
	uint32_t file_line;
	uint32_t value_size;
	char *value;
} Token;

uint8_t t_parse(char* infile, uint32_t* last_line, Node** res_combinatorial, Node** res_sequential, char** clock_name_1, char** clock_name_2);
void t_prerror(int error);
void free_pgms(Node* pgm_combinatorial, Node* pgm_sequential);

#endif
