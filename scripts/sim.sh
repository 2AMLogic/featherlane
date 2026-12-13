#!/usr/bin/env bash
#
# Gate-level simulation of MCPU32 on Tholin's bench (Bench/MCPU32/tb.v).
# Builds fl for MCPU32 with VERILOG_DUMPS, runs the bench program on the
# pre-mapping netlist (module.v) and on the mapped cell netlist
# (module.gl.v with cell_models.v), and compares every bus cycle. Also
# checks the program's first store, 0xABCDEF + 0x16 - 1, at word 0x83.
# Run from the repository root; needs Verilator 5 (--binary --timing).
#
#   scripts/sim.sh
#
# Writes sim/: rtl.trace, gl.trace, build and run logs, summary.txt.
# Exits 0 when the traces match and the store is right, 1 otherwise.
set -euo pipefail
[ -f config.h ] && [ -d mag ] || { echo "run from the repository root" >&2; exit 2; }
command -v verilator >/dev/null || { echo "no verilator on PATH" >&2; exit 2; }
if [ -e config.h.sim-orig ]; then echo "config.h.sim-orig exists from an interrupted run; restore it first" >&2; exit 2; fi

cp config.h config.h.sim-orig
trap 'mv -f config.h.sim-orig config.h' EXIT
SAMPLE="$(scripts/design-config.sh mcpu32)"

rm -rf sim && mkdir -p sim
make clean >/dev/null
make CCFLAGS="-O2 -g -DVERILOG_DUMPS -DSTD_MALLOC" LDFLAGS="-lm" > sim/build-fl.log 2>&1
./fl "$SAMPLE" > sim/flow.log 2>&1 || true
grep -q "Flow complete" sim/flow.log || { echo "flow did not complete; see sim/flow.log" >&2; exit 1; }
cp module.v sim/
# Upstream's netlist lists power pins, which the models in cell_models.v don't have.
if grep -q '[.]VDD(' module.gl.v && ! grep -q 'VDD' cell_models.v; then
    grep -vE '^[[:space:]]*[.](VDD|VSS|VNW|VPW)[(](VDD|VSS)[)],$' module.gl.v > sim/module.gl.v
else cp module.gl.v sim/; fi

# The bench connects a port the design does not have (.unused()).
sed 's/^\t\.unused()$//; s/\.bus_enable(bus_enable),$/.bus_enable(bus_enable)/' Bench/MCPU32/tb.v > sim/tb.v

run() {
    local k=$1; shift
    verilator --binary --timing -j "$(nproc 2>/dev/null || sysctl -n hw.ncpu)" -Wno-fatal -Wno-lint -Wno-style \
        --top-module drive -DTRACE="\"sim/$k.trace\"" --Mdir "sim/obj_$k" -o "sim_$k" \
        scripts/sim/drive.v sim/tb.v "$@" > "sim/build-$k.log" 2>&1
    "sim/obj_$k/sim_$k" > "sim/run-$k.log" 2>&1
}
run rtl sim/module.v
run gl sim/module.gl.v cell_models.v

RESULT=pass
{
    echo "rtl_cycles $(wc -l < sim/rtl.trace)"
    echo "gl_cycles $(wc -l < sim/gl.trace)"
    if cmp -s sim/rtl.trace sim/gl.trace; then echo "traces match"; else
        echo "traces differ: $(diff sim/rtl.trace sim/gl.trace | grep -c '^<') cycles"; RESULT=fail; fi
    if grep -q "web=0 be=1 a=0106 do=ce04" sim/gl.trace && grep -q "web=0 be=1 a=0107 do=00ab" sim/gl.trace; then
        echo "first store 00abce04 at word 0x83"; else echo "first store missing or wrong"; RESULT=fail; fi
    echo "sim $RESULT"
} > sim/summary.txt
cat sim/summary.txt
[ "$RESULT" = pass ]
