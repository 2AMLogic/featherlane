#!/usr/bin/env bash
#
# The KLayout checks the wafer.space precheck gates on, run on the layout
# scripts/drc.sh leaves behind: the PDK's gf180mcu.drc with the decks the
# precheck selects (wafer-space/gf180mcu-precheck precheck.py):
#   drc      all,-antenna,-density,-cup
#   antenna  antenna
#   density  density
# The precheck runs these on the whole die. On this macro alone the density
# deck is only a guide, as the die-level fill is not here.
#
#   scripts/klayout_drc.sh            after scripts/drc.sh, from the repository root
#
# Writes drc/: design_trtl.gds, drc_canary.gds, klayout-{drc,antenna,density}.lyrdb and .log,
# klayout-summary.txt. Exits 0 when the drc and antenna decks report no
# violations, 1 otherwise. Density is reported but does not fail.
set -euo pipefail

[ -f config.h ] && [ -d mag ] || { echo "run from the repository root" >&2; exit 2; }
[ -f design_trtl.mag ] || { echo "no design_trtl.mag; run scripts/drc.sh first" >&2; exit 2; }
grep -q "Flow complete" drc/flow.log 2>/dev/null || { echo "drc/flow.log has no completed flow" >&2; exit 2; }

PDK_ROOT="${PDK_ROOT:-/opt/pdk}"
MAGICRC="$(find "$PDK_ROOT" /opt -name gf180mcuD.magicrc -path '*libs.tech/magic*' 2>/dev/null | head -1 || true)"
DECK="$(find "$PDK_ROOT" /opt -name gf180mcu.drc -path '*gf180mcuD/libs.tech/klayout/tech/drc*' 2>/dev/null | head -1 || true)"
MAGIC="${MAGIC:-$(command -v magic || echo /opt/eda/magic/bin/magic)}"
KLAYOUT="${KLAYOUT:-$(command -v klayout || echo /usr/bin/klayout)}"
[ -f "$MAGICRC" ] || { echo "no gf180mcuD magicrc" >&2; exit 2; }
[ -f "$DECK" ] || { echo "no gf180mcuD gf180mcu.drc under $PDK_ROOT or /opt" >&2; exit 2; }
THREADS="${KLAYOUT_DRC_THREADS:-$(nproc 2>/dev/null || echo 4)}"

rm -f drc/design_trtl.gds drc/klayout-*.lyrdb drc/klayout-*.log drc/klayout-summary.txt
"$MAGIC" -dnull -noconsole -rcfile "$MAGICRC" scripts/gds.tcl > drc/gds.log 2>&1
[ -s drc/design_trtl.gds ] || { echo "magic wrote no GDS" >&2; tail -20 drc/gds.log >&2; exit 2; }

run_deck() {
    local name=$1 decks=$2 gds=${3:-drc/design_trtl.gds} top=${4:-design_trtl}
    "$KLAYOUT" -b -r "$DECK" \
        -rd input="$PWD/$gds" -rd topcell="$top" \
        -rd report="$PWD/drc/klayout-$name.lyrdb" -rd variant=D \
        -rd decks="$decks" -rd run_mode=deep -rd threads="$THREADS" \
        > "drc/klayout-$name.log" 2>&1 || echo "klayout $name exited $?" >> "drc/klayout-$name.log"
}
# Canary: drc.sh's cell with a planted metal2 spacing violation must be
# flagged, or the runs below are not checking anything.
[ -f drc/drc_canary.mag ] || { echo "no drc/drc_canary.mag; run scripts/drc.sh first" >&2; exit 2; }
GDS_CELL=drc/drc_canary GDS_OUT=drc/drc_canary.gds \
    "$MAGIC" -dnull -noconsole -rcfile "$MAGICRC" scripts/gds.tcl > drc/gds-canary.log 2>&1
run_deck canary "all,-antenna,-density,-cup" drc/drc_canary.gds drc_canary
CANARY="$(grep -c "<item>" drc/klayout-canary.lyrdb 2>/dev/null || true)"
echo "klayout canary ${CANARY:-0}"
if [ "${CANARY:-0}" -eq 0 ]; then
    echo "KLayout found nothing in the canary; not trusting its results" >&2
    tail -20 drc/klayout-canary.log >&2
    exit 3
fi

run_deck drc "all,-antenna,-density,-cup"
run_deck antenna antenna
run_deck density density

python3 - drc/klayout-summary.txt <<'PY'
import sys, collections, xml.etree.ElementTree as ET
out, failed = [], False
for name in ("drc", "antenna", "density"):
    path = f"drc/klayout-{name}.lyrdb"
    try:
        root = ET.parse(path).getroot()
    except Exception as e:
        out.append(f"{name} ERROR no report ({e})")
        failed |= name != "density"
        continue
    counts = collections.Counter(
        (item.findtext("category") or "?").strip("'") for item in root.iter("item"))
    total = sum(counts.values())
    out.append(f"{name} total {total}")
    out += [f"  {n}\t{c}" for c, n in counts.most_common(15)]
    failed |= name != "density" and total > 0
out.append("klayout " + ("fail" if failed else "pass"))
open(sys.argv[1], "w").write("\n".join(out) + "\n")
print("\n".join(out))
sys.exit(1 if failed else 0)
PY
