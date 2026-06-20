`default_nettype none

module code(
input [7:0] address,
output [15:0] data
);

reg [15:0] rom;
assign data = rom;
	case(address)
		default: rom = 16'hxxxx;
		case 0: rom = 16'h0013;
		case 1: rom = 16'h0000;
		case 2: rom = 16'h5117;
		case 3: rom = 16'h0000;
		case 4: rom = 16'h0113;
		case 5: rom = 16'hffc1;
		case 6: rom = 16'h3517;
		case 7: rom = 16'h0000;
		case 8: rom = 16'h0513;
		case 9: rom = 16'hff45;
		case 10: rom = 16'h3597;
		case 11: rom = 16'h0000;
		case 12: rom = 16'h8593;
		case 13: rom = 16'hff05;
		case 14: rom = 16'h5863;
		case 15: rom = 16'h00b5;
		case 16: rom = 16'h2023;
		case 17: rom = 16'h0005;
		case 18: rom = 16'h0513;
		case 19: rom = 16'h0045;
		case 20: rom = 16'h4ce3;
		case 21: rom = 16'hfeb5;
		case 22: rom = 16'h0a13;
		case 23: rom = 16'h0c80;
		case 24: rom = 16'h0a93;
		case 25: rom = 16'h1840;
		case 26: rom = 16'h0b33;
		case 27: rom = 16'h015a;
		case 28: rom = 16'h0b33;
		case 29: rom = 16'h414b;
		case 30: rom = 16'h33b7;
		case 31: rom = 16'h0000;
		case 32: rom = 16'h8393;
		case 33: rom = 16'h9383;
		case 34: rom = 16'h9393;
		case 35: rom = 16'h0083;
		case 36: rom = 16'he393;
		case 37: rom = 16'h0ab3;
		case 38: rom = 16'h9393;
		case 39: rom = 16'h00a3;
		case 40: rom = 16'h0a93;
		case 41: rom = 16'h0030;
		case 42: rom = 16'hd3b3;
		case 43: rom = 16'h4153;
		case 44: rom = 16'h3417;
		case 45: rom = 16'h0000;
		case 46: rom = 16'h0413;
		case 47: rom = 16'hfa84;
		case 48: rom = 16'h2023;
		case 49: rom = 16'h0074;
		case 50: rom = 16'h0383;
		case 51: rom = 16'h0034;
		case 52: rom = 16'h4383;
		case 53: rom = 16'h0034;
		case 54: rom = 16'h2a03;
		case 55: rom = 16'h0004;
		case 56: rom = 16'hba37;
		case 57: rom = 16'h0000;
		case 58: rom = 16'h0a13;
		case 59: rom = 16'hbcda;
		case 60: rom = 16'h0023;
		case 61: rom = 16'h0144;
		case 62: rom = 16'h00a3;
		case 63: rom = 16'h0144;
		case 64: rom = 16'h5a03;
		case 65: rom = 16'h0004;
		case 66: rom = 16'hc437;
		case 67: rom = 16'hdede;
		case 68: rom = 16'h0413;
		case 69: rom = 16'h0fe4;
		case 70: rom = 16'h2a03;
		case 71: rom = 16'h0004;
		case 72: rom = 16'h2023;
		case 73: rom = 16'h0004;
		case 74: rom = 16'hb5b7;
		case 75: rom = 16'h0037;
		case 76: rom = 16'h8593;
		case 77: rom = 16'hc495;
		case 78: rom = 16'hb637;
		case 79: rom = 16'h4748;
		case 80: rom = 16'h0613;
		case 81: rom = 16'habb6;
		case 82: rom = 16'h8533;
		case 83: rom = 16'h02c5;
		case 84: rom = 16'h9533;
		case 85: rom = 16'h02c5;
		case 86: rom = 16'h4533;
		case 87: rom = 16'h02b6;
		case 88: rom = 16'h6533;
		case 89: rom = 16'h02b6;
		case 90: rom = 16'h0013;
		case 91: rom = 16'h0000;
		case 92: rom = 16'hf06f;
		case 93: rom = 16'hffdf;
		case 94: rom = 16'h0013;
		case 95: rom = 16'h0000;
		case 96: rom = 16'h0073;
		case 97: rom = 16'h7020;
		case 98: rom = 16'h0000;
		case 99: rom = 16'h0000;
	endcase
end

endmodule

`default_nettype wire
