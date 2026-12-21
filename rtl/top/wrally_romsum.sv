// SPDX-License-Identifier: GPL-3.0-or-later
// World Rally (Pocket) — the ROM image's sum, for a save state's header.
//
// Taken from the loader's words as they go to SDRAM. Two kinds of file leave
// the same SDRAM for a set, but bring the graphics in different orders
// (pocket_rom_loader.sv), so the sum must not depend on the order: each word
// is multiplied by its own odd address and the products are added up. Two
// words d1, d2 at a1, a2 changed over would move it by (d1 - d2)(a1 - a2) * 2.

`timescale 1ns/1ps
`default_nettype none

module wrally_romsum (
    input  wire        clk,
    input  wire        dl_wr,
    input  wire [24:1] dl_addr,
    input  wire [15:0] dl_data,
    output reg  [31:0] words /*verilator public_flat_rw*/,
    output reg  [31:0] sum   /*verilator public_flat_rw*/
);

    // from configuration: the ROM is loaded once
    initial begin words = 32'd0; sum = 32'd0; end

    reg         v1 = 1'b0, v2 = 1'b0;
    reg  [15:0] d1 = 16'd0;
    reg  [24:0] a1 = 25'd0;
    reg  [40:0] p2 = 41'd0;
    always @(posedge clk) begin
        v1 <= dl_wr;
        d1 <= dl_data;
        a1 <= {dl_addr, 1'b1};
        v2 <= v1;
        p2 <= d1 * a1;
        if (v2) begin
            words <= words + 32'd1;
            sum   <= sum + p2[31:0];
        end
    end

endmodule

`default_nettype wire
