`timescale 1ns / 1ps
`default_nettype none
/*
 ef_esp.v

 The ESP8266 module of ESP Flash (docs/PLAN.md, docs/PROTOCOL.md): its uart with a bit time the CPU sets (the boot
 log of the ROM at 74880, the loader at 115200, the stub at 921600) and its two strap lines. On clk (clk_cpu,
 75 MHz); MMIO 0x80000b00..0x80000b04 of ef_soc, word registers (a = word offset):

   0 W  DATA: a byte to the tx fifo (64)
     R  bits 7..0 the byte, bit 8 a byte is there (the read takes it), bit 9 the tx fifo is full, bit 10 bytes were
        lost (the rx fifo of 2048 was full; the read clears it)
   1 W  CTL: bit 0 GPIO0 low (reset value 1: the module enters the ROM loader at its next reset), bit 1 RST low,
        bit 2 empty the rx fifo, bit 3 clear the Reset ESP request, bits 31..16 the bit time in clocks (reset 651 =
        115200, on the Mini G 1002 = 74880: the boot log of the reset the firmware makes at the core load waits in
        the rx fifo, readable; 81 = 921600; a new value is taken at the next start bit / byte)
     R  bits 11..0 the bytes waiting, bit 16 UART_RX now, bit 17 a byte is being sent (or waits in the fifo),
        bits 21..20 BOARD, bit 22 the OSD item Reset ESP was triggered (sticky until bit 3 is written)

 The lines: gpio0_o / rst_o = 1 drive the pin low. The top makes them open drain on the Go and the Mini (K5 / K6,
 pull-ups on the board) and push-pull on the Mini G (P12 = ~gpio0_o, the TP12 hotfix wire; its RST belongs to the
 MCU, rst_o unused). UART_CTS stays low: the ESP may always send (the loader and the AT boot ignore it).
*/
module ef_esp #(
	parameter [1:0] BOARD = 2'd0                  // 0 Go, 1 Mini, 2 Mini G
) (
	input wire clk,
	// the bus of ef_soc
	input wire we,
	input wire [3:0] a,
	input wire [31:0] wd,
	output reg [31:0] rd = 32'd0,                 // a clock after the address
	input wire rd_go,
	// the module
	input wire uart_rx,
	output reg uart_tx = 1'b1,
	output wire uart_cts,
	output reg gpio0_o = 1'b1,
	output reg rst_o = 1'b0,
	// the OSD item Reset ESP (a level from kg_mcu2: its edges count)
	input wire osd_reset
);

assign uart_cts = 1'b0;

reg [15:0] bit_t = BOARD == 2'd2 ? 16'd1002 : 16'd651;   // Mini G: 74880 (below)
reg [1:0] osd_s = 2'b00;
reg reset_req = 1'b0;

// ------------------------------------------------------------------ rx

reg [1:0] rx_s = 2'b11;
reg [15:0] rx_cnt = 16'd0;
reg [3:0] rx_bit = 4'd0;
reg [7:0] rx_sh = 8'd0;
reg rx_on = 1'b0;
reg rxf_wr = 1'b0;
reg [7:0] rxf_di = 8'd0;
reg rx_lost = 1'b0;
reg rxf_clr = 1'b0;
wire rxf_full, rxf_empty;
wire [7:0] rxf_do;
wire [11:0] rxf_count;
reg rxf_have = 1'b0;          // rxf_do holds a byte taken from the fifo, not read yet
reg rxf_rd = 1'b0;

kg_fifo #(.DW(8), .AW(11)) rx_fifo (
	.clk(clk), .reset(rxf_clr), .wr(rxf_wr), .din(rxf_di), .full(rxf_full),
	.rd(rxf_rd), .dout(rxf_do), .empty(rxf_empty), .count(rxf_count)
);

