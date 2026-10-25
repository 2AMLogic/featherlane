#ifndef PLACER_H_
#define PLACER_H_

#define IO_DIR_WEST 0
#define IO_DIR_EAST 1
#define IO_DIR_NORTH 2
#define IO_DIR_SOUTH 3

typedef struct RowBufferEntry {
    struct CellMapping* cell;
    struct RowBufferEntry* next_node;
    struct RowBufferEntry* prev_node;
} RowBufferEntry;

typedef struct RowBufferHead {
    struct RowBufferEntry* next_node;
    uint16_t cell_count;
} RowBufferHead;

uint8_t place(SCL* scl, PDN* pdn, Rect core_area, uint32_t resizer_cutoff, uint32_t fanout_weight, uint32_t diode_cutoff, uint8_t aggressive_diode_insertion, uint32_t tap_spacing, uint16_t effort, uint8_t inv_temp_decay_rate, NetlistEntry* circuit_inputs, NetlistEntry* circuit_outputs, CellMapping** clocks, uint8_t num_clocks, CellMapping** f_placements, uint64_t seed);
#ifdef VISUALIZE
uint32_t p_get_color(float temperature);
#endif

#endif
