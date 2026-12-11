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

<!-- BEGIN LOOM ORCHESTRATION -->
This repository uses [Loom](https://github.com/2AMLogic/loom) for AI-powered development orchestration — see the Loom repository for the full guide (roles, labels, worktrees, configuration). When installed, Loom also writes a locally-substituted copy of that guide to `.loom/CLAUDE.md`.

Work is coordinated through `loom:` labels on issues and pull requests, and the same roles run either under `loom-daemon` or by hand in an attended session — daemon mode is optional. Create the labels once with `.loom/scripts/sync-labels.sh` (an install ships `.github/labels.yml` but does not create the labels on the forge). A pull request ready for review carries `loom:review-requested`; Judge reviews it and applies `loom:pr` (approved) or `loom:changes-requested`; Doctor fixes a `loom:changes-requested` pull request and returns it to `loom:review-requested`. Only a `loom:pr` pull request gets merged, and always via this repo's merge script (`.loom/scripts/merge-pr.sh`) — never a raw forge merge command such as `gh pr merge`. Full state machine: `.loom/docs/label-state-machine.md`.
<!-- END LOOM ORCHESTRATION -->

<!-- BEGIN REPO-SKILLS -->
This repository has [Repo Skills](https://github.com/2AMLogic/repo) v0.29.11 installed —
general repository hygiene and environment commands invoked as `/repo:<command>`. Run
`/repo:help` for the command list, or see `.claude/skills/repo/SKILL.md` for the full
guide. Hygiene commands apply safe, reversible fixes by default and report each
change; run with `--ask` to review first, and `--prune` to allow irreversible
removals. Managed by `install.sh` — edit outside the markers only.
<!-- END REPO-SKILLS -->
