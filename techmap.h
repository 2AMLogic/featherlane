#ifndef TECHMAP_H_
#define TECHMAP_H_

#define CELL_MAX_INPUTS 4

typedef struct Point {
    int32_t x;
    int32_t y;
} Point;

typedef struct Rect {
    uint32_t x;
    uint32_t y;
    uint32_t width;
    uint32_t height;
} Rect;

typedef struct StandardCell {
    struct Point input_locs[4][CELL_MAX_INPUTS];
    struct Point output_locs[4];
    char* name;
    LogicNode* function;
    LogicNode* inputs[CELL_MAX_INPUTS];
    struct StandardCell* next_node;
    uint8_t size_options[4];
    uint8_t widths[4];
    uint8_t m2blockage[4];
    uint8_t m2blockage_width[4];
    uint32_t cost;
    uint32_t tag;
    uint8_t num_inputs;
    uint8_t num_gates;
} StandardCell;

typedef struct SCL {
    struct StandardCell* cells;
    struct StandardCell* xor_cell;
    struct StandardCell* mux_cell;
    struct StandardCell* dff_cell;
    struct StandardCell* const_one_cell;
    struct StandardCell* const_zero_cell;
    struct StandardCell* fill_cell;
    struct StandardCell* buffer_cell;
    struct StandardCell* clockbuffer_cell;
    struct StandardCell* input_cell;
    struct StandardCell* output_cell;
    struct StandardCell* tap_cell;
    struct StandardCell* diode_cell;
    uint32_t num_cells;
    uint32_t cell_height;
    uint32_t cell_width;
} SCL;

typedef struct CellMapping {
    //Router properties
    struct Routing* routings[CELL_MAX_INPUTS];
    //
    struct StandardCell* cell;
    struct LogicNode* input_mappings[CELL_MAX_INPUTS];
    struct CellMapping* cell_inputs[CELL_MAX_INPUTS];
    struct CellMapping** cell_outputs;
    char* printable_name;
    struct CellMapping* next_node;
    struct CellMapping* prev_node;
    struct Point force;
    uint32_t tag;
    uint32_t x;
    uint32_t y;
    uint32_t wire_len;
    uint16_t num_outputs;
    uint8_t dirty;
    uint8_t bit_no;
    uint8_t total_bits;
    uint8_t size_idx;
} CellMapping;

typedef struct NetlistEntry {
    struct CellMapping* value;
    struct NetlistEntry* next_node;
    struct NetlistEntry* prev_node;
} NetlistEntry;

uint8_t t_load_cell_def(const char* filename, SCL** scl_out);
void t_free_scl(SCL* scl);
uint8_t t_techmap_node(SCL* scl, LogicNode* n, uint8_t is_reg);
uint8_t t_connect_cell_mappings(SCL* scl, LogicNode* n);
uint8_t t_create_output_lists(CellMapping* m);
uint8_t t_fanout_buffers(SCL* scl, CellMapping* m, LogicNode** clock_nodes, uint8_t num_clocks, uint32_t* count);
const char* t_get_cell_input_name(SCL* scl, StandardCell* cell, uint8_t in_no);
const char* t_get_cell_output_name(SCL* scl, StandardCell* cell);
uint8_t t_is_cell_connectionless(SCL* scl, StandardCell* cell);
uint8_t t_is_cell_outputless(SCL* scl, StandardCell* cell);

#endif
