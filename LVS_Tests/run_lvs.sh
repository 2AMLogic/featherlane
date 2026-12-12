#!/bin/bash

#Needs to be run in an environment where magic and netgen are available, such as the gf180 template's nix-shell

#ln -s ../cells.txt .
#../fl simple2.txt
#ln -s ../mag .
echo "select top cell;extract all;ext2spice lvs;ext2spice cthresh 100000;ext2spice" | magic -dnull -noconsole design_trtl.mag
rm *.ext
java WireMover.java module.gl.v gl.v
#Removes all filltype_* cells from the SPICE netlist, as they are not in the verilog netlist and have no connections
sed -i '/filltype/d' design_trtl.spice
netgen -batch source lvs.tcl
