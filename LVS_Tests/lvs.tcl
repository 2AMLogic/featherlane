set layout [readnet spice design_trtl.spice]
set schem  [readnet verilog gl.v]
readnet spice ref.spice $schem
lvs "$layout design_trtl" "$schem design_trtl" $::env(PDK_ROOT)/$::env(PDK)/libs.tech/netgen/$::env(PDK)_setup.tcl lvs.report -blackbox
