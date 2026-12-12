// Driver for Bench/MCPU32/tb.v used by scripts/sim.sh: clocks the bench the
// way Bench/MCPU32/bench.cpp does and logs every bus cycle to `TRACE.
`timescale 1ns/1ps
module drive;
reg clk = 0, rst_n = 0;
tb tb(.clk(clk), .rst_n(rst_n));
integer f, cyc = 0;
initial begin
    f = $fopen(`TRACE);
    repeat (24) #250 clk = !clk;
    rst_n = 1;
    repeat (700*4) #250 clk = !clk;
    $fclose(f);
    $finish;
end
always @(posedge clk) begin
    cyc = cyc + 1;
    if (rst_n && (!tb.web || !tb.oeb || tb.le))
        // dout only matters while writing; the cell models start in a
        // random state, so it is masked otherwise.
        if (!tb.web)
            $fdisplay(f, "%0d le=%b oeb=%b web=%b be=%b a=%h do=%h", cyc, tb.le, tb.oeb, tb.web, tb.bus_enable, tb.d_address, tb.dout);
        else
            $fdisplay(f, "%0d le=%b oeb=%b web=%b be=%b a=%h", cyc, tb.le, tb.oeb, tb.web, tb.bus_enable, tb.d_address);
end
endmodule
