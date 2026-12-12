`timescale 1ns / 1ps
`default_nettype none
// tb_img: ef_img with a model of the two async SRAM chips (10 ns): 4096 bytes through the loader port (honouring
// ld_ready), then read back through ADDR / DATA as little endian words; an ADDR written while a fetch runs.
module tb_img;
reg clk = 1'b0;
always #6.667 clk = ~clk;

reg ld_wr = 1'b0, we = 1'b0, rd_go = 1'b0;
reg [21:0] ld_addr = 22'd0;
reg [7:0] ld_data = 8'd0;
reg [3:0] a = 4'd0;
reg [31:0] wd = 32'd0;
wire ld_ready;
wire [31:0] rd;
wire [20:0] MA;
wire [15:0] MD_O, MD_OE_N, MD;
wire [1:0] MWR_N, MRD_N;
ef_img dut (.clk(clk), .ld_wr(ld_wr), .ld_addr(ld_addr), .ld_data(ld_data), .ld_ready(ld_ready),
	.we(we), .a(a), .wd(wd), .rd(rd), .rd_go(rd_go),
	.MA(MA), .MD_I(MD), .MD_O(MD_O), .MD_OE_N(MD_OE_N), .MWR_N(MWR_N), .MRD_N(MRD_N));

// the SRAM: 4096 halfwords are enough (MA wraps)
reg [7:0] lo [0:4095];
reg [7:0] hi [0:4095];
wire [11:0] ca = MA[11:0];
assign #10 MD[7:0]  = MD_OE_N[0] ? (MRD_N[0] ? 8'hzz : lo[ca]) : MD_O[7:0];
assign #10 MD[15:8] = MD_OE_N[8] ? (MRD_N[1] ? 8'hzz : hi[ca]) : MD_O[15:8];
always @(posedge MWR_N[0]) lo[ca] <= MD[7:0];
always @(posedge MWR_N[1]) hi[ca] <= MD[15:8];

integer errors = 0, i;
reg [31:0] q, e;
function [7:0] pat(input integer k); pat = (k * 7 + (k >> 8) * 13 + 5) & 8'hFF; endfunction
task rdr(input [3:0] ad); begin
	@(posedge clk) begin rd_go <= 1'b1; a <= ad; end
	@(posedge clk) rd_go <= 1'b0;
	@(negedge clk) q = rd;
end endtask
task wr(input [3:0] ad, input [31:0] v); begin
	@(posedge clk) begin we <= 1'b1; a <= ad; wd <= v; end
	@(posedge clk) we <= 1'b0;
end endtask
task wait_ready; begin rdr(4'd0); while (q[31]) rdr(4'd0); end endtask

initial begin
	for (i = 0; i < 4096; i = i + 1) begin lo[i] = 8'hEE; hi[i] = 8'hEE; end
	repeat (4) @(posedge clk);
	for (i = 0; i < 4096; i = i + 1) begin
		@(posedge clk) begin ld_wr <= 1'b1; ld_addr <= i; ld_data <= pat(i); end
		@(posedge clk) ld_wr <= 1'b0;
		@(posedge clk);
		while (!ld_ready) @(posedge clk);
	end
	wr(4'd0, 32'd0);
	wait_ready;
	for (i = 0; i < 4096; i = i + 4) begin
		wait_ready;
		if (q[21:0] !== i) begin $display("tb_img: FAIL addr %0d reads %h", i, q); errors = errors + 1; end
		rdr(4'd1);
		e = { pat(i + 3), pat(i + 2), pat(i + 1), pat(i) };
		if (q !== e) begin if (errors < 10) $display("tb_img: FAIL word %0d: %h expected %h", i, q, e); errors = errors + 1; end
	end
	// a new ADDR while a fetch runs: the newer one wins
	wr(4'd0, 32'd100);
	wr(4'd0, 32'd2000);
	wait_ready;
	rdr(4'd1);
	e = { pat(2003), pat(2002), pat(2001), pat(2000) };
	if (q !== e) begin $display("tb_img: FAIL re-address: %h expected %h", q, e); errors = errors + 1; end
	if (errors == 0) $display("tb_img: PASS"); else $display("tb_img: %0d errors", errors);
	$finish;
end
endmodule
