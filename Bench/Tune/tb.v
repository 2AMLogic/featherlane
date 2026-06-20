module tb(
	input clk,
	input rst_n
);

`ifdef TRACE_ON
initial begin
	$dumpfile("tb.vcd");
	$dumpvars();
end
`endif

wire tone;

design_trtl design_trtl(
	.clk(clk),
	.clk_n(!clk),
	.rst_n(rst_n),
	.tone(tone)
);

integer fhandle;
initial begin
	fhandle = $fopen("../samples.bin", "a+b");
end

always @(posedge clk) begin
	$fwrite(fhandle, "%u", tone ? 1000000000 : 0);
	$fflush();
end

endmodule
