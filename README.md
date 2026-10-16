# FeatherLane

FeatherLane is a ultra lightweight RTL-to-Layout flow written in plain C with no external dependencies except a low number of standard library functions (< 10). Logic is not optimized beyond the most obvious cases (i.e. `A & A`) and the PNR algorithms do not stand up to any serious EDA tool. Layouts will be larger than expected unless care is taken during programming.

This is only a personal project.

## libpng dependency

There is a dependency on libpng only if FeatherLane is built with visualizations enabled. This will cause it to output renders of the placer and router progress in a "renders" directory. To disable this and build without the libpng dependency, edit the Makefile and remove "-DVISUALIZE" from CFLAGS.

## Limitations

Only the gf180mcuD PDK with the custom 3.3V Standard Cells in `mag/` is supported.

There is only one clock domain and no modules. All RTL must live in a single file. The clock is also a pair of signals forming a two-phase, non-overlapping clock.

DRC must be completed using separate tools.

## Full Flow

The following steps are performed in order:

- Synthesis
- Verilog dump
- Techmapping
- Fanout buffer insertion
- I/O buffer insertion
- PDN generation
- Placement
- Resizing + Buffer insertion
- Clock tree synthesis
- Diode insertion
- Tap/Spacer/Fill insertion
- Gate-Level Verilog dump
- Routing
- Streamout

The current netlist of the design is dumped to a Verilog file twice during the flow. These can be simulated for verification.

## Syntax

FeatherLane uses a custom syntax for its HDL, and examples can be found in `samples/`. It is intentionally similar to Verilog and most syntax translates 1:1. Notable differences are:

- The ternary operator is parsed last. Everything to the left hand side of the `?` is used as the condition.
- `case` may only be used to specify a LUT or combinatorial mux, see `samples/tune.txt` for an extensive example.
- Word lengths are specified by just a single number, instead of a range. Verilog `wire [3:0] test` translates to `wire [4] test` here.
- Single-line conditionals (i.e. `if(hmax) vpos <= vpos + 1;`) are NOT supported. `begin`/`end` are required.
- There is only a single `posedge(clock)`-equivalent block for the entire file, started by specifying the clock pair: `clocked clk,clk_n;`. See any sample in `samples/` for an example.
- Constants may only be specified through the `param` keyword. There is no preprocessor. See `samples/vga2.txt` for an example.
- Addition and subtraction operators may have the carry-in to the adder overriden through the following syntax: `a +[carry_in] b;`. The carry in signal MUST be one bit wide.
- A two-phase, non-overlapping clock consisting of two signals is used instead of a single clock.

## Usage

FeatherLane is invoked simply through:

`fl <input file>`

Configuration options, such as core area, are located in config.h and must be compiled in by doing `make clean && make`.
