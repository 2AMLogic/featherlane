#!/usr/bin/env bash
#
# Point config.h at one of the designs it carries settings for, using the
# core area and placement seed recorded in its comments.
#
#   scripts/design-config.sh mcpu32|vga3|rv32i     prints the sample path
#
# Edits config.h in place; `git checkout config.h` undoes it.
set -euo pipefail

case "${1:-}" in
    mcpu32) TAG=MCPU32; SEED=0x69141FB62169694UL; SAMPLE=samples/mcpu32.txt ;;
    vga3)   TAG=VGA3;   SEED=0x69141FB62169694UL; SAMPLE=samples/vga3.txt ;;
    rv32i)  TAG=RV32I;  SEED=0x351F89C62169ABCDUL; SAMPLE=samples/riscv32i_ultra_optimized.txt ;;
    *) echo "usage: $0 mcpu32|vga3|rv32i" >&2; exit 2 ;;
esac

awk -v tag="//$TAG" -v seed="$SEED" '
    /const Rect core_area/ {
        sub(/^\/\//, "")
        if (index($0, tag) == 0) $0 = "//" $0
    }
    /^const uint64_t placer_seed/ { sub(/= *0x[0-9A-Fa-f]+UL/, "= " seed) }
    { print }
' config.h > config.h.tmp && mv config.h.tmp config.h

grep -q "^const Rect core_area.*//$TAG" config.h || { echo "config.h has no //$TAG core area" >&2; exit 2; }
grep -q "^const uint64_t placer_seed = $SEED;" config.h || { echo "config.h placer_seed not set to $SEED" >&2; exit 2; }
echo "$SAMPLE"
