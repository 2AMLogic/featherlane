#ifndef NUMBER_PARSER_H_
#define NUMBER_PARSER_H_

uint8_t is_const_declr(const char* in);
void parse_const(const char* in, uint64_t* value_ret, uint8_t* bits_ret);
uint8_t bits_required(uint64_t num);

#endif
