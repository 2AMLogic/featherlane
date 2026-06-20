#include <stdint.h>

#include "utils.h"
#include "logger.h"

void memcpy_c(char* dest, const char* src, uint32_t count) {
	while(count--) *dest++ = *src++;
}

uint32_t strlen_c(const char* str) {
	uint32_t res = 0;
	while(*str) {
		res++;
		str++;
	}
	return res;
}

void memset_c(char* dest, char value, uint32_t count) {
	for(uint32_t i = 0; i < count; i++) *dest++ = value;
}

uint32_t strspn_c(const char* dest, const char* src) {
	uint32_t res = 0;
	while(*dest) {
		char c = *dest++;
		const char* temp = src;
		while(*temp) {
			if(c == *temp) break;
			temp++;
		}
		if(*temp == 0) return res;
		res++;
	}
	return res;
}

uint32_t strcspn_c(const char* dest, const char* src) {
	uint32_t res = 0;
	while(*dest) {
		char c = *dest++;
		const char* temp = src;
		while(*temp) if(c == *temp++) return res;
		res++;
	}
	return res;
}

uint64_t atoi64(const char* src) {
	uint64_t res = 0;
	while(1) {
		char c = *src++;
		if(c < '0' || c > '9') break;
		res *= 10;
		res += c - '0';
	}
	return res;
}

const char* whitespace = " \t\r\n";
char is_whitespace(char c) {
	const char* temp = whitespace;
	while(*temp) if(c == *temp++) return 1;
	return 0;
}

char strcmp_c(const char* lhs, const char* rhs) {
	while(*lhs) {
		if(*lhs != *rhs) {
			if(*rhs > *lhs) return -1;
			return 1;
		}
		lhs++;
		rhs++;
	}
	if(*rhs != 0) return -1;
	return 0;
}

uint8_t is_decimal_str(const char* in) {
	while(*in) {
		if(*in < '0' || *in > '9') return 0;
		in++;
	}
	return 1;
}

void print_expect_error_msg(uint32_t file_line, const char* value_expected, const char* value_actual) {
	LOG_ERROR("L%u: Expected '%s', got \"%s\"", file_line, value_expected, value_actual);
}
