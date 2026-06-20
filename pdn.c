#include <stdint.h>

#include "logger.h"
#include "dynmem.h"
#include "logic.h"
#include "techmap.h"
#include "pdn.h"

uint8_t pdn_gen(SCL* scl, Rect core_area, uint16_t margin, uint16_t spacing, uint8_t stripe_width, PDN* result) {
    LOG_INFO("PDN Generation");
    if(stripe_width < 2) LOG_WARNING("PDN stripes may be too thin to generate vias without DRC errors");
    result->num_stripes = 0;
    int32_t width = core_area.width * scl->cell_width;
    width -= margin;
    while(width > margin + stripe_width * 3) {
        result->num_stripes += 2;
        width -= spacing;
    }
    result->stripes = (PDNStripe*)malloc_c(sizeof(PDNStripe) * result->num_stripes);
    width = core_area.width * scl->cell_width;
    uint16_t idx = 0;
    uint32_t xpos = margin;
    while(width > margin + stripe_width * 3) {
        width -= spacing;
        result->stripes[idx].x = xpos;
        result->stripes[idx].type = TYPE_GND;
        result->stripes[idx].width = stripe_width;
        idx++;
        result->stripes[idx].x = xpos + stripe_width * 2;
        result->stripes[idx].type = TYPE_PWR;
        result->stripes[idx].width = stripe_width;
        xpos += spacing;
        idx++;
    }
    LOG_INFO("PDN has %u stripes", result->num_stripes);
    if(result->num_stripes == 0) LOG_WARNING("PDN has no stripes, check if this is really what you want");
    return 0;
}