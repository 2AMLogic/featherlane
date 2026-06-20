#ifndef ROUTER_H_
#define ROUTER_H_

#define LARGE_GRID
#define GRID_IN_MEMORY

#ifdef LARGE_GRID
typedef uint32_t cost_t;
#define MAX_GRID_SIZE 16384
#define MAX_COST 1000000000
#else
typedef uint16_t cost_t;
#define MAX_GRID_SIZE 2048
#define MAX_COST 8191
#endif

typedef struct WavefrontCell {
    int16_t x;
    int16_t y;
    uint8_t layer;
} WavefrontCell;

typedef struct RoutingStep {
#ifdef LARGE_GRID
    uint16_t len;
    uint8_t direction;
#else
    uint16_t direction: 3,
    len: 13;
#endif
} RoutingStep;

typedef struct Routing {
    RoutingStep* steps;
    uint16_t num_steps;
} Routing;

typedef struct RoutingTarget {
    int32_t x;
    int32_t y;
    uint8_t reached;
} RoutingTarget;

#define DIR_BLANK 0
#define DIR_NORTH 1
#define DIR_SOUTH 2
#define DIR_EAST 3
#define DIR_WEST 4
#define DIR_UP 5
#define DIR_DOWN 6
#define DIR_SPCL 7

#define OBS_NORMAL 1000
#define OBS_VIA 1003
#define OBS_PIN 116
#define OBS_SOURCE 117
#define OBS_SOURCE_VIA 119

typedef struct GridCell {
#ifdef LARGE_GRID
    cost_t cost;
    uint8_t direction;
#else
    uint16_t direction: 3,
    cost: 13;
#endif
} GridCell;

typedef struct RoutingGrid {
    struct GridCell* grid;
    uint32_t total_cells;
    uint32_t width;
    uint32_t height;
} RoutingGrid;

Point r_effective_input_loc(CellMapping* mapping, SCL* scl, uint8_t idx);
Point r_effective_output_loc(CellMapping* mapping, SCL* scl);
uint8_t route(CellMapping* placements, SCL* scl, Rect core_area, uint8_t num_layers, cost_t against_dir_penalty, cost_t via_penalty, cost_t pin_penalty, cost_t against_target_penalty, uint8_t min_via_spacing, PDN* pdn);

#endif
