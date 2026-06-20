#ifndef PDN_H_
#define PDN_H_

#define TYPE_GND 0
#define TYPE_PWR 1

typedef struct PDNStripe {
    uint32_t x;
    uint8_t type;
    uint8_t width;
} PDNStripe;

typedef struct PDN {
    uint16_t num_stripes;
    struct PDNStripe* stripes;
} PDN;

uint8_t pdn_gen(SCL* scl, Rect core_area, uint16_t margin, uint16_t spacing, uint8_t stripe_width, PDN* result);

#endif
