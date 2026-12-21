// SPDX-License-Identifier: GPL-3.0-or-later
// World Rally (Pocket) — save states.
//
// The board is stopped at a clean point in vertical blank and read out, or
// written and let go, and from the clock each lets go the two are the same.
// After the Great 1000 Miles Rally core's kaneko_state.
//
// THE CLEAN POINT. The 68000, the DS5002FP, the OKI and IRQ 6's count all run
// on board time (wrally_cpu_clk), so stopping it stops them together, and
// none is ever held back to wait for another. In vblank (lines 234-256), with
// the OKI in the quiet part of its sample and nothing queued, the engine takes
// a clock in which the 68000 has an instruction's first microword latched, its
// phi1 not yet given and its bus quiet, and holds board time a few clocks
// there, as a ROM wait does, to look at the rest: the 68000 not in STOP with an
// interrupt coming, and the DS5002's microword taking nothing from a memory. If
// it is not so, board time goes on and makes the clocks up; if it is, that
// is the point. (Waiting for both CPUs to begin an instruction in one tick
// would be for ever: the 68000's take an even number, the DS5002's twelves.)
// A run that saved is the run that never did, some whole frames late. Under
// the freeze the 68000, parked, has ten clocks alone to settle its bus and its
// interrupt inputs; ten, so its E clock comes back to where it was. The video
// runs on. A save or a load lets go in the one clock of a frame in which the
// raster is back at the place of the freeze, a vblank or more later, when all
// that draws has gone round on the same memories.
//
// THE WINDOW. ss_addr is a word of the file (its byte offset / 2). ss_rd puts
// that word on ss_do within SS_CLOCKS clocks, ss_wr writes ss_di there; one at
// a time, SS_CLOCKS apart at the fastest. ss_save asks for a clean point;
// ss_status says 0 running, 1 busy, 2 ok (frozen, or a load restored and
// waiting to let go), 3 error. ss_go ends a save's read-out, or a load's
// writes. A load starts by itself: words 0 to 15 written while running are
// the header, and if words 0 to 11 match this board and its ROM the board
// stops at word 15 for the rest (ss_loading); if not, nothing is touched and
// ss_refused says so. A load that fails after that leaves the board stopped
// with part of a state in it: it must be reset, and this with it.
//
// THE FILE, 64 KB (byte offsets; memories in the 68000's byte order):
//   0000 header            0040 the board's words     0080 the 68000
//   0100 the DS5002FP      0180 its internal RAM      0200 the OKI's chain
//   0280 the scroll registers                         1000 sprite RAM
//   4000 VRAM (decrypted)  8000 palette               C000 work RAM
// The memories are read and written at their 68000 addresses with bus cycles
// of this module's own (ss_bus), so no RAM is touched for this.
//
// THE 68000 (fx68k with tools/patches/fx68k-state.patch) is put back this
// way: held in extReset with its clock run alone a while, its registers
// through the register file's port, let out of reset with the reset vectors
// answered from the state (the saved SSP, and the PC less the prefetch's 2,
// less 6 in STOP's loop), parked at the reset's dispatch where the exception
// latches and SR are set, let go to the boundary and parked again, and there
// the SR, the latches, inl, intPend, prevNmi, Tpend, tState, eCntr and rVma
// loaded.

`timescale 1ns/1ps
`default_nettype none

