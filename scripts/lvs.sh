#!/usr/bin/env bash
#
# Layout-versus-schematic for the layout scripts/drc.sh leaves behind: does
# design_trtl.mag connect the cells the way fl's netlist (module.gl.v) says?
# Run scripts/drc.sh first, from the repository root, in the same tree.
#
#   scripts/lvs.sh
#
# Magic extracts the layout hierarchically, scripts/gl2spice.py turns
# module.gl.v into a SPICE reference that reuses the extracted cell bodies,
# and Netgen compares the two. Cell bodies are identical on both sides, so
# this checks the connections between cells (routing, IO, power), not the
# cell layouts. Tap, fill and IO cells are not in the netlist and are left
# out of the comparison.
#
# Writes drc/: design_trtl.spice, design_trtl_ref.spice, lvs.log, lvs.out,
# lvs-summary.txt. Exits 0 when the netlists match, 1 when they do not.
set -euo pipefail

[ -f config.h ] && [ -d mag ] || { echo "run from the repository root" >&2; exit 2; }
[ -f design_trtl.mag ] && [ -f module.gl.v ] || { echo "no design_trtl.mag and module.gl.v; run scripts/drc.sh first" >&2; exit 2; }
grep -q "Flow complete" drc/flow.log 2>/dev/null || { echo "drc/flow.log has no completed flow; not checking this layout" >&2; exit 2; }

PDK_ROOT="${PDK_ROOT:-/opt/pdk}"
MAGICRC="$(find "$PDK_ROOT" /opt -name gf180mcuD.magicrc -path '*libs.tech/magic*' 2>/dev/null | head -1 || true)"
[ -f "$MAGICRC" ] || { echo "no gf180mcuD magicrc under $PDK_ROOT or /opt" >&2; exit 2; }
NETGEN_SETUP="$(find "$PDK_ROOT" /opt -name gf180mcuD_setup.tcl -path '*libs.tech/netgen*' 2>/dev/null | head -1 || true)"
MAGIC="${MAGIC:-$(command -v magic || echo /opt/eda/magic/bin/magic)}"
NETGEN="${NETGEN:-$(command -v netgen || echo /usr/bin/netgen)}"
[ -x "$MAGIC" ] || { echo "no magic at $MAGIC" >&2; exit 2; }
[ -x "$NETGEN" ] || { echo "no netgen at $NETGEN" >&2; exit 2; }

rm -f design_lvs.mag drc/dangling-ports.txt drc/design_trtl.spice drc/design_trtl_ref.spice drc/lvs.out drc/lvs-summary.txt

python3 scripts/lvs_inline_io.py design_trtl.mag design_lvs.mag | tee drc/inline-io.log
"$MAGIC" -dnull -noconsole -rcfile "$MAGICRC" scripts/lvs.tcl > drc/extract.log 2>&1
[ -s drc/design_trtl.spice ] || { echo "extraction wrote no netlist" >&2; tail -20 drc/extract.log >&2; exit 2; }

python3 scripts/gl2spice.py module.gl.v drc/design_trtl.spice drc/design_trtl_ref.spice | tee drc/gl2spice.log

# Netgen setup: the PDK's device rules when present, then leave out the
# cells that are in the layout only. Fill cells hold decap transistors, so
# they are ignored rather than flattened; magic has already merged the nets
# that tap and IO cells join.
cat > drc/lvs_setup.tcl <<TCL
$( [ -n "$NETGEN_SETUP" ] && echo "source $NETGEN_SETUP" )
foreach cell [cells list -all -circuit1] {
    if {[regexp {(__tap_|__fill|__decap|^io_[nsew]\$)} \$cell]} {
        ignore class "-circuit1 \$cell"
    }
}
TCL

set +e
"$NETGEN" -batch lvs "drc/design_trtl.spice design_lvs" "drc/design_trtl_ref.spice design_trtl" \
    drc/lvs_setup.tcl drc/lvs.out > drc/lvs.log 2>&1
NETGEN_RC=$?
set -e

# Netgen matches nets by structure and only warns about a top-level port
# that connects to nothing, so a pin left off its net could still "match".
# Fail on any such port in the layout.
python3 - drc/design_trtl.spice design_lvs > drc/dangling-ports.txt <<'PY'
import sys, collections
lines = []
for raw in open(sys.argv[1]):
    if raw.startswith("+") and lines:
        lines[-1] += " " + raw[1:].strip()
    else:
        lines.append(raw.strip())
ports, uses, top = [], collections.Counter(), False
for l in lines:
    w = l.split()
    if not w:
        continue
    if w[0].lower() == ".subckt":
        top = w[1] == sys.argv[2]
        if top:
            ports = w[2:]
        continue
    if w[0].lower() == ".ends":
        top = False
    elif top:
        uses.update(w[1:-1])
for p in ports:
    if uses[p] == 0:
        print(p)
PY

if grep -q "Netlists match uniquely" drc/lvs.out 2>/dev/null && ! grep -qi "netlists do not match" drc/lvs.out \
        && [ ! -s drc/dangling-ports.txt ]; then
    RESULT=match
else
    RESULT=mismatch
fi
{
    echo "lvs $RESULT"
    echo "netgen_exit $NETGEN_RC"
    echo "dangling_ports $(wc -l < drc/dangling-ports.txt | tr -d ' ') $(tr '\n' ' ' < drc/dangling-ports.txt)"
    grep -A40 "^Circuit 1: design_lvs" drc/lvs.out | grep -E "Number of (devices|nets)|Mismatch" | head -4 || true
    grep -E "^(Final result|Result:|Circuit 1 contains|Circuit 2 contains)" drc/lvs.out | tail -3 || true
    cat drc/gl2spice.log
} > drc/lvs-summary.txt
cat drc/lvs-summary.txt
[ "$RESULT" = match ]
