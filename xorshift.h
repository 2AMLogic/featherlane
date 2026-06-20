#ifndef XORSHIFT_H_
#define XORSHIFT_H_

typedef struct Xoshiro256ppState {
    uint64_t s[4];
} Xoshiro256ppState;

uint32_t xorshift32_next(uint32_t state);
uint64_t xoshiro256pp_next(Xoshiro256ppState* state);

#endif
