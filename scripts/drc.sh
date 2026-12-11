#!/usr/bin/env bash
#
# Build fl, run one sample through the full flow, and run Magic DRC on the
# result against the gf180mcuD tech. Run it from the repository root.
#
#   scripts/drc.sh [SAMPLE]          (default samples/mcpu32.txt)
#
# Needs gcc, make, Magic and a gf180mcuD PDK. PDK_ROOT defaults to /opt/pdk
# and MAGIC to the magic on PATH (or /opt/eda/magic/bin/magic). The core area
# and the router settings are compiled in from config.h, so a sample other
# than the one config.h is set up for needs a config.h edit first.
#
# Writes drc/: build.log, flow.log, flow-status.txt and summary.txt (the
# total DRC count, then a count per rule).
set -euo pipefail

SAMPLE="${1:-samples/mcpu32.txt}"
PDK_ROOT="${PDK_ROOT:-/opt/pdk}"
# The fleet's open_pdks pin (2AMLogic/2am infra/aws/pdk-store.md), fetched with
# ciel when no gf180mcuD is installed.
OPEN_PDKS_COMMIT="${OPEN_PDKS_COMMIT:-f6eeac7dad085ffcc829ccfd721f7b4ce39edcf7}"
find_magicrc() {
    find "$@" -name gf180mcuD.magicrc -path '*libs.tech/magic*' 2>/dev/null | head -1 || true
}
MAGICRC="$(find_magicrc "$PDK_ROOT" /opt "$HOME/.ciel")"
if [ -z "$MAGICRC" ] && command -v ciel >/dev/null 2>&1; then
    echo "no gf180mcuD found; fetching open_pdks $OPEN_PDKS_COMMIT with ciel"
    ciel enable --pdk-family gf180mcu --pdk-root "$HOME/.ciel" "$OPEN_PDKS_COMMIT" > /dev/null
    MAGICRC="$(find_magicrc "$HOME/.ciel")"
fi
if [ -z "$MAGICRC" ]; then
    echo "no gf180mcuD magicrc found; PDK_ROOT=$PDK_ROOT holds:" >&2
    ls -la "$PDK_ROOT" >&2 2>/dev/null || true
    MAGICRC=/nonexistent
fi
echo "magicrc $MAGICRC"
MAGIC="${MAGIC:-$(command -v magic || echo /opt/eda/magic/bin/magic)}"
echo "magic $MAGIC $("$MAGIC" --version 2>/dev/null | head -1 || true)"

[ -f config.h ] && [ -d mag ] || { echo "run from the repository root" >&2; exit 2; }
[ -f "$SAMPLE" ] || { echo "no sample $SAMPLE" >&2; exit 2; }
[ -f "$MAGICRC" ] || { echo "no gf180mcuD magicrc at $MAGICRC" >&2; exit 2; }
[ -x "$MAGIC" ] || { echo "no magic at $MAGIC; /opt holds:" >&2; ls /opt /opt/eda >&2 2>/dev/null || true; exit 2; }

mkdir -p drc
rm -f drc/summary.txt drc/flow-status.txt

# Build without -DVISUALIZE so libpng is not needed.
make clean >/dev/null
make CCFLAGS="-O2 -g -DVERILOG_DUMPS -DSTD_MALLOC" LDFLAGS="-lm" > drc/build.log 2>&1

# The flow writes design_trtl.mag here. Its log is buffered when redirected,
# so an error just before a crash can be missing from flow.log.
set +e
./fl "$SAMPLE" > drc/flow.log 2>&1
FLOW_RC=$?
set -e
{
    echo "sample $SAMPLE"
    echo "flow_exit $FLOW_RC"
    echo "flow_complete $(grep -c "Flow complete" drc/flow.log || true)"
    grep -o "[0-9]* input pins were left without a route" drc/flow.log || true
    grep -o "All input pins routed" drc/flow.log || true
} > drc/flow-status.txt
cat drc/flow-status.txt
if [ "$FLOW_RC" -ne 0 ] || [ ! -f design_trtl.mag ]; then
    echo "flow failed; no layout to check" >&2
    tail -20 drc/flow.log >&2
    exit 1
fi

# Canary: a cell with deliberate metal2 width and spacing violations must
# report errors, or the DRC run below is not checking anything.
cat > drc/drc_canary.mag <<'MAG'
magic
tech gf180mcuD
magscale 1 10
timestamp 0
<< metal2 >>
rect 0 0 56 1000
rect 66 0 122 1000
rect 400 0 410 1000
<< end >>
MAG
DRC_CELL=drc/drc_canary DRC_OUT=drc/canary.txt \
    "$MAGIC" -dnull -noconsole -rcfile "$MAGICRC" scripts/drc.tcl > drc/canary.log 2>&1
CANARY="$(awk '/^total /{print $2}' drc/canary.txt 2>/dev/null || true)"
echo "canary ${CANARY:-none}"
if [ -z "$CANARY" ] || [ "$CANARY" -eq 0 ]; then
    echo "DRC is not checking: the canary with known violations reported ${CANARY:-nothing}" >&2
    exit 3
fi

"$MAGIC" -dnull -noconsole -rcfile "$MAGICRC" scripts/drc.tcl > drc/magic.log 2>&1
cat drc/summary.txt
