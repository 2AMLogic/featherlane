module fl_gf180mcu_as_sc_mcu7t3v3__dfxtpd_2(
	input D,
	input PHI1,
	input PHI2,
	output Q
);

//reg internal_state = $random();
//reg internal_state_out = PHI1 ? D : internal_state;
//always @(negedge PHI1) internal_state <= D;

//reg output_state = $random();
//assign Q = PHI2 ? internal_state_out : output_state;
//always @(negedge PHI2) output_state <= internal_state_out;

reg output_state;
assign Q = output_state;
reg internal_state;
`ifndef SYNTHESIS
initial begin
	output_state = $random;
	internal_state = $random;
end
`endif
always @(negedge PHI1) internal_state <= D;
always @(posedge PHI2) output_state <= internal_state;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__buff_2(
	input A,
	output Y
);

assign Y = A;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__buff_4(
	input A,
	output Y
);

assign Y = A;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__buff_8(
	input A,
	output Y
);

assign Y = A;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__clkbuff_8(
	input A,
	output Y
);

assign Y = A;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__buff_12(
	input A,
	output Y
);

assign Y = A;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__clkbuff_12(
	input A,
	output Y
);

assign Y = A;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__buff_16(
	input A,
	output Y
);

assign Y = A;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__inv_2(
	input A,
	output Y
);

assign Y = !A;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__inv_4(
	input A,
	output Y
);

assign Y = !A;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__inv_6(
	input A,
	output Y
);

assign Y = !A;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__nand2_2(
	input A,
	input B,
	output Y
);

assign Y = !(A & B);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__nand2_4(
	input A,
	input B,
	output Y
);

assign Y = !(A & B);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__nand2b_2(
	input A,
	input B,
	output Y
);

assign Y = A | (!B);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__nand2b_4(
	input A,
	input B,
	output Y
);

assign Y = A | (!B);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__nand3_2(
	input A,
	input B,
	input C,
	output Y
);

assign Y = !(A & B & C);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__nand4_2(
	input A,
	input B,
	input C,
	input D,
	output Y
);

assign Y = !(A & B & C & D);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__nor2_2(
	input A,
	input B,
	output Y
);

assign Y = !(A | B);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__nor2_4(
	input A,
	input B,
	output Y
);

assign Y = !(A | B);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__nor2b_2(
	input A,
	input B,
	output Y
);

assign Y = A & (!B);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__nor2b_4(
	input A,
	input B,
	output Y
);

assign Y = A & (!B);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__nor3_2(
	input A,
	input B,
	input C,
	output Y
);

assign Y = !(A | B | C);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__nor3b_2(
	input A,
	input B,
	input C,
	output Y
);

assign Y = !((!A) | B | C);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__nor3bb_2(
	input A,
	input B,
	input C,
	output Y
);

assign Y = !((!A) | B | (!C));

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__and2_2(
	input A,
	input B,
	output Y
);

assign Y = A & B;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__and2_4(
	input A,
	input B,
	output Y
);

assign Y = A & B;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__or2_2(
	input A,
	input B,
	output Y
);

assign Y = A | B;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__or3_2(
	input A,
	input B,
	input C,
	output Y
);

assign Y = A | B | C;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__or3_4(
	input A,
	input B,
	input C,
	output Y
);

assign Y = A | B | C;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__or2_4(
	input A,
	input B,
	output Y
);

assign Y = A | B;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__xor2_2(
	input A,
	input B,
	output Y
);

assign Y = A != B;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__xor2_4(
	input A,
	input B,
	output Y
);

assign Y = A != B;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__aoi21_2 (
	input A,
	input B,
	input C,
	output Y
);

assign Y = ~((A & B) | C);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__aoi21_4 (
	input A,
	input B,
	input C,
	output Y
);

assign Y = ~((A & B) | C);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__aoi21b_2 (
	input A,
	input B,
	input C,
	output Y
);

assign Y = ~(((~A) & B) | C);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__aoi21b_4 (
	input A,
	input B,
	input C,
	output Y
);

assign Y = ~(((~A) & B) | C);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__aoi211_2 (
	input A,
	input B,
	input C,
	input D,
	output Y
);

assign Y = ~((A & B) | C | D);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__aoi211_4 (
	input A,
	input B,
	input C,
	input D,
	output Y
);

assign Y = ~((A & B) | C | D);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__ao21_2 (
	input A,
	input B,
	input C,
	output Y
);

assign Y = (A & B) | C;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__ao21_4 (
	input A,
	input B,
	input C,
	output Y
);

assign Y = (A & B) | C;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__ao21b_2 (
	input A,
	input B,
	input C,
	output Y
);

assign Y = ((~A) & B) | C;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__ao21b_4 (
	input A,
	input B,
	input C,
	output Y
);

assign Y = ((~A) & B) | C;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__aoi22_2 (
	input A,
	input B,
	input C,
	input D,
	output Y
);

assign Y = ~((A & B) | (C & D));

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__aoi22_4 (
	input A,
	input B,
	input C,
	input D,
	output Y
);

assign Y = ~((A & B) | (C & D));

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__ao22_2 (
	input A,
	input B,
	input C,
	input D,
	output Y
);

assign Y = (A & B) | (C & D);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__ao22_4 (
	input A,
	input B,
	input C,
	input D,
	output Y
);

assign Y = (A & B) | (C & D);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__aoi31_2 (
	input A,
	input B,
	input C,
	input D,
	output Y
);

assign Y = ~((A & B & C) | D);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__aoi31_4 (
	input A,
	input B,
	input C,
	input D,
	output Y
);

assign Y = ~((A & B & C) | D);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__ao31_2 (
	input A,
	input B,
	input C,
	input D,
	output Y
);

assign Y = (A & B & C) | D;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__ao31_4 (
	input A,
	input B,
	input C,
	input D,
	output Y
);

assign Y = (A & B & C) | D;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__oai211_2 (
	input A,
	input B,
	input C,
	input D,
	output Y
);

assign Y = ~((A | B) & C & D);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__mux2_2(
	input A,
	input B,
	input S,
	output Y
);

assign Y = (S&B) | ((!S)&A);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__mux2_4(
	input A,
	input B,
	input S,
	output Y
);

assign Y = (S&B) | ((!S)&A);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__tap_2(
);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__fill_1(
);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__fill_2(
);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__fill_4(
);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__fill_8(
);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__fillcap_4(
);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__fillcap_8(
);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__fillcap_16(
);

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__tieh_4(
	output Y
);

assign Y = 1'b1;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__tiel_4(
	output Y
);

assign Y = 1'b0;

endmodule

module fl_gf180mcu_as_sc_mcu7t3v3__diode_2(
	input DIODE
);

endmodule
