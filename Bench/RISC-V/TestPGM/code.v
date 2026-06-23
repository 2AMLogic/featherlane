`default_nettype none

module code(
input [7:0] address,
output [15:0] data
);

reg [15:0] rom;
assign data = rom;
always @(*) begin
	case(address)
		default: rom = 16'hxxxx;
		0: rom = 16'h0013;
		1: rom = 16'h0000;
		2: rom = 16'h0117;
		3: rom = 16'h0100;
		4: rom = 16'h0113;
		5: rom = 16'h01c1;
		6: rom = 16'h0023;
		7: rom = 16'h0000;
		8: rom = 16'h0a13;
		9: rom = 16'h0c80;
		10: rom = 16'h0a93;
		11: rom = 16'h1840;
		12: rom = 16'h0b33;
		13: rom = 16'h015a;
		14: rom = 16'h0023;
		15: rom = 16'h0160;
		16: rom = 16'h0023;
		17: rom = 16'h0000;
		18: rom = 16'h1123;
		19: rom = 16'h0160;
		20: rom = 16'h0023;
		21: rom = 16'h0000;
		22: rom = 16'h0417;
		23: rom = 16'h0100;
		24: rom = 16'h0413;
		25: rom = 16'hfd44;
		26: rom = 16'h24b7;
		27: rom = 16'haa55;
		28: rom = 16'h8493;
		29: rom = 16'h7994;
		30: rom = 16'h2023;
		31: rom = 16'h0094;
		32: rom = 16'h0493;
		33: rom = 16'h0000;
		34: rom = 16'h2503;
		35: rom = 16'h0004;
		36: rom = 16'h0097;
		37: rom = 16'h0000;
		38: rom = 16'h80e7;
		39: rom = 16'h05c0;
		40: rom = 16'h0493;
		41: rom = 16'h0330;
		42: rom = 16'h0023;
		43: rom = 16'h0094;
		44: rom = 16'h0493;
		45: rom = 16'h0c00;
		46: rom = 16'h01a3;
		47: rom = 16'h0094;
		48: rom = 16'h0513;
		49: rom = 16'h0000;
		50: rom = 16'h2503;
		51: rom = 16'h0004;
		52: rom = 16'h0097;
		53: rom = 16'h0000;
		54: rom = 16'h80e7;
		55: rom = 16'h03c0;
		56: rom = 16'h0513;
		57: rom = 16'h00a0;
		58: rom = 16'h0593;
		59: rom = 16'h00b0;
		60: rom = 16'h4463;
		61: rom = 16'h00b5;
		62: rom = 16'h0023;
		63: rom = 16'h00a0;
		64: rom = 16'hc463;
		65: rom = 16'h00a5;
		66: rom = 16'h0023;
		67: rom = 16'h00b0;
		68: rom = 16'h0a13;
		69: rom = 16'hfff0;
		70: rom = 16'h0533;
		71: rom = 16'h40b5;
		72: rom = 16'h1663;
		73: rom = 16'h0145;
		74: rom = 16'h0097;
		75: rom = 16'h0000;
		76: rom = 16'h80e7;
		77: rom = 16'h0100;
		78: rom = 16'h0013;
		79: rom = 16'h0000;
		80: rom = 16'hf06f;
		81: rom = 16'hffdf;
		82: rom = 16'h1023;
		83: rom = 16'h00a0;
		84: rom = 16'h1123;
		85: rom = 16'h00a0;
		86: rom = 16'h5513;
		87: rom = 16'h0105;
		88: rom = 16'h1023;
		89: rom = 16'h00a0;
		90: rom = 16'h1123;
		91: rom = 16'h00a0;
		92: rom = 16'h0023;
		93: rom = 16'h0000;
		94: rom = 16'h8067;
		95: rom = 16'h0000;
		96: rom = 16'h0000;
		97: rom = 16'h0000;
	endcase
end

endmodule
