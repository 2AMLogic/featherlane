# Check of FeatherLane f83378c

Codeberg commit `f83378c` ("Tons of bugfixes, LVS and DRC now pass"), checked
2026-12-13.

**All three designs pass every check, and RV32I needs two changes to get there:**
a one-line crash fix in `router.c`, and two diode settings in `config.h`. Both
are on the branch
[`fixes-f83378c`](https://github.com/2AMLogic/featherlane/commits/fixes-f83378c),
one commit each on top of yours. MCPU32 and VGA3 pass as committed.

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
on the branch `fixes-f83378c`.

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
| RV32I, 2470x310, crash fix only | 0 | 0 | match | **23** |
| RV32I, 2470x310, crash fix and diode settings | 0 | 0 | match | 0 |

MCPU32 and VGA3 give the same result with and without the crash fix. The 218
M2.2a and M3.2a errors in the committed `drc_results.lyrdb` do not appear in any
of these layouts.

## RV32I diode settings

```c
const uint32_t diode_threshold = 200;
const uint8_t aggressive_diode_insertion = 1;
```

These are in
[`4b178a0`](https://github.com/2AMLogic/featherlane/commit/4b178a0f8b0b77e3964ed4af691ab11635c73bb4).
They were tested on RV32I only. They add diodes (4,255 to 11,524), and RV32I
still routes in the same core area.

**Run the antenna check on the exact layout you submit.** These settings are the
best of those tried, but they do not pass at every seed. KLayout antenna errors
on RV32I, where every other check was clean:

| `diode_threshold` | `aggressive_diode_insertion` | `f83378c` with the crash fix, your seed | `342fa56` with our fixes, seed `0xFA23C4EF5A67AF94` | `342fa56` with our fixes, seed `0x351F89C62169ABCD` |
|---|---|---|---|---|
| 400 | 0 | 23 | 17 | 1 |
| 300 | 0 | not run | 3 | 10 |
| 400 | 1 | 2 | 13 | **0** |
| 300 | 1 | not run | 17 | 2 |
| 200 | 0 | 1 | **0** | 1 |
| 200 | 1 | **0** | **0** | 1 |

"Your seed" is `3867962134567226789`, the one `config.h` sets. The other RV32I
seed in its comments, `3827929134583229389`, has 13 errors at 400 and 0.
`Checkers/run_drc.sh` already includes the antenna rules.

There are two causes:

- The diode pass uses the straight-line distance from the driver. A gate close
  to its driver gets no diode, even when the router reaches it by a long wire
  that also serves other gates.
- Some gates do have a diode next to them, but the router connects it through a
  higher layer. While metal2 is being made, the gate is still unprotected.

More diodes do not fix the second cause, so no setting is safe for every seed.
If a layout still has antenna errors, try another seed.

## Not covered

Timing, density (the blocks have no fill) and the wafer.space precheck, which
needs the full die.
