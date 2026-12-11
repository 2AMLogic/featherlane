#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
TMPDIR_WORK="$(mktemp -d)"
trap 'rm -rf "$TMPDIR_WORK"' EXIT

CC="${CC:-gcc}"
CFLAGS=(-O2 -g -Wall -DVERILOG_DUMPS -DSTD_MALLOC)
LDFLAGS=(-lm)
if [ "${USE_ASAN:-0}" = "1" ]; then
    CFLAGS+=(-fsanitize=address)
    LDFLAGS+=(-fsanitize=address)
fi

OBJS=(stdbridge logger parser utils dynmem number_parser hash_map node logic logic_generator xorshift adder techmap placer router pdn streamout)

for obj in "${OBJS[@]}"; do
    "$CC" "${CFLAGS[@]}" -c -o "$TMPDIR_WORK/$obj.o" "$ROOT/$obj.c"
done

"$CC" "${CFLAGS[@]}" -I"$ROOT" -c -o "$TMPDIR_WORK/test_duplicate_inputs.o" "$ROOT/tests/test_duplicate_inputs.c"
"$CC" -o "$TMPDIR_WORK/test_duplicate_inputs" "$TMPDIR_WORK/test_duplicate_inputs.o" \
    "$TMPDIR_WORK"/stdbridge.o "$TMPDIR_WORK"/logger.o "$TMPDIR_WORK"/utils.o \
    "$TMPDIR_WORK"/dynmem.o "$TMPDIR_WORK"/number_parser.o "$TMPDIR_WORK"/logic.o \
    "$TMPDIR_WORK"/techmap.o "$TMPDIR_WORK"/router.o "$TMPDIR_WORK"/pdn.o "${LDFLAGS[@]}"

"$CC" "${CFLAGS[@]}" -c -o "$TMPDIR_WORK/main.o" "$ROOT/main.c"
FL_OBJS=("$TMPDIR_WORK/main.o")
for obj in "${OBJS[@]}"; do
    FL_OBJS+=("$TMPDIR_WORK/$obj.o")
done
"$CC" -o "$TMPDIR_WORK/fl" "${FL_OBJS[@]}" "${LDFLAGS[@]}"

ln -s "$ROOT/cells.txt" "$TMPDIR_WORK/cells.txt"

echo "=== Unit test: router duplicate inputs ==="
(cd "$TMPDIR_WORK" && ./test_duplicate_inputs)

run_e2e() {
    local name="$1"
    local src="$2"
    local extra_grep="${3:-}"
    local run_dir="$TMPDIR_WORK/run_$name"
    mkdir -p "$run_dir"
    ln -s "$ROOT/cells.txt" "$run_dir/cells.txt"
    printf '%s\n' "$src" > "$run_dir/design.txt"

    echo "=== E2E test: $name ==="
    (cd "$run_dir" && "$TMPDIR_WORK/fl" design.txt > flow.log 2>&1) || {
        echo "FAIL [$name]: fl exited nonzero" >&2
        tail -25 "$run_dir/flow.log" >&2
        return 1
    }
    grep -q "All input pins routed" "$run_dir/flow.log" || {
        echo "FAIL [$name]: missing 'All input pins routed'" >&2
        tail -25 "$run_dir/flow.log" >&2
        return 1
    }
    grep -q "Flow complete" "$run_dir/flow.log" || {
        echo "FAIL [$name]: missing 'Flow complete'" >&2
        tail -25 "$run_dir/flow.log" >&2
        return 1
    }
    if [ -n "$extra_grep" ]; then
        grep -Eq "$extra_grep" "$run_dir/flow.log" || {
            echo "FAIL [$name]: missing '$extra_grep'" >&2
            tail -25 "$run_dir/flow.log" >&2
            return 1
        }
    fi
    awk '
        /^fl_gf180mcu_.*cell_/ { in_cell = 1; delete seen; next }
        in_cell && /^\);/ { in_cell = 0; next }
        in_cell && /\.(A|B|C|D|S|PHI1|PHI2)\(cell_output_/ {
            net = $0
            sub(/.*\(cell_output_/, "", net)
            sub(/\).*/, "", net)
            if (++seen[net] >= 2) found = 1
        }
        END { exit(found ? 0 : 1) }
    ' "$run_dir/module.gl.v" || {
        echo "FAIL [$name]: expected a cell in module.gl.v with the same net on >= 2 inputs" >&2
        cat "$run_dir/module.gl.v" >&2
        return 1
    }
    echo "PASS [$name]"
}

run_e2e "mux2_io_input" '
input clk;
input clk_n;
input a;
input b;
output y = (a ? a : b) ^ r;
reg r;
clocked clk,clk_n;
r <= a;
'

run_e2e "mux2_reg_self_cond" '
input clk;
input clk_n;
input x;
output y = r;
reg r;
clocked clk,clk_n;
if(r) begin
    r <= x;
end
'

run_e2e "nor3_techmap_dup" '
input clk;
input clk_n;
input a;
input b;
output y = (!((a | b) | a)) ^ r;
reg r;
clocked clk,clk_n;
r <= a;
'

run_e2e "fanout_buffer_dup" '
input clk;
input clk_n;
input a;
input b;
input [10] c;
wire w = a ^ b;
output [10] y = {
    w ? w : c[9],
    w ^ c[8],
    w ^ c[7],
    w ^ c[6],
    w ^ c[5],
    w ^ c[4],
    w ^ c[3],
    w ^ c[2],
    w ^ c[1],
    (w ^ c[0]) ^ r
};
reg r;
clocked clk,clk_n;
r <= a;
' "Inserted [1-9][0-9]* fanout buffers"

echo "ALL TESTS PASSED"
