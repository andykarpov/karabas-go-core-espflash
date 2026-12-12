`timescale 1ns / 1ps
`default_nettype none
// tb_esp: ef_esp with its uart in a loop (TX -> RX): the reset values, bytes at 115200 and 74880 (the bit times of
// the board), the bit time changed by the CPU, the fifo of 2048 full -> the lost flag, the Reset ESP request.
module tb_esp;
reg clk = 1'b0;
always #6.667 clk = ~clk;                         // 75 MHz

reg we = 1'b0, rd_go = 1'b0, osd = 1'b0;
reg [3:0] a = 4'd0;
reg [31:0] wd = 32'd0;
wire [31:0] rd;
wire tx, cts, g0, rst;
ef_esp #(.BOARD(2'd1)) dut (.clk(clk), .we(we), .a(a), .wd(wd), .rd(rd), .rd_go(rd_go),
	.uart_rx(tx), .uart_tx(tx), .uart_cts(cts), .gpio0_o(g0), .rst_o(rst), .osd_reset(osd));

integer errors = 0;
task wr(input [3:0] ad, input [31:0] v); begin
	@(posedge clk) begin we <= 1'b1; a <= ad; wd <= v; end
	@(posedge clk) we <= 1'b0;
	@(negedge clk);
end endtask
reg [31:0] q;
task rdr(input [3:0] ad); begin
	@(posedge clk) begin rd_go <= 1'b1; a <= ad; end
	@(posedge clk) rd_go <= 1'b0;
	@(negedge clk) q = rd;
end endtask
task check(input [255:0] what, input [31:0] got, input [31:0] exp); begin
	if (got !== exp) begin $display("tb_esp: FAIL %0s: got %h expected %h", what, got, exp); errors = errors + 1; end
end endtask
// wait until the tx side is idle (bit 17 of CTL)
task tx_idle; begin
	rdr(4'd1);
	while (q[17]) rdr(4'd1);
	repeat (4000) @(posedge clk);                 // the last stop bit sampled
end endtask

task send_check(input integer n, input [7:0] seed); integer i, j; reg [7:0] b; begin
	for (i = 0; i < n; i = i + 1) begin
		b = seed + i * 37;
		if (i == 0) b = 8'h00; if (i == 1) b = 8'h55; if (i == 2) b = 8'hC0; if (i == 3) b = 8'hFF;
		wr(4'd0, { 24'd0, b });                   // n <= 64: the tx fifo holds them all (a read of DATA would take rx bytes)
	end
	tx_idle;
	for (i = 0; i < n; i = i + 1) begin
		b = seed + i * 37;
		if (i == 0) b = 8'h00; if (i == 1) b = 8'h55; if (i == 2) b = 8'hC0; if (i == 3) b = 8'hFF;
		rdr(4'd0);
		j = 0;
		while (!q[8] && j < 10) begin rdr(4'd0); j = j + 1; end
		check("byte", { 23'd0, q[8:0] }, { 23'd0, 1'b1, b });
	end
	rdr(4'd1);
	check("rx empty after", q[11:0], 12'd0);
end endtask

integer i;
initial begin
	repeat (10) @(posedge clk);
	check("gpio0 reset", g0, 1); check("rst reset", rst, 0); check("cts", cts, 0);
	rdr(4'd1);
	check("board", q[21:20], 2'd1); check("idle rx line", q[16], 1); check("reset_req", q[22], 0);
	check("bit time reset", dut.bit_t, 651);   // BOARD 1 (Mini); the Mini G starts at 1002
	// 115200: 40 bytes (the fifo of 64 on tx keeps up: we wait for room)
	send_check(40, 8'h11);
	// 74880
	wr(4'd1, { 16'd1002, 16'd1 });
	check("bit time 74880", dut.bit_t, 1002);
	send_check(20, 8'h23);
	// lines
	wr(4'd1, { 16'd0, 16'd2 });
	check("gpio0 released", g0, 0); check("rst low", rst, 1); check("bit time kept", dut.bit_t, 1002);
	// the fifo of 2048: a short bit time, 2050 bytes, nothing read
	wr(4'd1, { 16'd16, 16'd1 });
	for (i = 0; i < 2050; i = i + 1) begin
		wr(4'd0, i);
		repeat (200) @(posedge clk);             // a byte takes 160 clocks at bit time 16: the tx fifo never fills
	end
	tx_idle;
	rdr(4'd1);
	check("rx full count", q[11:0], 12'd2049);   // 2048 in the fifo + the one held
	rdr(4'd0);
	check("lost flag", q[10], 1);
	check("first kept byte", q[7:0], 8'd0);
	rdr(4'd0);
	check("lost cleared", q[10], 0);
	wr(4'd1, { 16'd0, 16'd5 });                 // empty the rx fifo, GPIO0 low
	repeat (4) @(posedge clk);
	rdr(4'd1);
	check("rx emptied", q[11:0], 12'd0);
	// the OSD request
	osd = 1'b1; repeat (5) @(posedge clk);
	rdr(4'd1); check("reset_req set", q[22], 1);
	wr(4'd1, { 16'd0, 16'd9 });
	rdr(4'd1); check("reset_req cleared", q[22], 0);
	osd = 1'b0; repeat (5) @(posedge clk);
	rdr(4'd1); check("reset_req on the falling edge too", q[22], 1);
	if (errors == 0) $display("tb_esp: PASS"); else $display("tb_esp: %0d errors", errors);
	$finish;
end
endmodule
