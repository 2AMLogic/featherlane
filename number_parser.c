#include <stdint.h>

#include "number_parser.h"
#include "utils.h"
#include "logger.h"

const char* decimal_digits = "0123456789";
const char* octal_digits = "01234567";
const char* hex_digits = "0123456789ABCDEF";
const char* binary_digits = "01";

uint8_t is_const_declr(const char* in) {
	uint32_t number_len = strspn_c(in, decimal_digits);
	if(number_len == 0) return 0;
	char marker = in[number_len];
	if(marker == 0) return 1;
	switch(marker) {
		case 'b':
			return in[number_len + 1 + strspn_c(in + number_len + 1, binary_digits)] == 0;
		case 'h':
			return in[number_len + 1 + strspn_c(in + number_len + 1, hex_digits)] == 0;
		case 'o':
			return in[number_len + 1 + strspn_c(in + number_len + 1, octal_digits)] == 0;
		case 'd':
			return in[number_len + 1 + strspn_c(in + number_len + 1, decimal_digits)] == 0;
	}
	return 0;
}

uint8_t bits_required(uint64_t num) {
	if(num == 0xFFFFFFFFFFFFFFFFUL) return 64;
	uint64_t pow = 1;
	uint8_t bits = 1;
	while(pow <= num) {
		pow *= 2;
		bits++;
	}
	return bits == 1 ? 1 : bits - 1;
}

uint8_t resolve_bit_count(const char* in, const char** marker) {
	uint32_t number_len = strspn_c(in, decimal_digits);
	if(number_len == 0) return 0;
	*marker = in + number_len;
	uint64_t num = atoi64(in);
	if(**marker == 0) {
		//Its a decimal number with no bit prefix, find the smallest power of 2 that can fit this number
		return bits_required(num);
	}
	if(num > 64) return 0;
	return num;
}

uint64_t parse_binary(const char* in) {
	uint64_t res = 0;
	while(1) {
		char c = *in++;
		if(c != '0' && c != '1') break;
		res <<= 1;
		if(c == '1') res |= 1;
	}
	return res;
}

uint64_t parse_octal(const char* in) {
	uint64_t res = 0;
	while(1) {
		char c = *in++;
		if(c < '0' || c > '7') break;
		res <<= 3;
		res |= c - '0';
	}
	return res;
}

uint64_t parse_hex(const char* in) {
	uint64_t res = 0;
	while(1) {
		char c = *in++;
		if(c < '0' || (c > '9' && c < 'A') || c > 'F') break;
		res <<= 4;
		if(c <= '9') res |= c - '0';
		else res |= c - 'A';
	}
	return res;
}

void parse_const(const char* in, uint64_t* value_ret, uint8_t* bits_ret) {
	*value_ret = 0;
	const char* marker = 0;
	*bits_ret = resolve_bit_count(in, &marker);
	if(*bits_ret == 0) return;
	uint64_t pow = 1;
	for(uint8_t i = 0; i < *bits_ret; i++) pow *= 2;
	uint64_t bitmask = pow - 1;
	if(*marker == 0) *value_ret = atoi64(in);
	else {
		switch(*marker) {
			case 'd':
				*value_ret = atoi64(marker + 1);
				break;
			case 'h':
				*value_ret = parse_hex(marker + 1);
				break;
			case 'b':
				*value_ret = parse_binary(marker + 1);
				break;
			case 'o':
				*value_ret = parse_octal(marker + 1);
				break;
		}
	}
	if((*value_ret & ~bitmask) != 0) LOG_WARNING("Numeric constant %lu will be truncated to fit %u bits.", *value_ret, *bits_ret);
	*value_ret &= bitmask;
}
