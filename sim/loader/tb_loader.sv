// SPDX-License-Identifier: GPL-3.0-or-later
// World Rally (Pocket) — the ROM loader as core_top.v has it, for tb_loader.cpp:
// pocket_rom_loader with agg23's data_loader, the SDRAM controller behind its
// 2:1 adapter, and sdram_model. One read port, for the bench to read the
// SDRAM back a line at a time once the file is in, as the board does.

`timescale 1ns/1ps
`default_nettype none

module tb_loader #(
    parameter int unsigned AW = 25
) (
    input  wire         clk_74a,
    input  wire         clk,            // 48 MHz
    input  wire         clk_fast,       // 96 MHz
    input  wire         rst,
    input  wire         bridge_wr,
    input  wire [31:0]  bridge_addr,
    input  wire [31:0]  bridge_wr_data,
    input  wire         allcomplete,
    output wire         mem_ready,
    output wire         dl_wr,
    output wire [24:1]  dl_addr,
    output wire [15:0]  dl_data,
    output wire         rom_loaded,
    output wire         overflow,
    output wire [31:0]  sum_words,      // wrally_romsum, a save state's sum
    output wire [31:0]  sum,
    input  wire         rd_req,
    input  wire [AW:1]  rd_addr,
    output wire         rd_ack,
    output wire [63:0]  rd_dout,
    output int unsigned violations
);

wire        wr_req, wr_ack;
wire [AW:1] wr_addr;
wire [15:0] wr_din;
wire [1:0]  wr_be;

pocket_rom_loader #(.SDR_AW(AW)) u_loader (
    .clk_74a(clk_74a), .bridge_wr(bridge_wr), .bridge_endian_little(1'b0),
    .bridge_addr(bridge_addr), .bridge_wr_data(bridge_wr_data),
    .clk(clk), .rst(rst), .mem_ready(mem_ready), .allcomplete_s(allcomplete),
    .wr_req(wr_req), .wr_addr(wr_addr), .wr_din(wr_din), .wr_be(wr_be), .wr_ack(wr_ack),
    .dl_wr(dl_wr), .dl_addr(dl_addr), .dl_data(dl_data),
    .rom_loaded(rom_loaded), .overflow(overflow)
);

wrally_romsum u_sum (
    .clk(clk), .dl_wr(dl_wr), .dl_addr(dl_addr), .dl_data(dl_data),
    .words(sum_words), .sum(sum)
);

// two ports, the fewest the controller takes; port 1 stands idle
wire [1:0]       f_req, f_ack, f_we, s_ack;
wire [1:0][AW:1] f_addr;
wire [1:0][63:0] f_dout, s_dout;
wire [1:0][15:0] f_din;
wire [1:0][1:0]  f_be;
wire             f_wr_req, f_wr_ack;
wire [AW:1]      f_wr_addr;
wire [15:0]      f_wr_din;
wire [1:0]       f_wr_be;
assign rd_ack  = s_ack[0];
assign rd_dout = s_dout[0];

kaneko_sdram_x2 #(.NP(2), .AW(AW)) u_x2 (
    .clk_fast(clk_fast),
    .s_req({1'b0, rd_req}), .s_addr({{AW{1'b0}}, rd_addr}),
    .s_we(2'b00), .s_din(32'd0), .s_be(4'b1111),
    .s_ack(s_ack), .s_dout(s_dout),
    .s_wr_req(wr_req), .s_wr_addr(wr_addr), .s_wr_din(wr_din), .s_wr_be(wr_be), .s_wr_ack(wr_ack),
    .f_req(f_req), .f_addr(f_addr), .f_ack(f_ack), .f_dout(f_dout),
    .f_we(f_we), .f_din(f_din), .f_be(f_be),
    .f_wr_req(f_wr_req), .f_wr_addr(f_wr_addr), .f_wr_din(f_wr_din),
    .f_wr_be(f_wr_be), .f_wr_ack(f_wr_ack)
);

wire        sd_cke, sd_cs_n, sd_ras_n, sd_cas_n, sd_we_n, sd_dq_oe;
wire [1:0]  sd_ba, sd_dqm;
wire [12:0] sd_a;
wire [15:0] sd_dq_o, sd_dq_i;

kaneko_sdram #(
    .COL_BITS(10), .NP(2), .T_REFI(700), .T_RC(11),
    .INIT_NOP(600), .URGENT(2'b00)       // the power-up wait, shortened
) u_ctrl (
    .clk(clk_fast), .rst_n(~rst), .ready(mem_ready),
    .rd_lat_sel(2'd3),                  // CL+3, the model's depth; the card's is CL+2
    .sd_cke(sd_cke), .sd_cs_n(sd_cs_n), .sd_ras_n(sd_ras_n), .sd_cas_n(sd_cas_n),
    .sd_we_n(sd_we_n), .sd_ba(sd_ba), .sd_a(sd_a), .sd_dqm(sd_dqm),
    .sd_dq_o(sd_dq_o), .sd_dq_oe(sd_dq_oe), .sd_dq_i(sd_dq_i),
    .wr_req(f_wr_req), .wr_addr(f_wr_addr), .wr_din(f_wr_din), .wr_be(f_wr_be), .wr_ack(f_wr_ack),
    .p_req(f_req), .p_we(f_we), .p_addr(f_addr), .p_din(f_din), .p_be(f_be),
    .p_dout(f_dout), .p_ack(f_ack),
    .dbg_req(), .dbg_grant()
);

sdram_model #(.COL_BITS(10), .T_REFI(750), .REFI_SLACK(9)) u_dram (
    .clk(clk_fast), .cke(sd_cke), .cs_n(sd_cs_n), .ras_n(sd_ras_n),
    .cas_n(sd_cas_n), .we_n(sd_we_n), .ba(sd_ba), .a(sd_a),
    .dqm(sd_dqm), .dq_i(sd_dq_o), .dq_oe_i(sd_dq_oe),
    .dq_o(sd_dq_i), .dq_oe_o(),
    .violations(violations), .v_flags(),
    .reads_served(), .writes_served()
);

endmodule

`default_nettype wire
