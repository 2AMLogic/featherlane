# Magic DRC of design_trtl.mag for scripts/drc.sh.
# Writes drc/summary.txt: the total count, then a count per rule.
drc euclidean on
drc style drc(full)
load design_trtl
select top cell
expand
drc check
drc catchup

set f [open drc/summary.txt w]
puts $f "total [drc list count total]"
set why [drc listall why]
set rows {}
foreach {msg boxes} $why {
    lappend rows [list [llength $boxes] $msg]
}
foreach row [lsort -integer -decreasing -index 0 $rows] {
    puts $f "[lindex $row 0]\t[lindex $row 1]"
}
close $f
quit -noprompt
