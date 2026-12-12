# Write a cell as GDS for scripts/klayout_drc.sh: $env(GDS_CELL) (default
# design_trtl) to $env(GDS_OUT) (default drc/design_trtl.gds).
set cell [expr {[info exists env(GDS_CELL)] ? $env(GDS_CELL) : "design_trtl"}]
set out [expr {[info exists env(GDS_OUT)] ? $env(GDS_OUT) : "drc/design_trtl.gds"}]
drc off
load $cell
select top cell
gds write $out
quit -noprompt
