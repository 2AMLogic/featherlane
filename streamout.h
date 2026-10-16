#ifndef STREAMOUT_H_
#define STREAMOUT_H_

typedef struct StreamoutOpts {
    Rect cell_size_units;
    const char** magic_layer_names;
    const char* magic_contact_name;
    const char* magic_li_name;
    const char** magic_via_names;
    const char* vdd_name;
    const char* vss_name;
    int16_t cell_overhang[4];
    uint16_t track_width;
    uint16_t track_height;
    uint16_t routing_width;
    uint16_t routing_height;
    uint16_t via_width;
    uint16_t contact_width;
    uint16_t via_enclosure;
    uint16_t via_eol_enclosure;
    uint8_t magscale;
    uint8_t num_layers;
} StreamoutOpts;

uint8_t streamout(CellMapping* placements, SCL* scl, Rect core_area, PDN* pdn, StreamoutOpts opts, const char* filename, const char* info_str);

#endif
