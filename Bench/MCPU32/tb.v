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
wire web;
wire bus_enable;
wire [15:0] d_address;
wire [15:0] dout;

reg [15:0] addr_latch;
always @(posedge clk) if(le) addr_latch <= d_address;

wire [31:0] full_addr = {le ? d_address : addr_latch, d_address};
wire [14:0] mem_addr = full_addr[14:0];

reg [31:0] memory [16383:0];

always @(posedge clk) if(!web && full_addr < 32768) begin
	if(mem_addr[0]) memory[mem_addr[14:1]][31:16] <= dout & {16{bus_enable}};
	else memory[mem_addr[14:1]][15:0] <= dout & {16{bus_enable}};
end

wire [31:0] mem_read_word = memory[mem_addr[14:1]] & {32{!oeb}} & {32{!bus_enable}};

initial begin
	memory[0] = 32'h00000041; //Clear accumulator
	memory[1] = 32'h40000040; //Load ABCDEF to accumulator
	memory[2] = 32'h40000042; //Add 16h to accumulator
	memory[3] = 32'h40000041; //Decrement accumulator
	memory[4] = 32'h80000083; //Store accumulator
	memory[5] = 32'h00000041; //Clear accumulator
	memory[6] = 32'h80000084; //Store accumulator, but at a different addr
	memory[7] = 32'h80000082; //Store accumulator, but at a different addr
	memory[8] = 32'hC0000007; //Clear carry
	memory[9] = 32'h40000043; //Load hFFFFFFFC to accumulator
	memory[10] = 32'h40000044; //Increment accumulator
	memory[11] = 32'h40000044; //Increment accumulator
	memory[12] = 32'hC000000A; //Jump two instructions back if carry clear
	memory[13] = 32'h00000041; //Clear accumulator
	memory[14] = 32'h40000044; //Load 1 to accumulator
	memory[15] = 32'h40000083; //Add stored value from earlier
	memory[16] = 32'h97351283; //Store accumulator
	memory[17] = 32'hC000000F; //Loop until carry set
	memory[18] = 32'hC0000012; //Infinite loop
	
	memory[64] = 32'h00ABCDEF;
	memory[65] = 32'hFFFFFFFF;
	memory[66] = 32'h00000016;
	memory[67] = 32'hFFFFFFFC;
	memory[68] = 32'h00000001;
	memory[69] = 32'h00000000;
end

design_trtl design_trtl(
	.VDD(1'b1),
	.VSS(1'b0),
	.VPW(1'b0),
	.VNW(1'b1),
	.clk(clockgen == 1),
	.clk_n(clockgen == 3),
	.rst_n(rst_n),
	.rst_override_n(rst_n),
	.din(mem_addr[0] ? mem_read_word[31:16] : mem_read_word[15:0]),
	.le(le),
	.address(d_address),
	.oeb(oeb),
	.web(web),
	.dout(dout),
	.bus_enable(bus_enable)
);

endmodule

`default_nettype wire