always @(posedge clk) begin
	rx_s <= { rx_s[0], uart_rx };
	rxf_wr <= 1'b0;
	if (!rx_on) begin
		if (!rx_s[1]) begin rx_on <= 1'b1; rx_cnt <= { 1'b0, bit_t[15:1] }; rx_bit <= 4'd0; end
	end else if (rx_cnt == 16'd0) begin
		rx_cnt <= bit_t - 16'd1;
		if (rx_bit == 4'd0) begin
			if (rx_s[1]) rx_on <= 1'b0;                      // a glitch, not a start bit
			rx_bit <= 4'd1;
		end else if (rx_bit == 4'd9) begin
			rx_on <= 1'b0;
			if (rx_s[1]) begin                               // the stop bit
				if (rxf_full) rx_lost <= 1'b1;
				else begin rxf_wr <= 1'b1; rxf_di <= rx_sh; end
			end
		end else begin
			rx_sh <= { rx_s[1], rx_sh[7:1] };
			rx_bit <= rx_bit + 4'd1;
		end
	end else
		rx_cnt <= rx_cnt - 16'd1;
	// the byte for the CPU: the fifo output is held in rxf_do
	rxf_rd <= 1'b0;
	if (!rxf_have && !rxf_empty && !rxf_rd && !rxf_clr) rxf_rd <= 1'b1;
	if (rxf_rd) rxf_have <= 1'b1;
	if (rd_go && a == 4'd0) begin
		if (rxf_have) rxf_have <= 1'b0;
		rx_lost <= 1'b0;
	end
	rxf_clr <= 1'b0;
	osd_s <= { osd_s[0], osd_reset };
	if (osd_s[1] != osd_s[0]) reset_req <= 1'b1;
	if (we && a == 4'd1) begin
		gpio0_o <= wd[0];
		rst_o <= wd[1];
		if (wd[2]) begin rxf_clr <= 1'b1; rxf_have <= 1'b0; rxf_rd <= 1'b0; end
		if (wd[3]) reset_req <= 1'b0;
		if (wd[31:16] != 16'd0) bit_t <= wd[31:16];
	end
end

// ------------------------------------------------------------------ tx

reg txf_rd = 1'b0;
wire txf_full, txf_empty;
wire [7:0] txf_do;
wire [6:0] txf_count;
kg_fifo #(.DW(8), .AW(6)) tx_fifo (
	.clk(clk), .reset(1'b0), .wr(we && a == 4'd0), .din(wd[7:0]), .full(txf_full),
	.rd(txf_rd), .dout(txf_do), .empty(txf_empty), .count(txf_count)
);
reg [15:0] tx_cnt = 16'd0;
reg [3:0] tx_bit = 4'd0;
reg [9:0] tx_sh = 10'h3ff;
reg tx_on = 1'b0, tx_load = 1'b0;
always @(posedge clk) begin
	txf_rd <= 1'b0;
	tx_load <= txf_rd;
	if (!tx_on && !txf_empty && !txf_rd && !tx_load) txf_rd <= 1'b1;
	if (tx_load) begin
		tx_sh <= { 1'b1, txf_do, 1'b0 };
		tx_on <= 1'b1;
		tx_bit <= 4'd0;
		tx_cnt <= 16'd0;
	end else if (tx_on) begin
		if (tx_cnt == 16'd0) begin
			uart_tx <= tx_sh[0];
			tx_sh <= { 1'b1, tx_sh[9:1] };
			tx_cnt <= bit_t - 16'd1;
			if (tx_bit == 4'd10) begin tx_on <= 1'b0; uart_tx <= 1'b1; end
			tx_bit <= tx_bit + 4'd1;
		end else
			tx_cnt <= tx_cnt - 16'd1;
	end
end

// ------------------------------------------------------------------ reads

always @(posedge clk) begin
	case (a)
		4'd0: rd <= { 21'd0, rx_lost, txf_full, rxf_have, rxf_do };
		4'd1: rd <= { 9'd0, reset_req, BOARD, 2'd0, tx_on | ~txf_empty | txf_rd | tx_load, rx_s[1],
		              4'd0, rxf_count + { 11'd0, rxf_have } };
		default: rd <= 32'd0;
	endcase
end

endmodule
