# Check of FeatherLane f83378c

Codeberg commit `f83378c` ("Tons of bugfixes, LVS and DRC now pass"), checked
2026-12-13.

**One crash to fix, and it is one line.** MCPU32 and VGA3 pass every check as
committed. RV32I crashed in the router in every run here, for the reason below.

## The crash

`router.c`, in the `retry_route` scan. When a target is hit, the code sets `i`
and `j` to their limits to stop the scan, but `break` only leaves the `i2`
loop. The `k` loop keeps going with `j` one row past the end of the grid, and
reads out of bounds. Set `k` as well:

```c
//Well, we're done here already!
k = layer->width;
j = layer->height;
i = num_layers;
break;
```

This is commit
[`45274b1`](https://github.com/2AMLogic/featherlane/commit/45274b199b101aaf098706ee94b060c33961afa6)
on the branch `fixes-f83378c`, which is your commit plus this line.

- RV32I segfaulted at this spot in 5 runs out of 5, on macOS with
  `-DSTD_MALLOC`. Elsewhere the bad read may go unnoticed.
- VGA3 finishes, but AddressSanitizer reports the same read
  (heap-buffer-overflow, `router.c:1133`). With the line added, it reports
  nothing.
- The scan only runs when `ugly_routing` is 0, or after a net has failed once.

## Results

Each design uses the core area and seed noted in `config.h`.

| | Magic DRC | KLayout DRC | LVS | KLayout antenna |
|---|---|---|---|---|
| MCPU32, 820x100, `ugly_routing` 1 | 0 | 0 | match | 0 |
| VGA3, 600x70 | 0 | 0 | match | 0 |
| RV32I, 2470x310 | running with the fix | | | |

MCPU32 and VGA3 were checked as committed, without the fix. The 218 M2.2a and
M3.2a errors in the committed `drc_results.lyrdb` do not appear in either one.

## RV32I: run the antenna check on the final layout

`Checkers/run_drc.sh` includes the antenna rules, so this needs no new tool.
It matters most for RV32I. On `342fa56` plus our fixes, everything else was
clean, but the antenna count depended on the seed and the diode settings:

| `diode_threshold` | `aggressive_diode_insertion` | Seed `0xFA23C4EF5A67AF94` | Seed `0x351F89C62169ABCD` |
|---|---|---|---|
| 400 | 0 | 17 | 1 |
| 300 | 0 | 3 | 10 |
| 400 | 1 | 13 | **0** |
| 300 | 1 | 17 | 2 |
| 200 | 0 | **0** | 1 |
| 200 | 1 | **0** | 1 |

There are two causes:

- The diode pass uses the straight-line distance from the driver. A gate close
  to its driver gets no diode, even when the router reaches it by a long wire
  that also serves other gates.
- Some gates do have a diode next to them, but the router connects it through a
  higher layer. While metal2 is being made, the gate is still unprotected.

More diodes do not fix the second cause, so no setting is safe for every seed.
If a layout has antenna errors, try `diode_threshold = 200` first, then another
seed. RV32I still routed with more than twice the usual number of diodes.

## Not covered

Timing, density (the blocks have no fill) and the wafer.space precheck, which
needs the full die.
