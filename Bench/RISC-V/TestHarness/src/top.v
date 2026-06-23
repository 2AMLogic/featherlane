`default_nettype none

module harness(
`ifdef USE_POWER_PINS
	inout wire VSS,
	inout wire VDD,
`endif
	input clk_i,
	input rst_n,
	
	output phi1,
	output phi2,
	
	output [15:0] fl_din,
	input [15:0] fl_dout,
	input [15:0] fl_address,
	input fl_le,
	input fl_oeb,
	input fl_web_lo,
	input fl_web_hi,
	input fl_bus_enable,

	output reg [7:0] res_port
);

reg [15:0] addr_latch;
always @(posedge clk_i) if(fl_le) addr_latch <= fl_address;
wire [31:0] full_addr = {addr_latch, fl_address};

wire [15:0] romval;
code code_rom(
	.address(fl_address[8:1]),
	.data(romval)
);

reg [15:0] writable_memory [7:0];
always @(posedge clk_i) if(!fl_web_lo && full_addr[24]) writable_memory[full_addr[3:1]][7:0] <= fl_dout[7:0] & {8{fl_bus_enable}};
always @(posedge clk_i) if(!fl_web_hi && full_addr[24]) writable_memory[full_addr[3:1]][15:8] <= fl_dout[15:8] & {8{fl_bus_enable}};
always @(posedge clk_i) if(!fl_web_lo && full_addr[31:2] == 30'h00000000) begin
	case(full_addr[1])
		0: res_port <= fl_dout[7:0] & {8{fl_bus_enable}};
		1: res_port <= fl_dout[15:8] & {8{fl_bus_enable}};
	endcase
end

`ifdef BENCH
wire [31:0] testval = {writable_memory[1], writable_memory[0]};
`endif

assign fl_din = (full_addr[24] ? writable_memory[full_addr[3:1]] : romval) & {16{!fl_oeb}};

reg [1:0] clockgen = 0;
always @(posedge clk_i) clockgen <= clockgen + 1;
assign phi1 = clockgen == 1;
assign phi2 = clockgen == 3;

endmodule

`default_nettype wire
