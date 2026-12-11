# Working in featherlane

`2AMLogic/featherlane` is a fork of Tholin's
[FeatherLane](https://codeberg.org/TholinVali/FeatherLane): an RTL-to-layout
flow in plain C (synthesis, techmap, placement, routing, streamout) for the
gf180mcuD PDK with the custom 3.3 V standard cells in `mag/`. The upstream
`README.md` describes the flow, the HDL syntax and how to use it.

2AM runs it as a **real-world canary**. It is someone else's working tool,
and the fleet's job is to make it more correct for its author. It is not a
2AM product.

## Repo rules

- **Upstream owns the code.** The upstream remote is
  `https://codeberg.org/TholinVali/FeatherLane` (named `upstream` in an
  operator clone). Keep each change small and self-contained so Tholin can
  take it as a patch. Do not reformat, rename or reorganise upstream files,
  and do not edit `README.md`, which belongs to upstream. Put 2AM-only notes
  in this file or under `docs/2am/`.
- **The licence stays Apache-2.0.** This repo is public, and the proprietary
  2AM licence does not apply to it. Never replace or add to `LICENSE`.
- **Correctness before features.** Upstream asked for help finding bugs that
  break outputs, starting with `router.c`. A fix needs a test or a
  reproduction that fails before the fix and passes after it.
- **Build:** run `make clean && make`. The default `CCFLAGS` enable
  `-DVISUALIZE`, which needs libpng. Remove that flag to build without it.
  Configuration is compiled in from `config.h`.
- **Public repo:** this repo is public, so the invention firewall applies to
  it (see `2AMLogic/2am` `CLAUDE.md`). Nothing from `notebook` may come here.
