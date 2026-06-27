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
	input fl_web,
	input fl_bus_enable,

	output reg [7:0] res_port
);

reg [15:0] addr_latch;
always @(posedge clk_i) if(fl_le) addr_latch <= fl_address;
wire [31:0] full_addr = {addr_latch, fl_address};

reg [31:0] romval;
always @(*) begin
	case(fl_address[5:1])
		default: romval = 32'hxxxxxxxx;
		0: romval = 32'h0000001F;
		1: romval = 32'h4000001E;
		2: romval = 32'h4000001D;
		3: romval = 32'h80000000; //B4DE4727
		4: romval = 32'h80800000;
		5: romval = 32'h0000001F;
		6: romval = 32'h4000001C;
		7: romval = 32'h4000001B;
		8: romval = 32'h80000000; //FFFFFFFD -> FFFFFFFE -> FFFFFFFF -> 00000000
		9: romval = 32'hC0000007;
		10: romval = 32'h0000001F;
		11: romval = 32'h40800000;
		12: romval = 32'h80000000; //B4DE4727
		13: romval = 32'hC000000D;
		27: romval = 32'h00000001;
		28: romval = 32'hFFFFFFFC;
		29: romval = 32'h09105815;
		30: romval = 32'hABCDEF12;
		31: romval = 32'hFFFFFFFF;
	endcase
end

reg [31:0] writable_memory;
always @(posedge clk_i) if(!fl_web && full_addr[24] && full_addr[0]) writable_memory[15:0] <= fl_dout & {16{fl_bus_enable}};
always @(posedge clk_i) if(!fl_web && full_addr[24] && !full_addr[0]) writable_memory[31:16] <= fl_dout & {16{fl_bus_enable}};
reg [1:0] phase;
reg [31:0] to_disp;
reg last_fl_web;
always @(posedge clk_i) begin
	last_fl_web <= fl_web;
	if(!rst_n) begin
		phase <= 0;
		res_port <= 8'h00;
	end else begin
		if(!fl_web && last_fl_web && full_addr[31:2] == 30'h00000000) begin
			phase <= 2'b01;
			res_port <= fl_dout[15:8] & {8{fl_bus_enable}};
		end
		if(phase == 2'b01) begin
			phase <= 2'b10;
			res_port <= fl_dout[7:0] & {8{fl_bus_enable}};
		end
		if(phase == 2'b10) begin
			phase <= 2'b00;
			res_port <= 8'h00;
		end
	end
end

assign fl_din = (full_addr[24] ? (full_addr[0] ? writable_memory[31:16] : writable_memory[15:0]) : (full_addr[0] ? romval[31:16] : romval[15:0])) & {16{!fl_oeb}};

reg [1:0] clockgen = 0;
always @(posedge clk_i) clockgen <= clockgen + 1;
assign phi1 = clockgen == 1;
assign phi2 = clockgen == 3;

endmodule

`default_nettype wire
