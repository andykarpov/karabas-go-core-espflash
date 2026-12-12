`timescale 1ns / 1ps
`default_nettype none
/*
 ef_img.v

 The firmware bundle of ESP Flash (docs/PLAN.md, roms/esp.bin) in the SRAM of the board (two 2M x 8 chips = one
 2M x 16, 10 ns, asynchronous; MD[7:0] / MWR_N[0] / MRD_N[0] the low byte = the even byte address). On clk (clk_cpu,
 75 MHz). The pin timing of menu_sram.v (karabas-go-core-menu): MA / MD / the strobes from IOB flip-flops; a
 halfword read in two clocks (MD taken at the end of the second), a byte write in three (/WE of its lane low for
 the middle one, address and data held a clock around it).

 Loader side (kg_mcu2 LD_*, kind 0, byte addresses 0x400000..0x7FFFFF of espflash.kg, already decoded by ef_soc):
 ld_wr with ld_addr[21:0] / ld_data writes one byte; ld_ready is low until it is in (CAPS bit 4 of kg_mcu2: the
 core drives LD_READY). The CPU is held in reset while anything loads: the two sides never meet.

 CPU side, MMIO 0x80000900.. of ef_soc (a = word offset):
   0 W  ADDR: the byte address (bits 21..2) of the next word; the word is fetched at once
     R  bit 31 the fetch runs (DATA is not ready yet), bits 21..2 the address of the word DATA holds
   1 R  DATA: the 32-bit little endian word at ADDR; the read moves ADDR on by 4 and fetches the next word
        (about 6 clocks: read ADDR bit 31 before DATA when the reads come faster)
*/
module ef_img (
	input wire clk,
	// loader
	input wire ld_wr,
	input wire [21:0] ld_addr,
	input wire [7:0] ld_data,
	output wire ld_ready,
	// the bus of ef_soc
	input wire we,
	input wire [3:0] a,
	input wire [31:0] wd,
	output reg [31:0] rd = 32'd0,
	input wire rd_go,
	// pins (the top makes the tristate of MD)
	output wire [20:0] MA,
	input wire [15:0] MD_I,
	output wire [15:0] MD_O,
	output wire [15:0] MD_OE_N,
	output wire [1:0] MWR_N,
	output wire [1:0] MRD_N
);

(* IOB = "TRUE" *) reg [20:0] ma_r = 21'd0;
(* IOB = "TRUE" *) reg [1:0] mwr_r = 2'b11;
(* IOB = "TRUE" *) reg [1:0] mrd_r = 2'b11;
(* IOB = "TRUE" *) reg [15:0] md_out = 16'd0;
(* IOB = "TRUE", equivalent_register_removal = "no" *) reg [15:0] md_oe_n = 16'hFFFF;
(* IOB = "TRUE" *) reg [15:0] md_in = 16'd0;
assign MA = ma_r;
assign MWR_N = mwr_r;
assign MRD_N = mrd_r;
assign MD_O = md_out;
assign MD_OE_N = md_oe_n;

reg ld_pend = 1'b0;
reg [21:0] ld_a = 22'd0;
reg [7:0] ld_d = 8'd0;
assign ld_ready = ~ld_pend;

reg [21:2] addr = 20'd0;          // the word in data (or being fetched)
reg [31:0] data = 32'd0;
reg fetch = 1'b0;                 // a fetch of addr is asked / runs
reg [3:0] st = 4'd0;              // 0 idle; 1..3 a byte write; 4..7 a word read
reg [15:0] lo = 16'd0;

always @(posedge clk) begin
	md_in <= MD_I;
	if (ld_wr && !ld_pend) begin ld_pend <= 1'b1; ld_a <= ld_addr; ld_d <= ld_data; end
	if (we && a == 4'd0) begin addr <= wd[21:2]; fetch <= 1'b1; end
	if (rd_go && a == 4'd1) begin addr <= addr + 20'd1; fetch <= 1'b1; end
	case (st)
		4'd0: begin
			mrd_r <= 2'b11;
			mwr_r <= 2'b11;
			md_oe_n <= 16'hFFFF;
			if (ld_pend) begin
				ma_r <= ld_a[21:1];
				md_out <= { ld_d, ld_d };
				md_oe_n <= 16'h0000;
				st <= 4'd1;
			end else if (fetch && !(we && a == 4'd0) && !(rd_go && a == 4'd1)) begin
				fetch <= 1'b0;
				ma_r <= { addr, 1'b0 };
				mrd_r <= 2'b00;
				st <= 4'd4;
			end
		end
		// a byte write: /WE of the lane low for one clock
		4'd1: begin mwr_r <= ld_a[0] ? 2'b01 : 2'b10; st <= 4'd2; end
		4'd2: begin mwr_r <= 2'b11; st <= 4'd3; end
		4'd3: begin md_oe_n <= 16'hFFFF; ld_pend <= 1'b0; st <= 4'd0; end
		// a word read: the low halfword (two clocks), then the high one
		4'd4: st <= 4'd5;
		4'd5: begin ma_r <= { addr, 1'b1 }; st <= 4'd6; end        // md_in takes the low halfword now
		4'd6: begin lo <= md_in; st <= 4'd7; end
		4'd7: st <= 4'd8;
		4'd8: begin
			mrd_r <= 2'b11;
			if (!fetch) data <= { md_in, lo };                    // a newer ADDR / DATA asked meanwhile: fetch again
			st <= 4'd0;
		end
		default: st <= 4'd0;
	endcase
end

wire busy = fetch | (st >= 4'd4);
always @(posedge clk) begin
	case (a)
		4'd0: rd <= { busy, 9'd0, addr, 2'd0 };
		4'd1: rd <= data;
		default: rd <= 32'd0;
	endcase
end

endmodule
