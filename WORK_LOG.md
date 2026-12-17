# Work Log

Chronological record of merged pull requests and closed issues maintained by the Loom Guide.

## Archives

*None yet.*

## Entries

### 2026-12-14

- **PR #77**: docs: RV32I passes every check on f83378c
- **PR #76**: docs: check of f83378c, with the RV32I crash fix

### 2026-12-13

- **PR #75**: docs: two more fixes for 342fa56; VGA3 LVS matches and all seeds pass
- **PR #73**: scripts: sim.sh runs on netlists that list power pins
- **PR #74**: fix: measure vertical distance from y in placer diode pass
- **PR #72**: fix: pair swapped cells with updated row entries in placer
- **Issue #68** (closed): placer: diode pass measures vertical distance from x instead of y
- **Issue #70** (closed): placer: swap overlap check shifts the wrong cell in p_optimization_iterations

### 2026-12-12

- **PR #71**: docs: fixes for upstream 342fa56, with test results
- **PR #69**: fix: block topmost rail GND power vias in router
- **PR #66**: fix: emit valid Verilog port lists and declare wires before use
- **PR #65**: fix: emit placed cells outside output fan-in in module.gl.v
- **PR #64**: scripts: full signoff — LVS, gate-level sim, and wafer.space's KLayout decks
- **PR #39**: scripts: run drc.sh on mcpu32, vga3 or rv32i
- **PR #60**: fix: enforce per-layer min_via_spacing for committed vias and edges
- **PR #59**: fix: guard row-buffer head alloc and free row buffers in place()
- **PR #58**: fix: check b_fopen results in main.c verilog dump helpers
- **PR #56**: fix: check b_fopen result in t_parse before reading input
- **PR #55**: fix: handle missing register output node in shdl_begin regs pass
- **PR #52**: fix: propagate fatal synthesis status from shdl_begin to main
- **PR #50**: fix: clear output pointer and row buffers on place() cleanup
- **PR #49**: Revert #38: min_via_spacing change breaks MCPU32 routing
- **PR #46**: fix: route place() and pdn_gen() errors through flow_err_ret
- **PR #34**: fix: route all inputs when one net drives multiple pins of a cell
- **Issue #67** (closed): router: wires can short to VSS through the power vias on the topmost rail
- **Issue #62** (closed): main: VERILOG_DUMPS netlists are invalid Verilog (trailing comma in port list, nets used before declared)
- **Issue #63** (closed): main: module.gl.v omits placed cells outside every output's fan-in (dead logic), so it can't serve as an LVS reference
- **Issue #8** (closed): router: min_via_spacing check cannot see committed vias
- **Issue #51** (closed): placer.c: row-buffer heads are never freed and their malloc_c failure is dereferenced
- **Issue #57** (closed): main: unchecked b_fopen in gen_verilog_headers segfaults when the cwd is not writable
- **Issue #54** (closed): parser: fl segfaults with no diagnostic when the input file path does not exist
- **Issue #53** (closed): main: empty if(found == NULL) body in the regs pass falls through to a NULL dereference
- **Issue #45** (closed): main: fl exits 0 after a fatal synthesis error, so callers cannot detect failure
- **Issue #47** (closed): place_free_ret (placer.c) leaves *f_placements dangling, leaks row_buffer_temps, and reads uninitialised row_buffers on OOM
- **Issue #48** (closed): router: #38 (min_via_spacing) makes MCPU32 fail with 'Unable to find connection'
- **Issue #43** (closed): min_via_spacing: a via terminating on a pin leaves its companion layer unmarked, so 29 pin-adjacent via pairs survive the check
- **Issue #29** (closed): main: place() failure leaks pdn.stripes; pdn_gen() failure branch is a latent double-free
- **Issue #10** (closed): router: same net on two inputs of one cell routes only one input (check)

### 2026-12-11

- **PR #28**: fix: reseed source and reached pins on fast-mode router retry
- **PR #42**: fix: check b_fopen result in t_load_cell_def
- **PR #44**: chore: ignore libfl.a and compiled test binaries
- **PR #38**: fix: enforce min_via_spacing for committed vias and edge bounds
- **PR #41**: fix: bounds-check cell rect and input pins in r_visualize_routing
- **PR #36**: fix: preserve pin cells and mark via endpoints at pins
- **PR #37**: fix: free target_list and log details on missing router input
- **PR #23**: fix: use narrowed bound in router wavefront binary search
- **PR #31**: fix(streamout): use cell-row parity for cell mirror and IO orientation
- **PR #30**: chore: add make test target and CI workflow for tests/
- **PR #27**: fix: address minor router and streamout bugs from review
- **PR #25**: fix: avoid double-free of pdn.stripes and scl on flow errors
- **PR #22**: fix: use uint16_t target indices in router
- **PR #21**: fix: check PDN via row parity using cell_height in router
- **PR #19**: fix: advance iterator on zero-width m2blockage in router
- **PR #20**: fix: widen router step indices from uint8_t to uint16_t
- **PR #18**: scripts: Magic DRC of one sample (drc.sh), runnable on 2AM's Spot heavy image
- **PR #16**: router: apply via_penalty on bottom and top layers (#4)
- **PR #15**: router: fix targets marked reached with no wire (#3)
- **PR #2**: docs: router.c review of upstream 20f5be7
- **PR #1**: chore(loom): Install Loom 0.20.124
- **Issue #12** (closed): router: fast-mode retry never reseeds the source pin
- **Issue #40** (closed): techmap: unchecked b_fopen in t_load_cell_def segfaults when cells.txt is missing
- **Issue #35** (closed): gitignore: make test artifacts (libfl.a, tests/test_* binaries) leave the tree dirty
- **Issue #33** (closed): router: r_visualize_routing writes input-pin and cell-rect pixels without bounds checks
- **Issue #9** (closed): router: via bookkeeping skipped at pin cells
- **Issue #32** (closed): router: in_idx == CELL_MAX_INPUTS exit leaks target_list and logs only the cell name
- **Issue #7** (closed): router: wavefront binary search inserts at the wrong slot
- **Issue #26** (closed): streamout: cell mirror and IO orientation use grid-row parity, not cell-row parity
- **Issue #24** (closed): tests/: no runner and no CI — regression tests are never executed after review
- **Issue #14** (closed): router/streamout: minor issues from the router review
- **Issue #17** (closed): main: any routing or streamout failure crashes with a double free
- **Issue #5** (closed): router: uint8_t counters break nets with fanout >= 254
- **Issue #13** (closed): router: PDN via row test assumes odd cell_height
- **Issue #11** (closed): router: hang in obstruction placement when m2blockage_width is 0
- **Issue #6** (closed): router: uint8_t step index corrupts routes with > 255 segments
- **Issue #4** (closed): router: via penalty never applied on bottom/top layer
- **Issue #3** (closed): router: targets marked reached with no wire (silent open nets)

