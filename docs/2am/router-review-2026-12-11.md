# router.c review: bugs that can break outputs

**Reviewed:** upstream commit
[`20f5be7`](https://codeberg.org/TholinVali/FeatherLane/commit/20f5be7ade3412019d896b090b2ddfb25778c324)
("Fix more DRC errors"), 2026-12-11.
**Newer code:** fixes for upstream `342fa56` are in
[fixes-for-342fa56.md](fixes-for-342fa56.md).
**Scope:** `router.c`, plus one line in `streamout.c` that the router feeds.
**Method:** a static read of the code, followed by test runs of
`samples/mcpu32.txt` with the stock `config.h` (built without
`-DVISUALIZE`). Findings 1 and 2 are confirmed by those runs, and finding 13
was found during them. The rest are still leads to confirm. Fixes come as
separate, small patches, each with a reproduction where one is possible.

The findings are ordered by how likely each one is to cause the intermittent
broken output reported: missing connections first, then hangs, then
DRC-level problems, then minor issues. Line numbers refer to the reviewed
commit, and each heading links to the lines on Codeberg.

| # | Finding | Effect | Confidence |
|---|---|---|---|
| 1 | Targets are marked reached with no wire | Open net, silently | **Confirmed:** 26 open pins on MCPU32 (all antenna diodes at the stock seed) |
| 2 | Via penalty skipped on bottom and top layers | Too many M1↔M2 vias | **Confirmed:** via3 −23% once fixed |
| 3 | `uint8_t` counters on fanout ≥ 254 | Hang or wrong target | High (if such nets reach the router) |
| 4 | `uint8_t` step index on routes > 255 segments | Corrupt route or hang | High (rare trigger) |
| 5 | Wavefront binary search returns the wrong slot | Suboptimal and odd routes | High |
| 6 | `min_via_spacing` cannot see committed vias | Via spacing DRC | Medium |
| 7 | Via bookkeeping skipped at pin cells | Via-adjacency DRC; pin loses pin status | Medium |
| 8 | One net on two inputs of the same cell | One input unrouted | Needs check |
| 9 | `continue` without advancing `iter` | Hang | High (narrow trigger) |
| 10 | Retry never reseeds the source pin | Retry cannot help a first connection | High |
| 11 | PDN via row test relies on an odd `cell_height` | Latent | High (latent) |
| 12 | Minor: leaks, misleading errors, edge cases | Mostly cosmetic | — |
| 13 | Any routing failure crashes with a double free (`main.c`) | Crash hides the real error | **Confirmed** (ASan) |

---

## 1. Targets are marked reached with no wire

[router.c:526-529](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L526-L529),
[930-943](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L930-L943),
[1083-1085](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L1083-L1085),
[1107](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L1107),
[1121](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L1121)

`r_try_expand` sets `target_list[i].reached = 1` as soon as an expansion
touches a target pin, before the caller has decided to route to it:

```c
if(target_list[i].x == x && target_list[i].y == y && !target_list[i].reached && layer == 0) {
    target_list[i].reached = 1;
    return 2 + i; //Reached a target
}
```

There are two ways to lose that target afterwards:

- **Two targets from one cell.** The direction loop in `route()` tries all
  six directions from the popped cell and keeps only the cheapest hit
  (`if(ret >= 2 && cost < lowest_target_cost)`). If a second direction also
  touches a different unreached target, that target has already been marked
  `reached`, but no backtrace runs for it.
- **Seeding calls.** The fake-source expansions at lines 1083, 1085, 1107 and
  1121 discard `r_try_expand`'s return value. If one of those touches an
  unreached target, the target is marked `reached` and nothing is routed.

Either way, `all_done` later becomes true and the net reports success, but
that input pin has no `Routing`, so streamout emits no wire to it. This
depends on placement geometry (two sink pins one step from the same cell), so
it would come and go between designs and runs.

**Confirmed.** On `samples/mcpu32.txt`, 26 input pins have a driver that
lists them as a fanout target but get no `Routing`, and the flow still says
"Flow complete".

At the stock seed all 26 are antenna-diode pins, so the logic is intact. At
other seeds the same bug opens logic inputs: 2 of 8 completed VGA3 seeds had
one.

**Fix:** make `r_try_expand` report a target hit without setting `reached`,
and set it only where the backtrace for that target is built. Ignoring
seeding hits is not enough on its own: a target can sit right next to the
net's existing wire with no other free neighbour, and on MCPU32 that turns
the silent open into "Unable to find connection". Routing a seeding hit as
a one-step connection fixes both cases. With that change, all MCPU32 input
pins are routed: 26 more via1 contacts and 26 more units of wire. See
2AMLogic/featherlane#15.

## 2. Via penalty skipped on the bottom and top layers

[router.c:920-927](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L920-L927)

```c
if(can_via_up && can_via_down) {
    ...
    via_cost_up = via_penalty;
    via_cost_down = via_penalty;
```

On layer 0, `can_via_down` is always 0, and on the top layer `can_via_up` is
always 0. In both cases the block is skipped, so `via_cost_up` and
`via_cost_down` stay 0, and a via costs `cell.cost + 1`. With three layers,
only the middle layer ever pays `via_penalty`. M1→M2 vias are close to free,
which means more vias, more via-spacing pressure, and more of the via-related
problems in 6 and 7.

**Suggested fix:** set each cost on its own condition (`if(can_via_up)
via_cost_up = ...; if(can_via_down) via_cost_down = ...;`).

**Confirmed.** With `||` instead of `&&`, MCPU32 goes from 18,485 to 16,945
via2 and from 8,254 to 6,334 via3, and its wire length drops by 1.7%. See
2AMLogic/featherlane#16.

## 3. `uint8_t` counters on nets with fanout ≥ 254

[router.c:472-474](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L472-L474),
[526-529](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L526-L529),
[816](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L816)

`CellMapping.num_outputs` is `uint16_t`, but these uses are 8-bit:

- `r_is_target_pin(..., uint8_t num_targets, ...)` truncates the count, so a
  300-sink net checks only its first 44 targets.
- `for(uint8_t i = 0; i < num_targets; i++)` at line 526 never ends when
  `num_targets > 255` and the cell is an ordinary obstruction. The router
  hangs.
- `return 2 + i` wraps at `i = 254`, returning 0 or 1 ("expanded" or
  "blocked") for a target it has just marked reached.
- `target_idx` is `uint8_t`, with `0xFF` as its sentinel.

This matters only if nets that large reach the router, for example an
unbuffered clock or reset. It is worth checking against what fanout buffer
insertion guarantees.

**Suggested fix:** use `uint16_t` for all four, and return the target index
through an out-parameter instead of packing it into the return code.

## 4. `uint8_t` step index on routes with more than 255 segments

[router.c:994](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L994),
[1028](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L1028)

`Routing.num_steps` is `uint16_t`, but `run_idx` (which fills `r->steps[]`)
is `uint8_t`, and so is the loop counter in `for(uint8_t i = 0; i <
r->num_steps; i++)`. A route with more than 255 direction changes wraps
`run_idx` and overwrites `steps[0..]`, and makes that loop endless. The
visualizer has the same pattern at line 300.

**Suggested fix:** use `uint16_t`.

## 5. The wavefront binary search returns the wrong slot

[router.c:603-621](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L603-L621)

The wavefront is kept in descending cost order and popped from the end. When
the search loop exits on `idx_r <= idx_l`, it uses the last midpoint `idx`
rather than the narrowed bound. For example, with costs
`[20,18,16,14,12,10,8,6]` and a new cost of 15, the loop exits with
`idx = 1`, which gives `[20,15,18,16,...]`. The correct slot is 3 (before
14).

Out-of-order pops break the Dijkstra property. Costs still correct
themselves through re-expansion (line 564), but the search stops at the
first target it reaches, so it can reach a farther target first or settle a
longer path. That produces odd-looking routes rather than opens.

**Suggested fix:** after the loop, use `idx_l` as the insertion point (a
standard lower-bound search on a descending array).

## 6. `min_via_spacing` cannot see committed vias

[router.c:890-914](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L890-L914)

The spacing check looks for cells whose `direction` is `DIR_UP` or
`DIR_DOWN`. Those are the current search's back-pointers. Vias that have
already been routed, whether from earlier nets or earlier branches of this
net, are stored as `DIR_SPCL` with `OBS_VIA` or `OBS_SOURCE_VIA`, so the
check never sees them. There are two further problems:

- The window `[x-s, x+s)` is asymmetric. A via at `x+s` is missed when
  placing at `x`, but the reverse placement is caught, so the result depends
  on routing order.
- `top.x - min_via_spacing` is negative near the left and bottom edges. As
  a `uint32_t` it wraps, and the loop body never runs, so the check is
  skipped there.

**Suggested fix:** test `cell.direction == DIR_SPCL && (cell.cost == OBS_VIA
|| cell.cost == OBS_SOURCE_VIA)` as well, use `<=` on the upper bound, and
clamp the start at 0 using signed arithmetic.

## 7. Via bookkeeping skipped at pin cells

[router.c:1033](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L1033),
[1040-1055](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L1040-L1055)

When the backtrace marks a finished route into the grid, a step that lands
on a pin `continue`s before the via handling:

- **A via down onto a pin** never marks the cell above it as
  `OBS_SOURCE_VIA`. When the net finishes, that cell becomes `OBS_NORMAL`
  instead of `OBS_VIA`, so the via-adjacency guards at
  [501-504](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L501-L504)
  don't protect it from later nets.
- **A via up from a pin** overwrites the pin cell with `OBS_SOURCE_VIA` (line
  1046), which becomes `OBS_VIA`. That pin is then no longer `OBS_PIN` for
  the pin-proximity checks (lines 513-522, 553-558) of every later net.

**Suggested fix:** apply the via marking before the pin `continue`, and
leave `OBS_PIN` cells untouched on the lower layer.

## 8. One net on two inputs of the same cell (needs checking)

[router.c:774](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L774),
[1013](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L1013)

Both places find the input index with "the first `in_idx` whose
`cell_inputs[in_idx] == iter`". If a cell has the same driver on two inputs,
and `cell_outputs` lists that cell twice, both targets resolve to the first
input pin. The second input pin is never a target, and the first gets two
routings, one of which leaks. We haven't yet checked whether techmapping can
produce this (for example a NAND2 with both inputs tied). If it can't, this
finding can be closed.

## 9. `continue` without advancing `iter`

[router.c:713](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L713)

```c
if(blockage_w == 0) continue;
```

This is inside `while(iter)` and skips `iter = iter->next_node`, so any cell
with an `m2blockage` value but a zero `m2blockage_width` hangs obstruction
placement.

## 10. Retry never reseeds the source pin

[router.c:833-837](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L833-L837),
[1087-1118](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L1087-L1118)

In fast mode, an exhausted wavefront jumps to `retry_route`. That reseeds
from every `OBS_SOURCE` tree cell, but it skips the source pin and reached
target pins (lines 1070-1086 come before the label). For a net's first
connection there is no tree yet, so nothing is seeded and the next pass
fails with "Unable to find connection". The retry cannot help in the case
where it's most needed.

## 11. PDN via row test relies on an odd `cell_height`

[router.c:740-743](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L740-L743)

`(j & 1) == stripe.type` steps `j` by `cell_height`. It matches streamout's
GND-even/PWR-odd row pattern only because `cell_height` is 7. With an even
cell height, every row would test as GND, and the router would stop
reserving space under power-stripe vias. The intended test is
`(j / scl->cell_height) & 1`. It is latent today.

## 12. Minor issues

- [router.c:656-660](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L656-L660):
  `memset_c` runs on `layers[i].grid` before its NULL check.
- [router.c:1137-1140](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L1137-L1140):
  `wavefront` is never freed on the success path, which leaks the largest
  buffer.
- [router.c:1035-1055](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L1035-L1055):
  backtrace errors jump to `route_early_malloc_ret`, which logs "Failed to
  allocate memory for routing grid". They also leak `r`.
- [router.c:783](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L783),
  [800](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L800):
  the source and target bounds checks compare against `MAX_GRID_SIZE`, not
  the actual routing area. An out-of-area pin passes, then fails later as
  "Unable to find connection".
- [router.c:1087-1088](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L1087-L1088):
  a declaration directly after the `retry_route:` label is valid only in C23
  (or as a GCC extension), so a stricter compiler rejects it.
- [streamout.c:121](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/streamout.c#L121)
  and the router visualizer
  ([router.c:360](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L360)):
  `if(p.x != 0 && p.y != 0)` treats a pin on x = 0 or y = 0 as "no pin". The
  sentinel is both coordinates zero (`||`). This is latent with today's
  `cells.txt`, where no output pin sits on either axis.
- [router.c:679-704](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/router.c#L679-L704):
  the wire-length sort shrinks its bound by two per pass (`total_count--`
  twice), so the net ordering is only partly sorted. This affects quality
  only.

## 13. Any routing failure crashes with a double free

Found during testing.
[main.c:659-663](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/main.c#L659-L663),
[676-680](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/main.c#L676-L680),
[701-702](https://codeberg.org/TholinVali/FeatherLane/src/commit/20f5be7ade3412019d896b090b2ddfb25778c324/main.c#L701-L702)

When `route()` or `streamout()` fails, `main.c` frees `pdn.stripes` and the
SCL, then jumps to `flow_err_ret`, which frees both again. On macOS this
ends the run with SIGTRAP (exit 133), and ASan reports a double free of the
`pdn_gen` allocation. Because stdout is buffered when redirected to a file,
the router's own error message never reaches the log, so a routing failure
looks like a bare crash partway through routing. Any "it just crashed"
report is worth rechecking with this in mind.

**Suggested fix:** drop the early frees and let `flow_err_ret` clean up.
Flushing stdout before exit, or logging unbuffered, would also keep the
error visible.
