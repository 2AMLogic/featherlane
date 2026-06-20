#include <stdint.h>

#include "xorshift.h"

uint32_t xorshift32_next(uint32_t state) {
	state ^= state << 13;
	state ^= state >> 17;
	state ^= state << 5;
	return state;
}

inline uint64_t rol64(uint64_t x, int k) {
	return (x << k) | (x >> (64 - k));
}

uint64_t xoshiro256pp_next(Xoshiro256ppState* state) {
	uint64_t* s = state->s;
	const uint64_t result = rol64(s[0] + s[3], 23) + s[0];
	const uint64_t t = s[1] << 17;

	s[2] ^= s[0];
	s[3] ^= s[1];
	s[1] ^= s[2];
	s[0] ^= s[3];

	s[2] ^= t;
	s[3] = rol64(s[3], 45);

	return result;
}