module wrally_state #(
    parameter [15:0] CORE_VER_HI = 16'h0101,   // 1.1.0
    parameter [15:0] CORE_VER_LO = 16'h0000
)(
    input  wire        clk,
    input  wire        rst,             // power-up's, until the ROM is in, and after a failed load
    input  wire [3:0]  game,

    // ---- the window
    input  wire        ss_save,
    input  wire        ss_go,
    output wire [1:0]  ss_status,
    output wire        ss_loading,      // a load: the header matched, until it lets go
    output reg         ss_refused,      // the last header didn't match
    input  wire [14:0] ss_addr,
    input  wire        ss_rd,
    output reg  [15:0] ss_do,
    input  wire        ss_wr,
    input  wire [15:0] ss_di,

    // ---- the ROM image's sum (wrally_romsum)
    input  wire [31:0] rom_words,
    input  wire [31:0] rom_sum,

    // ---- the raster
    input  wire        ce_pix,
    input  wire [8:0]  vcnt,
    input  wire [9:0]  hcnt,

    // ---- board time
    input  wire        paused,
    input  wire        irq_run,          // IRQ 6 has come once
    output wire        ss_stop,          // this clock's phi1 held back, and from the next
    output reg         ss_hold,          // all of board time
    output reg         ss_freeze,
    output reg         ss_cinval,        // (let-go) the program's line forgotten, in both runs

    // ---- the 68000
    output reg         ss_park68,
    output reg         ss_parkdisp68,
    output reg         ss_rst68,
    output reg         ss_run68,
    input  wire        fx_point,
    input  wire        fx_atstart,
    input  wire        fx_atdisp,
    input  wire        fx_busidle,
    input  wire [9:0]  fx_uaddr,
    input  wire [31:0] fx_regq,
    input  wire [31:0] fx_pc,
    input  wire [15:0] fx_sr,
    input  wire [15:0] fx_misc,
    input  wire [15:0] fx_grpdisp,
    input  wire [15:0] fx_clk,
    output wire [4:0]  fx_rega,
    output wire        fx_regwe,
    output wire [31:0] fx_regd,
    output reg         fx_srwe, fx_miscwe, fx_grpwe, fx_clkwe,
    output reg  [15:0] fx_srd, fx_miscd, fx_grpd, fx_clkd,
    output reg         ss_vec,
    output reg  [31:0] ss_vec_sp,
    output reg  [31:0] ss_vec_pc,
    input  wire        cpu_asn,
    input  wire        cpu_vec3,         // its address is word 3 (the reset PC's low word)
    input  wire        cpu_ipl6,

    // ---- the DS5002FP: its chain, 23 words, and its internal RAM
    input  wire        mcu_safe,
    output wire        mcu_sh,
    output wire [15:0] mcu_di,
    input  wire [15:0] mcu_do,
    output wire        mcu_ram,
    output wire        mcu_ram_we,
    output wire [6:0]  mcu_ram_a,
    output wire [7:0]  mcu_ram_d,
    input  wire [7:0]  mcu_ram_q,

    // ---- the OKI
    input  wire        oki_quiet,
    input  wire        oki_ctl_quiet,
    output reg         oki_clr,
    output reg         oki_scan,
    output wire        oki_gsh,
    output wire        oki_gi,
    input  wire        oki_go,

    // ---- the bus, as the 68000 drives it (word cycles)
    output reg         ss_bus,
    output reg         ss_as,
    output reg  [23:1] ss_a,
    output reg  [15:0] ss_d,
    output reg         ss_rw,
    input  wire [15:0] bus_q,

    // ---- the board's words 2-13, read and written by the top
    input  wire [223:0] aux_q,           // word i at [i*16 +: 16]; 0 and 1 are this module's
    output wire        aux_we,
    output wire [3:0]  aux_i,
    output wire [15:0] aux_d
);

    localparam int SS_CLOCKS = 20;
    localparam [31:0] SS_START_PC = 32'd2;
    localparam [31:0] SS_STOP_PC  = 32'd6;
    localparam  [9:0] SS_STOP_UA  = 10'h3A2;
    localparam  [8:0] CHAIN_BITS  = 9'd505;         // 31 words and 9 bits
    localparam  [4:0] MCU_WORDS   = 5'd23;
    localparam  [8:0] V_FIRST = 9'd234, V_AFTER = 9'd257, V_BLANK = 9'd232;

    typedef enum logic [3:0] {
        E_RUN, E_SEEK, E_TRY, E_FROZEN, E_UNSCAN, E_WAIT,
        E_LSTOP, E_LOADING, E_R0, E_R1, E_R2, E_R3, E_R4, E_LERR
    } est_t;
    est_t st;

    // ================================================================ the raster
    logic [2:0]  px;                // clocks since the dot began
    always_ff @(posedge clk) px <= ce_pix ? 3'd0 : px + 3'd1;
    wire vb_start  = ce_pix && hcnt == 10'd0 && vcnt == V_BLANK;
    wire win_end   = ce_pix && hcnt == 10'd0 && vcnt == V_AFTER;
    /* verilator lint_off PROCASSINIT */
    logic [31:0] frames = '0;
    /* verilator lint_on PROCASSINIT */
    always_ff @(posedge clk) if (vb_start) frames <= frames + 32'd1;

    // ================================================================ the clean point
    // seek_ok is a clock old, so it only picks the moments worth a hold; with
    // board time held everything it looks at stands, and is looked at again.
    // One that didn't fit is let go by (`passed`) until the 68000 has moved off
    // it: held again as soon as the hold drops, it would stand there, no better,
    // until the window closed.
    wire  stopirq = fx_uaddr == SS_STOP_UA && (fx_misc[1] || (cpu_ipl6 && fx_sr[10:8] < 3'd6));
    logic seek_ok;
    always_ff @(posedge clk)
        seek_ok <= vcnt >= V_FIRST && vcnt < V_AFTER && irq_run && !paused &&
                   oki_quiet;
    logic passed;
    assign ss_stop = st == E_SEEK && seek_ok && fx_point && !passed;

    // ================================================================ regions
    logic        rd_busy, wr_busy;
    logic [4:0]  e_cnt;
    logic [14:0] e_a;
    logic [15:0] e_wd;

    wire [14:0] ea = e_a;
    wire in_hdr   = ea < 15'h20;
    wire in_aux   = ea >= 15'h20   && ea < 15'h30;
    wire in_68k   = ea >= 15'h40   && ea < 15'h80;
    wire in_mcu   = ea >= 15'h80   && ea < 15'h80 + 15'(MCU_WORDS);
    wire in_iram  = ea >= 15'hC0   && ea < 15'h100;
    wire in_chain = ea >= 15'h100  && ea < 15'h120;
    wire in_vreg  = ea >= 15'h140  && ea < 15'h144;
    wire in_spr   = ea[14:11] == 4'h1;                // 4 KB
    wire in_vram  = ea[14:13] == 2'd1;                // 16 KB each
    wire in_pal   = ea[14:13] == 2'd2;
    wire in_wram  = ea[14:13] == 2'd3;
    wire last_chain = ea == 15'h11F;

    wire e_bus = in_vreg | in_spr | in_vram | in_pal | in_wram;
    logic [23:1] e_bus_a;
    always_comb begin
        e_bus_a = '0;
        if (in_vreg) e_bus_a = {21'h021000, ea[1:0]};           // 108000
        if (in_spr)  e_bus_a = {12'h440, ea[10:0]};             // 440000
        if (in_vram) e_bus_a = {10'b0001_0000_00, ea[12:0]};    // 100000
        if (in_pal)  e_bus_a = {10'b0010_0000_00, ea[12:0]};    // 200000
        if (in_wram) e_bus_a = {10'b1111_1110_11, ea[12:0]};    // FEC000
    end

    // ================================================================ the chains
    logic [8:0]  ch_pos;          // the OKI's: bits moved, mod 505
    logic [4:0]  mc_pos;          // the DS5002's: words moved, mod 23
    logic        ch_done, mc_done; // (a load) each one's last word written
    logic [15:0] rd_sh, mc_q;
    logic [1:0]  un_div;          // the DS5002's registers want two clocks between moves
    wire un_chain = st == E_UNSCAN && ch_pos != 9'd0;
    wire un_mcu   = st == E_UNSCAN && mc_pos != 5'd0 && un_div == 2'd3;
    wire ch_move  = (rd_busy | wr_busy) && in_chain && e_cnt >= 5'd1 && e_cnt <= (last_chain ? 5'd9 : 5'd16);
    assign oki_gsh = ch_move || un_chain;
    assign oki_gi  = (wr_busy && in_chain) ? e_wd[4'(5'd16 - e_cnt)] : oki_go;
    assign mcu_sh  = ((rd_busy | wr_busy) && in_mcu && e_cnt == 5'd8) || un_mcu;
    assign mcu_di  = (wr_busy && in_mcu) ? e_wd : mcu_do;

    // ================================================================ the internal RAM, the 68000's port, the board's words
    // the even address is the file's first byte: 2 clocks in 8 write it
    assign mcu_ram    = (rd_busy | wr_busy) && in_iram;
    assign mcu_ram_a  = {ea[5:0], e_cnt[4] | e_cnt[3]};
    assign mcu_ram_we = wr_busy && in_iram && e_cnt[4] == 1'b0 && e_cnt[2:0] == 3'd2;
    assign mcu_ram_d  = e_cnt[3] ? e_wd[7:0] : e_wd[15:8];
    logic [7:0] ir_hi;

    logic [15:0] st_reghi;
    assign fx_rega  = ea[5:1];
    assign fx_regd  = {st_reghi, e_wd};
    assign fx_regwe = wr_busy && in_68k && e_cnt == 5'd0 && ea[5:0] < 6'h22 && ea[0];

    assign aux_we = wr_busy && in_aux && e_cnt == 5'd0;
    assign aux_i  = ea[3:0];
    assign aux_d  = e_wd;

    // ================================================================ staging
    logic [8:0]  sv_v;            // the raster at the freeze
    logic [9:0]  sv_h;
    logic [2:0]  sv_px;
    logic        sv_stop;         // the 68000 was in STOP's loop
    logic [31:0] st_pc;
    logic [15:0] st_sr, st_misc, st_grpd, st_clk;
    wire at_place = vcnt == sv_v && hcnt == sv_h && px == sv_px;

    // ================================================================ the header
    logic [15:0] hdr_word;
    always_comb
        case (ea[4:0])
            5'd0:  hdr_word = 16'h5752;                 // "WRLS"
            5'd1:  hdr_word = 16'h4C53;
            5'd2:  hdr_word = 16'h0001;                 // the format's version
            5'd3:  hdr_word = {12'd0, game};
            5'd4:  hdr_word = 16'h0001;                 // its size, 0x10000
            5'd5:  hdr_word = 16'h0000;
            5'd6:  hdr_word = rom_words[31:16];
            5'd7:  hdr_word = rom_words[15:0];
            5'd8:  hdr_word = rom_sum[31:16];
            5'd9:  hdr_word = rom_sum[15:0];
            5'd12: hdr_word = CORE_VER_HI;              // the core's version: not checked
            5'd13: hdr_word = CORE_VER_LO;
            5'd14: hdr_word = frames[31:16];            // the frame since power-on: not checked
            5'd15: hdr_word = frames[15:0];
            default: hdr_word = 16'h0000;
        endcase
    logic       ld_bad;           // a load's header, as it comes

    logic        err;
    logic [6:0]  tries;
    logic [7:0]  cnt;
    logic        retry, vb_seen, loaded, okiseek, vec3_seen;
    logic [17:0] wait_t;
    wire ready = st == E_FROZEN && cnt >= 8'd32;

    assign ss_status = err ? 2'd3 : st == E_RUN ? 2'd0 : (ready || st == E_WAIT) ? 2'd2 : 2'd1;
    assign ss_loading = loaded || (st >= E_LSTOP);

    // ================================================================ the engine
    always_ff @(posedge clk) begin
        // pulses
        fx_srwe <= 1'b0; fx_miscwe <= 1'b0; fx_grpwe <= 1'b0; fx_clkwe <= 1'b0;
        ss_cinval <= 1'b0; oki_clr <= 1'b0;

        // ---- a word at a time
        if (ss_rd && ready) begin
            rd_busy <= 1'b1; e_a <= ss_addr; e_cnt <= '0;
            if (rd_busy || wr_busy) err <= 1'b1;
        end else if (ss_wr && ((st == E_RUN && ss_addr < 15'd16) || st == E_LSTOP || st == E_LOADING)) begin
            wr_busy <= 1'b1; e_a <= ss_addr; e_wd <= ss_di; e_cnt <= '0;
            if (rd_busy || wr_busy) err <= 1'b1;
        end else if (rd_busy | wr_busy) begin
            e_cnt <= e_cnt + 5'd1;
            if (e_cnt == 5'(SS_CLOCKS - 2)) begin rd_busy <= 1'b0; wr_busy <= 1'b0; end
        end
        // the chains move as they are read or written: only in order
        if ((rd_busy | wr_busy) && e_cnt == 5'd0) begin
            if (in_chain && {ea[4:0], 4'd0} != ch_pos) err <= 1'b1;
            if (in_mcu   && ea[4:0] != mc_pos)         err <= 1'b1;
            if (in_chain && wr_busy && !oki_scan)      err <= 1'b1;
        end

        if (oki_gsh) ch_pos <= (ch_pos == CHAIN_BITS - 9'd1) ? 9'd0 : ch_pos + 9'd1;
        if (mcu_sh)  mc_pos <= (mc_pos == MCU_WORDS - 5'd1) ? 5'd0 : mc_pos + 5'd1;
        un_div <= st == E_UNSCAN ? un_div + 2'd1 : 2'd0;
        if (rd_busy && ch_move) rd_sh <= {rd_sh[14:0], oki_go};
        if (e_cnt == 5'd7) begin mc_q <= mcu_do; ir_hi <= mcu_ram_q; end

        // ---- a bus cycle: the address a clock ahead of the strobes
        if ((rd_busy | wr_busy) && e_bus) case (e_cnt)
            5'd0: begin ss_bus <= 1'b1; ss_a <= e_bus_a; ss_d <= e_wd; ss_rw <= rd_busy; end
            5'd1: ss_as  <= 1'b1;
            5'd7: ss_as  <= 1'b0;
            5'd9: ss_bus <= 1'b0;
            default: ;
        endcase

        // ---- what a read gives
        if (rd_busy && in_hdr && e_cnt == 5'd1) ss_do <= hdr_word;
        if (rd_busy && e_bus  && e_cnt == 5'd7) ss_do <= bus_q;
        if (rd_busy && !in_hdr && !e_bus && e_cnt == 5'(SS_CLOCKS - 3)) begin
            ss_do <= 16'h0000;
            if (in_aux) case (ea[3:0])
                4'd0:    ss_do <= {7'd0, sv_v};
                4'd1:    ss_do <= {1'd0, sv_px, 2'd0, sv_h};
                4'd14, 4'd15: ;
                default: ss_do <= aux_q[ea[3:0]*16 +: 16];
            endcase
            if (in_68k) begin
                if (ea[5:0] < 6'h22) ss_do <= ea[0] ? fx_regq[15:0] : fx_regq[31:16];
                else case (ea[5:0])
                    6'h22: ss_do <= fx_pc[31:16];
                    6'h23: ss_do <= fx_pc[15:0];
                    6'h24: ss_do <= fx_sr;
                    6'h25: ss_do <= fx_misc;
                    6'h26: ss_do <= fx_grpdisp;
                    6'h27: ss_do <= fx_clk;
                    6'h28: ss_do <= {15'd0, sv_stop};
                    6'h29: ss_do <= {6'd0, fx_uaddr};      // (to read, not loaded)
                    default: ;
                endcase
            end
            if (in_mcu)   ss_do <= mc_q;
            if (in_iram)  ss_do <= {ir_hi, mcu_ram_q};
            if (in_chain) ss_do <= last_chain ? {rd_sh[8:0], 7'd0} : rd_sh;
        end

        // ---- what a write does
        if (wr_busy && e_cnt == 5'd0) begin
            if (in_hdr && st == E_RUN) begin
                if (ea == 15'd0) begin ld_bad <= (e_wd != hdr_word); ss_refused <= 1'b0; err <= 1'b0; end
                else if (ea < 15'd12) begin if (e_wd != hdr_word) ld_bad <= 1'b1; end
                else if (ea == 15'd15) begin
                    if (!ld_bad) begin
                        // the header fits: the board stops for the state
                        ss_freeze <= 1'b1; ss_rst68 <= 1'b1;
                        ss_park68 <= 1'b0; ss_parkdisp68 <= 1'b0; loaded <= 1'b0;
                        ch_done <= 1'b0; mc_done <= 1'b0; okiseek <= 1'b1; oki_scan <= 1'b0;
                        cnt <= '0; st <= E_LSTOP;
                    end else ss_refused <= 1'b1;
                    ld_bad <= 1'b1;
                end
            end
            if (in_aux) case (ea[3:0])
                4'd0: sv_v <= e_wd[8:0];
                4'd1: {sv_px, sv_h} <= {e_wd[14:12], e_wd[9:0]};
                default: ;
            endcase
            if (in_68k) begin
                if (ea[5:0] < 6'h22 && !ea[0]) st_reghi <= e_wd;
                if (ea[5:0] == 6'h21) ss_vec_sp <= {st_reghi, e_wd};
                case (ea[5:0])
                    6'h22: st_pc[31:16] <= e_wd;
                    6'h23: st_pc[15:0]  <= e_wd;
                    6'h24: st_sr   <= e_wd;
                    6'h25: st_misc <= e_wd;
                    6'h26: st_grpd <= e_wd;
                    6'h27: st_clk  <= e_wd;
                    6'h28: sv_stop <= e_wd[0];
                    default: ;
                endcase
            end
            if (in_chain && last_chain) ch_done <= 1'b1;
            if (in_mcu && ea[4:0] == MCU_WORDS - 5'd1) mc_done <= 1'b1;
        end

        // ---- the OKI on a load: a phrase lookup it had begun ends, then the scan
        if (okiseek && st == E_LOADING && oki_ctl_quiet) begin
            okiseek <= 1'b0; oki_scan <= 1'b1; ch_pos <= '0;
        end

        // ---- the 68000's reset vectors: done when the read of word 3 ends
        if (ss_vec && !cpu_asn && cpu_vec3) vec3_seen <= 1'b1;
        if (ss_vec && vec3_seen && cpu_asn) begin ss_vec <= 1'b0; vec3_seen <= 1'b0; end

        // ---- where it is
        if (!fx_point) passed <= 1'b0;
        case (st)
        E_RUN:
            if (ss_save) begin
                err <= 1'b0; tries <= '0; loaded <= 1'b0; st <= E_SEEK;
            end

        E_SEEK:
            if (ss_stop) begin ss_hold <= 1'b1; cnt <= '0; st <= E_TRY; end
            else if (win_end) begin
                tries <= tries + 7'd1;
                if (tries == 7'd119) begin err <= 1'b1; st <= E_RUN; end
            end

        E_TRY: begin
            cnt <= cnt + 8'd1;
            if (cnt == 8'd5) begin
                ss_hold <= 1'b0;
                if (fx_point && seek_ok && mcu_safe && !stopirq) begin
                    ss_freeze <= 1'b1; ss_park68 <= 1'b1;
                    sv_v <= vcnt; sv_h <= hcnt; sv_px <= px;
                    sv_stop <= fx_uaddr == SS_STOP_UA;
                    ch_pos <= '0; mc_pos <= '0; cnt <= '0; st <= E_FROZEN;
                end else begin passed <= 1'b1; st <= E_SEEK; end
            end
        end

        E_FROZEN: begin
            // ten clocks for the 68000 alone (a phi a clock), the OKI in its
            // scan; readable from 32
            if (cnt < 8'd32) cnt <= cnt + 8'd1;
            if (cnt == 8'd3)  ss_run68 <= 1'b1;
            if (cnt == 8'd23) ss_run68 <= 1'b0;
            if (cnt == 8'd8)  oki_scan <= 1'b1;
            if (ss_go && !rd_busy && ready) st <= E_UNSCAN;
        end

        E_UNSCAN:
            if (ch_pos == 9'd0 && mc_pos == 5'd0) begin
                vb_seen <= 1'b0; st <= E_WAIT;
            end

        E_WAIT:
            if (ss_save) begin
                // a save before a load has let go: the state as it was written
                ch_pos <= '0; mc_pos <= '0; cnt <= 8'd24; st <= E_FROZEN;
            end else begin
                if (vb_start) vb_seen <= 1'b1;
                if (vb_seen && at_place) begin
                    // let go, all in one clock
                    ss_freeze <= 1'b0; ss_park68 <= 1'b0; oki_scan <= 1'b0; ss_cinval <= 1'b1;
                    loaded <= 1'b0; st <= E_RUN;
                end
            end

        // ---------------------------------------------------------- a load
        E_LSTOP: begin
            // the 68000's clock run in its reset a while before its registers
            // are written: fx68k clears its bus cycle's latches only on its
            // enables, and the nanocode latched for the microword the reset
            // cut short writes a register on the first T3.
            cnt <= cnt + 8'd1;
            if (cnt == 8'd2)   ss_run68 <= 1'b1;
            if (cnt == 8'd4)   oki_clr <= 1'b1;
            if (cnt == 8'd200) ss_run68 <= 1'b0;
            if (cnt == 8'd210) begin ch_pos <= '0; mc_pos <= '0; st <= E_LOADING; end
        end

        E_LOADING:
            if (ss_go && !wr_busy) begin
                // the chains not all written: no state to go on from
                if (err || ch_pos != 9'd0 || mc_pos != 5'd0 || !ch_done || !mc_done || okiseek) begin
                    err <= 1'b1; st <= E_LERR;
                end else begin cnt <= '0; st <= E_R0; end
            end

        E_R0: begin
            cnt <= cnt + 8'd1;
            if (cnt == 8'd0) ss_run68 <= 1'b1;
            if (cnt == 8'd8) begin
                // out of its reset, alone, to the dispatch the state was saved after
                ss_rst68 <= 1'b0; ss_parkdisp68 <= 1'b1; ss_vec <= 1'b1; vec3_seen <= 1'b0;
                ss_vec_pc <= st_pc - (sv_stop ? SS_STOP_PC : SS_START_PC);
                wait_t <= '0; st <= E_R1;
            end
        end

        E_R1: begin
            wait_t <= wait_t + 18'd1;
            if (fx_atdisp && !ss_vec) begin ss_run68 <= 1'b0; cnt <= '0; st <= E_R2; end
            else if (&wait_t) begin err <= 1'b1; st <= E_LERR; end
        end

        E_R2: begin
            // the decision its dispatch takes, and the SR
            cnt <= cnt + 8'd1;
            if (cnt == 8'd6) begin fx_grpwe <= 1'b1; fx_grpd <= st_grpd; fx_srwe <= 1'b1; fx_srd <= st_sr; end
            if (cnt == 8'd9) begin
                ss_parkdisp68 <= 1'b0; ss_park68 <= 1'b1; ss_run68 <= 1'b1; retry <= 1'b0;
                wait_t <= '0; st <= E_R3;
            end
        end

        E_R3: begin
            wait_t <= wait_t + 18'd1;
            // (in STOP, round its loop until the PC is the saved one)
            if (retry) begin
                if (!fx_atstart) begin retry <= 1'b0; ss_park68 <= 1'b1; end
            end else if (fx_atstart && fx_busidle && cpu_asn && ss_park68) begin
                if (fx_pc == st_pc) begin ss_run68 <= 1'b0; cnt <= '0; st <= E_R4; end
                else begin retry <= 1'b1; ss_park68 <= 1'b0; end
            end
            if (&wait_t) begin err <= 1'b1; st <= E_LERR; end
        end

        E_R4: begin
            // parked at its boundary, its clock stopped: what it holds there
            cnt <= cnt + 8'd1;
            if (cnt == 8'd6) begin
                fx_srwe <= 1'b1;   fx_srd <= st_sr;
                fx_miscwe <= 1'b1; fx_miscd <= st_misc;
                fx_grpwe <= 1'b1;  fx_grpd <= {5'd0, st_misc[15:5]};
                fx_clkwe <= 1'b1;  fx_clkd <= st_clk;
            end
            if (cnt == 8'd9) begin loaded <= 1'b1; vb_seen <= 1'b0; st <= E_WAIT; end
        end

        E_LERR: begin ss_run68 <= 1'b0; ss_vec <= 1'b0; end     // until the reset

        default: st <= E_RUN;
        endcase

        if (rst) begin
            st <= E_RUN; err <= 1'b0; ld_bad <= 1'b1; ss_refused <= 1'b0;
            rd_busy <= 1'b0; wr_busy <= 1'b0; ss_bus <= 1'b0; ss_as <= 1'b0;
            ss_freeze <= 1'b0; ss_hold <= 1'b0; oki_scan <= 1'b0; oki_clr <= 1'b0;
            ss_park68 <= 1'b0; ss_parkdisp68 <= 1'b0; ss_rst68 <= 1'b0; ss_run68 <= 1'b0;
            ss_vec <= 1'b0; vec3_seen <= 1'b0; okiseek <= 1'b0; loaded <= 1'b0; retry <= 1'b0;
            passed <= 1'b0;
            ch_pos <= '0; mc_pos <= '0; ch_done <= 1'b0; mc_done <= 1'b0; ss_cinval <= 1'b0;
        end
    end

endmodule

`default_nettype wire
