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

reg [1:0] clockgen = 0;
always @(posedge clk) clockgen <= clockgen + 1;

wire le;
wire oeb;
wire web_lo;
wire web_hi;
wire bus_enable;
wire [15:0] d_address;
wire [15:0] dout;

reg [15:0] addr_latch;
always @(posedge clk) if(le) addr_latch <= d_address;

wire [31:0] full_addr = {le ? d_address : addr_latch, d_address};
wire [14:0] mem_addr = full_addr[15:1];

reg [15:0] memory [32767:0];

always @(posedge clk) if(!web_lo && full_addr < 65536) memory[mem_addr][7:0] <= dout[7:0] & {8{bus_enable}};
always @(posedge clk) if(!web_hi && full_addr < 65536) memory[mem_addr][15:8] <= dout[15:8] & {8{bus_enable}};

reg [7:0] last_char = 32;
always @(posedge clk) if(!web_lo && full_addr == 65536) begin
	last_char <= dout[7:0];
	$write("%c", dout[7:0]);
	$fflush();
end

initial begin
	$readmemh("../TestPGM/C/baremetal.txt", memory);
end

design_trtl design_trtl(
	.VDD(1'b1),
	.VSS(1'b0),
	.VNW(1'b1),
	.VPW(1'b0),
	.clk(clockgen == 1),
	.clk_n(clockgen == 3),
	.rst_n(rst_n),
	.din(memory[mem_addr] & {16{!oeb}}),
	.le(le),
	.address(d_address),
	.oeb(oeb),
	.web_lo(web_lo),
	.web_hi(web_hi),
	.dout(dout),
	.bus_enable(bus_enable),
	.port_in(0)
);

endmodule

`default_nettype wire
