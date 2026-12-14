# Fixes for FeatherLane 342fa56

**There is a newer page for your 2026-12-13 commit:
[Check of f83378c](check-of-f83378c.md).**

Fixes for Codeberg commit `342fa56` ("Allow for quick LVS testing"), tested
2026-12-12 and 13. They are on the
[`upstream-patches`](https://github.com/2AMLogic/featherlane/commits/upstream-patches)
branch, which starts at that commit. Each fix is its own commit, so you can
take any of them separately.

## Fixes, most urgent first

| # | Commit | Problem | Effect of the fix |
|---|---|---|---|
| 1 | `eaadb7d` | Two targets hit in one expansion step are both marked reached, but only one gets a wire | Open input pins on MCPU32: 52 → 0 |
| 2 | `2a1e269` | `(cell.cost & ~3) != OBS_PIN` also matches `OBS_SOURCE`, so the lower end of an up-via is never marked as a via | Magic DRC: MCPU32 873 → 0, VGA3 129 → 0 |
| 3 | `c57261e` | The router does not block the ground vias on the topmost rail, so a wire can **short to VSS**. DRC reports 0; only LVS finds it | Seen on 2 of 10 MCPU32 seeds; none after the fix |
| 4 | `eed1f8b` | The flow says "Flow complete" when an input has no route | It now stops and names the pin |
| 5 | `bef405a` | `pdn.stripes` and the SCL are freed twice when routing fails | The real routing error is shown instead of an abort |
| 6 | `848f6b0` | `p_make_cell_fit` pushes to one side only and gives up even if the other side has room | Seeds placed, out of 40: VGA3 34 → 40, MCPU32 20 → 34 |
| 7 | `012c6d0` | The diode pass computes `output->y - iter->x` instead of `iter->y` | MCPU32 diodes: about 5,000 → 250; wire length about 25% shorter |
| 8 | `8545428` | After a swap, the placer checks the wrong cell for overlap and can accept overlapping cells | With 1-7, seeds placed out of 40: MCPU32 38 → 40, VGA3 stays at 40 |
| 9 | `ac15b57` | `module.gl.v` leaves out cells that lead to no output, so LVS reports extra devices | VGA3 LVS now matches |

Fix 7 leaves less antenna margin: run the antenna check on the final layout.

If you would rather take one file, `router.c` and `router.h` from this fork's
`main` also work in `342fa56`. `main` has fix 3 too, as `740b313`, which blocks
the same cells. It marks them `OBS_VIA` where `c57261e` uses `OBS_NORMAL`.
The result below (MCPU32 at your seed: 0 Magic DRC errors, LVS matches) was
measured on a `main` from before `740b313` was merged. It has not been rerun
on `6c3faa9`.

## Results

MCPU32 is 850x110 and VGA3 is 600x70. Each was run with your seed
(`0xFA23C4EF5A67AF94`) and ten others.

| | Fixes 1-6 | Fixes 1-7 | All nine |
|---|---|---|---|
| MCPU32, your seed | passes | passes | passes |
| MCPU32, all 11 seeds | 10 pass, 1 cannot be routed | 10 pass, 1 has 16 antenna violations | **11 pass** |
| VGA3, all 11 seeds | all checks pass except LVS | all checks pass except LVS | **11 pass** |

"Passes" means LVS matches, and Magic DRC, KLayout DRC and KLayout antenna
all report 0. The antenna failure is seed `0xB52D6FD7AB93D527`.

With all nine fixes at your seed, the `Bench/MCPU32` program gives the same 814
bus cycles on `module.gl.v` as on `module.v` (`scripts/sim.sh`).

## Not covered

- **Density** fails on both designs, because the blocks have no fill.
- **Timing** has not been checked.
- **RV32I** (2470x310) passes DRC and LVS at both seeds tried. The antenna check
  depends on the seed and diode settings: see
  [Check of f83378c](check-of-f83378c.md).
- **The wafer.space precheck** needs the full die, so run it there.

## Run the same checks

Copy `scripts/` from this fork's `main` into your tree. With Magic, Netgen,
KLayout and the gf180mcuD PDK installed (`PDK_ROOT`), run:

```sh
scripts/signoff.sh samples/mcpu32.txt
```

This uses `config.h` as it is and runs the flow, Magic DRC, LVS, and the
KLayout DRC and antenna decks. Run it on the exact layout you submit.
