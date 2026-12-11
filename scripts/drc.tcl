# Magic DRC for scripts/drc.sh. Checks the cell named by $env(DRC_CELL) (default
# design_trtl) and writes $env(DRC_OUT) (default drc/summary.txt): the total
# count, then a count per rule.
set cell [expr {[info exists env(DRC_CELL)] ? $env(DRC_CELL) : "design_trtl"}]
set out [expr {[info exists env(DRC_OUT)] ? $env(DRC_OUT) : "drc/summary.txt"}]
drc on
drc euclidean on
drc style drc(full)
load $cell
select top cell
expand
drc check
drc catchup

set rows {}
set total 0
foreach {msg boxes} [drc listall why] {
    lappend rows [list [llength $boxes] $msg]
    incr total [llength $boxes]
}
set f [open $out w]
puts $f "total $total"
foreach row [lsort -integer -decreasing -index 0 $rows] {
    puts $f "[lindex $row 0]\t[lindex $row 1]"
}
close $f
quit -noprompt
