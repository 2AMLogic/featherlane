set layout [readnet spice design_trtl.spice]
set schem  [readnet verilog ../module.gl.v]
readnet spice ../cells.spice $schem
lvs "$layout design_trtl" "$schem design_trtl" $::env(PDK_ROOT)/$::env(PDK)/libs.tech/netgen/$::env(PDK)_setup.tcl lvs.report -blackbox
