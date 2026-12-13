#!/bin/bash
set -e
echo "select top cell;calma;lef write -pinonly -hide" | magic -dnull -noconsole ../design_trtl.mag
klayout -b -r $PDK_ROOT/$PDK/libs.tech/klayout/tech/drc/gf180mcu.drc -rd decks="all,-density" -rd input=design_trtl.gds -rd report=drc_results.lyrdb -rd run_mode=deep
