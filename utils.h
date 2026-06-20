#ifndef UTILS_H_
#define UTILS_H_

uint32_t strlen_c(const char* str);
void memcpy_c(char* dest, const char* src, uint32_t count);
void memset_c(char* dest, char value, uint32_t count);
uint32_t strspn_c(const char* dest, const char* src);
uint32_t strcspn_c(const char* dest, const char* src);
char is_whitespace(char c);
char strcmp_c(const char* lhs, const char* rhs);
uint8_t is_decimal_str(const char* in);
void print_expect_error_msg(uint32_t file_line, const char* value_expected, const char* value_actual);
uint64_t atoi64(const char* src);

#endif
