# Magic extraction for scripts/lvs.sh: extracts design_lvs (design_trtl with
# the io cells merged in, from scripts/lvs_inline_io.py) hierarchically and
# writes a SPICE netlist with one .subckt per cell to $env(LVS_OUT)
# (default drc/design_trtl.spice). The .ext files go in drc/ext.
set out [expr {[info exists env(LVS_OUT)] ? $env(LVS_OUT) : "drc/design_trtl.spice"}]
file mkdir drc/ext
drc off
load design_lvs
select top cell
extract path drc/ext
extract no capacitance
extract no coupling
extract no resistance
extract no length
extract all
ext2spice lvs
ext2spice -p drc/ext -o $out
quit -noprompt
