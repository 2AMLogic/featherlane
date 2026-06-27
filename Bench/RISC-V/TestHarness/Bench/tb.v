`default_nettype none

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

integer counter = 0;
always @(posedge clk) counter <= counter + 1;

wire phi1;
wire phi2;
wire [15:0] fl_din;
wire [15:0] fl_dout;
wire [15:0] fl_address;
wire fl_le;
wire fl_oeb;
wire fl_web_lo;
wire fl_web_hi;
wire fl_bus_enable;
wire [7:0] res_port;

design_trtl design_trtl(
	.clk(phi1),
	.clk_n(phi2),
	.rst_n(rst_n),
	.din(fl_din),
	.le(fl_le),
	.address(fl_address),
	.oeb(fl_oeb),
	.web_lo(fl_web_lo),
	.web_hi(fl_web_hi),
	.dout(fl_dout),
	.bus_enable(fl_bus_enable),
	.unused()
);

harness harness(
	.clk_i(clk),
	.rst_n(rst_n),
	.phi1(phi1),
	.phi2(phi2),
	.fl_din(fl_din),
	.fl_dout(fl_dout),
	.fl_address(fl_address),
	.fl_le(fl_le),
	.fl_oeb(fl_oeb),
	.fl_web_lo(fl_web_lo),
	.fl_web_hi(fl_web_hi),
	.fl_bus_enable(fl_bus_enable),
	.res_port(res_port)
);

endmodule

`default_nettype wire
