// SPDX-License-Identifier: GPL-3.0-or-later
// World Rally (Pocket) — whole-board harness, after World Rally 2 Pocket's.
//
//   tb_wrally <set.rom> <frames> <outdir> [dump frames, comma list]
//       [--rom-lat N] [--trace file] [--trace-count N] [--trace-from F]
//       [--mcu-trace file] [--data-only] [--inputs plan.txt] [--dsw hex]
//       [--release N] [--gen-dir dir] [--ticks file] [--audio file]
//       [--wlog file] [--late-log file] [--mem-dump frames] [--scene dumpdir]
//
// Hosts wrally_board the way the Pocket shell does, with a behavioural
// SDRAM: the .rom image on five independent line ports, fixed latency
// (--rom-lat, 48 MHz clocks). Optimistic: no contention, no refresh. It
// answers "does the board work", not "does it fit the bandwidth". Built
// with SDR=real (sim/wrally/build.sh), the shell's own controller times the
// lines instead (sim/wrally/sdr_timing.sv: kaneko_sdram_x2, kaneko_sdram,
// sdram_model, the read-back port asking once a frame) and --rom-lat is
// ignored; the data still comes from the image.
//
// The loader snoop is fed the ds5002 slot before reset is released, as the
// Pocket's loader passes it. The CPUs are then released --release clocks
// after the video's vblank (default 0): IRQ 6 is the board's own, counted
// in 68000 clocks from reset (IRQ_FIRST in sim/wrally/build.sh), so this
// only places the picture against it.
//
// --trace writes the 68000's bus cycles in tools/mame_wrally_bus_trace.lua's
// format, one line per cycle as it ends (IACK cycles left out, as MAME has
// none), with "# frame N" at each vblank IRQ. --mcu-trace (default: the
// trace's name + ".mcu") writes the DS5002FP's MOVX accesses to the shared
// RAM, "<n68k> <t12> <addr> <R|W> <data>", as the Lua script does.
// --trace-from F starts both at frame F's IRQ ("# frame F" first), as the Lua
// script's BUS_TRACE_FROM. --data-only leaves the program ROM's reads out but
// for the autovectors (000060-00007f), as BUS_TRACE_DATA_ONLY. --ticks: the 68000 clock (board time since
// release) at the end of each traced access, one line each, and
// "# irq <clock>" at each IRQ 6.
//
// Writes frame_NNNNN.ppm (368 x 232) for each requested frame and one line
// a frame to stats.csv: the video line IRQ 6 fell on (232 = vblank's first),
// the most board time owed in the frame (ticks; 4095 = the credit full,
// ticks dropped), the ticks lost and each port's longest wait. At the end:
// the sprite engine's longest line in 48 MHz clocks (of the line's 3,077),
// and the lines it had not finished when the next began, with the lowest
// sprite it had reached on one (511 the last; MAME draws all 511 on every
// line).
// --wlog writes every 68000 write to the VRAM, the vregs, the palette and the
// sprite RAM with the video line and pixel it landed on and the word stored
// after it (the VRAM's decrypted; 0 for the IRQ clear):
// "<frame> <line> <pixel> <addr> <data> <mask> <stored>".
// --late-log writes every tile half either tilemap left without its line
// (wrally_tilemap `late`, from frame 2, in the picture or not) with the
// video line and pixel it fell on, whether the overlay counts it
// (diag_tm_ovr: in the picture, the address stood 40 clocks or more) and
// each layer's late flag and the clocks its address had stood:
// "<frame> <line> <pixel> <counted> <late0> <age0> <late1> <age1>".
// --mem-dump N,M,... writes vram_NNNNN.bin, palette_NNNNN.bin,
// spriteram_NNNNN.bin and vregs_NNNNN.bin at frame N's IRQ, as
// tools/mame_wrally_dump.lua's vram.bin, palette.bin, spriteram.bin and
// vregs.bin at its notifier N (little-endian words; the VRAM decrypted):
// shadows kept from the 68000's writes, the VRAM's with the word jlrh's
// decryption made of each.
// --inputs takes "pause=N" too: board time stops at the next vblank and
// starts again N video frames later, as the Pocket menu's pause does.
// --scene draws a MAME dump (tools/mame_wrally_dump.lua: vram.bin,
// palette.bin, spriteram.bin, vregs.bin) instead of running the game:
// board time paused from release, the dump written into the VRAM, the
// palette, the sprite RAM and the vregs, and `frames` counted in video
// frames; frame 3 on is the dump's picture, to set against its screen.png.
// Save states, through the board's state window (rtl/top/wrally_state.sv), a
// word every 20 clocks as the Pocket's bridge gives them:
//   --state-save F FILE  asks for a clean point in frame F, reads the state
//                        into FILE and lets the board go on
//   --save-every N       (with --state-save) and again every N frames, FILE a
//                        prefix: FILE_<frame>.sta; how long each took to find
//                        its point is in saves.csv
//   --state-load FILE    writes FILE into the board at frame --load-at (30)
//                        and lets it go; the inputs go on from the frame the
//                        state froze in
//   --resave FILE        (with --state-load) reads the state back before the
//                        let-go
//   --measure-point      a line a frame on how often a clean point comes round
//   --after N            run N frames after the let-go (300)
//   --game N             the set, 0 wrally to 8 wrallyata, as the instance
//                        JSON gives it (it is in the state's header)
//   --pocket             both through pocket/src/fpga/core/pocket_state.sv,
//                        the Pocket's side, with the bridge's clock and
//                        commands: the file in pairs 80 clocks of clk_74a apart
//                        (--pocket-period N; 75 is the bridge's fastest), a
//                        pause of 40,000 after each 4 KB with the last pair
//                        read again
//   --pocket-reset       (with --state-load) the Pocket's reset over the file
//                        until after it, as a wake has it
//   --pocket-menu        the Pocket's menu open from the save's frame, the
//                        save asked for 5 pictures later, until 10 after it has let go: the board paused, set
//                        going for the save and paused again, as core_top.v
//                        does it; the pictures of a paused board are left out
//                        of --crc's
//   --pocket-cut N       (with --state-load) the file stops after N bytes
//   --pocket-noload      (with --state-load) and no Savestate Load comes
// --crc writes what tools/pocket/state_compare.py sets side by side, the
// frames frozen for a state left out: pics.txt, a line a picture, "<n>
// <picture's CRC> <CRC of every clock of sound since the last>"; board.txt, a
// line an IRQ 6, "<frame> <samples> <their CRC> <68000 accesses> <their CRC>"
// since the last. A loaded run starts them again at its let-go, numbered on
// from the state's (FILE.frame, written beside it); so does one that saves,
// with --from-letgo, to be set beside it clock for clock.
// A run that saves writes held.txt beside them, the pictures left out: a line a
// picture shown while the board stood still for a save, "<frame> <its CRC>".
// The screen has them for as long as a save takes, so they must be one still.
// The header's sum of the ROM is worked out here and put in the board's place
// for it: only the ds5002 slot goes through the snoop.
// --audio writes the board's sound (jt6295's sum times 16, MAME's level) at
// jt6295's 48 kHz strobe as raw signed 16-bit little-endian mono, for
// tools/pocket/match_audio.py against MAME's -wavwrite.

#include "Vwrally_board.h"
#include "Vwrally_board___024root.h"
#include "verilated.h"
#ifdef SDR_REAL
#include "Vsdr_timing.h"
#endif
#include "Vbridge.h"

#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <string>
#include <vector>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

static const int NP = 5;
static const int SDR_AW = 25;
static const int W = 368, H = 232;

template <typename T>
static uint64_t getbits(const T& w, int lo, int n) {
    uint64_t v = 0;
    for (int i = 0; i < n; i++) {
        int b = lo + i;
        if ((w[b >> 5] >> (b & 31)) & 1) v |= 1ull << i;
    }
    return v;
}
template <typename T>
static void setbits(T& w, int lo, int n, uint64_t v) {
    for (int i = 0; i < n; i++) {
        int b = lo + i;
        if ((v >> i) & 1) w[b >> 5] |= (1u << (b & 31));
        else              w[b >> 5] &= ~(1u << (b & 31));
    }
}

static std::string absolute(const char* p) {
    if (!p) return "";
    if (p[0] == '/') return p;
    char cwd[PATH_MAX];
    if (!getcwd(cwd, sizeof cwd)) return p;
    return std::string(cwd) + "/" + p;
}

int main(int argc, char** argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: %s set.rom frames outdir [dumps] [--rom-lat N] [--trace f] "
                        "[--trace-count N] [--trace-from F] [--mcu-trace f] [--data-only] [--inputs plan] "
                        "[--dsw hex] [--release N] [--gen-dir d] [--ticks f] [--audio f] [--wlog f] [--late-log f]\n", argv[0]);
        return 2;
    }
    std::string rom_path = absolute(argv[1]);
    int frames = atoi(argv[2]);
    std::string outdir = absolute(argv[3]);
    std::set<int> dumps, mem_dumps;
    int rom_lat = 10;
    std::string trace_path, mcu_path, ticks_path, inputs_path, audio_path, wlog_path, late_path, scene_dir, gen_dir = absolute("build/gen");
    long trace_count = 0;
    int trace_from = 0;
    bool data_only = false;
    unsigned dsw = 0xffdf;
    long long release = 0;
    int save_frame = -1, save_every = 0, load_frame = 30, after_frames = 300, game = 0;
    std::string save_path, load_path, resave_path;
    bool pocket = false, p_reset = false, p_menu = false, p_noload = false, measure = false, crcs = false;
    bool from_letgo = false;
    long p_period = 80, p_cut = 0;
    for (int i = 4; i < argc; i++) {
        if (!strcmp(argv[i], "--rom-lat") && i + 1 < argc)          rom_lat = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--trace") && i + 1 < argc)       trace_path = absolute(argv[++i]);
        else if (!strcmp(argv[i], "--trace-count") && i + 1 < argc) trace_count = atol(argv[++i]);
        else if (!strcmp(argv[i], "--trace-from") && i + 1 < argc)  trace_from = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--mcu-trace") && i + 1 < argc)   mcu_path = absolute(argv[++i]);
        else if (!strcmp(argv[i], "--ticks") && i + 1 < argc)       ticks_path = absolute(argv[++i]);
        else if (!strcmp(argv[i], "--data-only"))                   data_only = true;
        else if (!strcmp(argv[i], "--inputs") && i + 1 < argc)      inputs_path = absolute(argv[++i]);
        else if (!strcmp(argv[i], "--dsw") && i + 1 < argc)         dsw = strtoul(argv[++i], 0, 16);
        else if (!strcmp(argv[i], "--release") && i + 1 < argc)     release = atoll(argv[++i]);
        else if (!strcmp(argv[i], "--gen-dir") && i + 1 < argc)     gen_dir = absolute(argv[++i]);
        else if (!strcmp(argv[i], "--audio") && i + 1 < argc)       audio_path = absolute(argv[++i]);
        else if (!strcmp(argv[i], "--wlog") && i + 1 < argc)        wlog_path = absolute(argv[++i]);
        else if (!strcmp(argv[i], "--late-log") && i + 1 < argc)    late_path = absolute(argv[++i]);
        else if (!strcmp(argv[i], "--scene") && i + 1 < argc)       scene_dir = absolute(argv[++i]);
        else if (!strcmp(argv[i], "--state-save") && i + 2 < argc) { save_frame = atoi(argv[++i]); save_path = absolute(argv[++i]); }
        else if (!strcmp(argv[i], "--save-every") && i + 1 < argc)  save_every = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--state-load") && i + 1 < argc)  load_path = absolute(argv[++i]);
        else if (!strcmp(argv[i], "--load-at") && i + 1 < argc)     load_frame = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--resave") && i + 1 < argc)      resave_path = absolute(argv[++i]);
        else if (!strcmp(argv[i], "--after") && i + 1 < argc)       after_frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--game") && i + 1 < argc)        game = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--crc"))                         crcs = true;
        else if (!strcmp(argv[i], "--measure-point"))               measure = true;
        else if (!strcmp(argv[i], "--pocket"))                      pocket = true;
        else if (!strcmp(argv[i], "--pocket-period") && i + 1 < argc) p_period = atol(argv[++i]);
        else if (!strcmp(argv[i], "--pocket-reset"))                p_reset = true;
        else if (!strcmp(argv[i], "--from-letgo"))                  from_letgo = true;
        else if (!strcmp(argv[i], "--pocket-menu"))                 p_menu = true;
        else if (!strcmp(argv[i], "--pocket-cut") && i + 1 < argc)  p_cut = atol(argv[++i]);
        else if (!strcmp(argv[i], "--pocket-noload"))               p_noload = true;
        else if (!strcmp(argv[i], "--mem-dump") && i + 1 < argc) {
            std::string s = argv[++i];
            size_t p = 0;
            while (p < s.size()) {
                size_t q = s.find(',', p);
                if (q == std::string::npos) q = s.size();
                if (q > p) mem_dumps.insert(atoi(s.substr(p, q - p).c_str()));
                p = q + 1;
            }
        }
        else {
            std::string s = argv[i];
            size_t p = 0;
            while (p < s.size()) {
                size_t q = s.find(',', p);
                if (q == std::string::npos) q = s.size();
                if (q > p) dumps.insert(atoi(s.substr(p, q - p).c_str()));
                p = q + 1;
            }
        }
    }
    if (!trace_path.empty() && mcu_path.empty()) mcu_path = trace_path + ".mcu";
    mkdir(outdir.c_str(), 0755);

    // -------------------------------------------------------------- memories
    std::vector<uint8_t> rom;
    {
        FILE* f = fopen(rom_path.c_str(), "rb");
        if (!f) { perror(rom_path.c_str()); return 1; }
        fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
        rom.resize(n);
        if (fread(rom.data(), 1, n, f) != (size_t)n) { perror("read"); return 1; }
        fclose(f);
    }
    rom.resize(64u << 20, 0);
    // A file with "L2" at 0x108000 holds the graphics EPROMs interleaved; the
    // shell's loader (pocket_rom_loader.sv, sim/loader) puts them in fetch
    // lines and clears the mark. The same here: {t, h, r, p} -> {t, r, h, p}.
    if (rom[0x108000] == 'L' && rom[0x108001] == '2') {
        rom[0x108000] = rom[0x108001] = 0;
        std::vector<uint8_t> g(rom.begin() + 0x300000, rom.begin() + 0x500000);
        for (uint32_t a = 0; a < g.size(); a++)
            rom[0x300000 + ((a & ~0x7fu) | ((a >> 2 & 15) << 3) | ((a >> 6 & 1) << 2) | (a & 3))] = g[a];
    }
    auto rom_word = [&](uint32_t w) -> uint16_t {
        return (uint16_t)rom[2 * w] | ((uint16_t)rom[2 * w + 1] << 8);
    };

    // fx68k's and jt8051's $readmem files are relative: run from there.
    if (chdir(gen_dir.c_str()) != 0) { perror(gen_dir.c_str()); return 1; }

    Verilated::commandArgs(argc, argv);
    Vwrally_board* t = new Vwrally_board;
    auto& R = *t->rootp;

    t->rst = 1; t->rom_loaded = 0;
    t->p1 = 0; t->p2 = 0; t->coin = 0; t->start = 0; t->service = 0; t->test = 0;
    t->dsw = dsw;
    t->pause = 0;
    t->dl_wr = 0;
    t->ss_rst = 1; t->game = game;
    t->ss_save = 0; t->ss_go = 0; t->ss_rd = 0; t->ss_wr = 0; t->ss_addr = 0; t->ss_di = 0;

    // The Pocket's side of the save states, a model of its own
    Vbridge* br = nullptr;
    if (pocket) {
        br = new Vbridge;
        br->clk_74a = 0; br->clk = 0; br->bridge_endian_little = 0; br->reset_n = 1; br->rom_loaded = 0;
        br->bridge_rd = 0; br->bridge_wr = 0; br->savestate_start = 0; br->savestate_load = 0;
        br->eval();
    }

    uint64_t cyc = 0;
    // One 48 MHz clock
    auto tick = [&]() {
        if (br) {
            // each sees what the other's registers held before this edge
            br->ss_status = t->ss_status; br->ss_loading = t->ss_loading; br->ss_refused = t->ss_refused; br->ss_do = t->ss_do;
            t->ss_save = br->ss_save; t->ss_go = br->ss_go; t->ss_addr = br->ss_addr;
            t->ss_rd = br->ss_rd; t->ss_wr = br->ss_wr; t->ss_di = br->ss_di;
        }
        t->clk = 1; t->eval();
        if (br) { br->clk = 1; br->eval(); }
        t->clk = 0; t->eval();
        if (br) { br->clk = 0; br->eval(); }
        cyc++;
    };

    // ----------------------------------------------------------- ROM ports
    struct Port { int busy = 0; int cnt = 0; uint32_t addr = 0; };
    Port rp[NP];
    // The longest wait on each port, request to acknowledge, in 48 MHz
    // clocks, this frame
    int w_cnt[NP] = {0}, w_max[NP] = {0};
    auto count_waits = [&](uint32_t req, uint32_t ack) {
        for (int p = 0; p < NP; p++) {
            if ((req >> p) & 1) { w_cnt[p]++; if (w_cnt[p] > w_max[p]) w_max[p] = w_cnt[p]; }
            if ((ack >> p) & 1) w_cnt[p] = 0;
        }
    };
#ifdef SDR_REAL
    Vsdr_timing* sd = new Vsdr_timing;
    sd->rst_n = 0; sd->s_req = 0;
    for (int i = 0; i < 8; i++) { sd->clk_fast = 1; sd->eval(); sd->clk_fast = 0; sd->eval(); }
    sd->rst_n = 1;
    bool rb_want = false;           // the read-back port's once-a-frame request
    auto serve_rom = [&]() {
        uint32_t req = t->rom_req;
        uint32_t sreq = req | (rb_want ? 1u << NP : 0);
        sd->s_req = sreq;
        for (int p = 0; p < NP; p++)
            setbits(sd->s_addr, p * SDR_AW, SDR_AW, getbits(t->rom_addr, p * SDR_AW, SDR_AW));
        setbits(sd->s_addr, NP * SDR_AW, SDR_AW, 0);
        uint32_t ack = 0;
        for (int k = 0; k < 2; k++) {
            sd->clk_fast = 1; sd->eval();
            sd->clk_fast = 0; sd->eval();
            ack |= sd->s_ack;
        }
        if ((ack >> NP) & 1) rb_want = false;
        ack &= (1u << NP) - 1;
        for (int p = 0; p < NP; p++) if ((ack >> p) & 1) {
            uint32_t w = (uint32_t)getbits(t->rom_addr, p * SDR_AW, SDR_AW) & ~3u;
            for (int k = 0; k < 4; k++)
                setbits(t->rom_dout, p * 64 + k * 16, 16, rom_word(w + k));
        }
        count_waits(req, ack);
        t->rom_ack = ack;
    };
#else
    auto serve_rom = [&]() {
        uint32_t req = t->rom_req;
        uint32_t ack = 0;
        for (int p = 0; p < NP; p++) {
            Port& P = rp[p];
            if (!P.busy && ((req >> p) & 1)) {
                P.busy = 1; P.cnt = rom_lat;
                P.addr = (uint32_t)getbits(t->rom_addr, p * SDR_AW, SDR_AW);
            }
            if (P.busy && --P.cnt <= 0) {
                ack |= 1u << p;
                uint32_t w = P.addr & ~3u;
                for (int k = 0; k < 4; k++)
                    setbits(t->rom_dout, p * 64 + k * 16, 16, rom_word(w + k));
                P.busy = 0;
            }
        }
        count_waits(req, ack);
        t->rom_ack = ack;
    };
#endif

    // Power-on: a few clocks of reset, then the ds5002 slot through the snoop
    // (every other clock, as the board asks), video running throughout.
    for (int i = 0; i < 16; i++) tick();
    t->rst = 0;
    for (uint32_t w = 0x80000; w < 0x84000; w++) {
        t->dl_wr = 1; t->dl_addr = w; t->dl_data = rom_word(w);
        tick();
        t->dl_wr = 0;
        tick();
    }
    // Release the CPUs `release` clocks after a vblank IRQ.
    {
        bool seen = false;
        uint64_t at = 0;
        while (!seen) { tick(); if (R.wrally_board__DOT__dbg_vbirq) { seen = true; at = cyc; } }
        while (cyc < at + (uint64_t)release) tick();
    }
    const bool scene = !scene_dir.empty();
    if (scene) t->pause = 1;
    t->rom_loaded = 1;
    t->ss_rst = 0;
    if (br) br->rom_loaded = 1;
    {
        // the image's words and sum, as wrally_romsum has them from the loader
        uint32_t sum = 0, n = 0;
        for (uint32_t w = 0; w < 0x280000; w++, n++) sum += (uint32_t)rom_word(w) * (2 * w + 1);
        R.wrally_board__DOT__u_romsum__DOT__words = n;
        R.wrally_board__DOT__u_romsum__DOT__sum = sum;
    }
    if (scene) {
        auto load = [&](const char* name, int sel, int words) {
            std::vector<uint8_t> d(words * 2, 0);
            FILE* f = fopen((scene_dir + "/" + name).c_str(), "rb");
            if (!f) { perror(name); exit(1); }
            size_t n = fread(d.data(), 1, d.size(), f);
            fclose(f);
            for (int w = 0; w < (int)(n / 2); w++) {
                uint16_t v = d[2 * w] | (d[2 * w + 1] << 8);
                if (sel < 3) {
                    R.wrally_board__DOT__u_vmem__DOT__sc_we = 1;
                    R.wrally_board__DOT__u_vmem__DOT__sc_sel = sel;
                    R.wrally_board__DOT__u_vmem__DOT__sc_addr = w;
                    R.wrally_board__DOT__u_vmem__DOT__sc_data = v;
                } else {
                    R.wrally_board__DOT__u_main__DOT__sc_vwe = 1;
                    R.wrally_board__DOT__u_main__DOT__sc_vsel = w;
                    R.wrally_board__DOT__u_main__DOT__sc_vdata = v;
                }
                tick();
            }
            R.wrally_board__DOT__u_vmem__DOT__sc_we = 0;
            R.wrally_board__DOT__u_main__DOT__sc_vwe = 0;
        };
        load("vram.bin", 0, 0x2000);
        load("palette.bin", 1, 0x2000);
        load("spriteram.bin", 2, 0x800);
        load("vregs.bin", 3, 4);
        fprintf(stderr, "scene %s loaded\n", scene_dir.c_str());
    }
    const uint64_t cyc0 = cyc;
    fprintf(stderr, "CPUs released at clock %llu\n", (unsigned long long)cyc0);

    // ------------------------------------------------------------ inputs
    // One line a frame, "<frame> coin=1 start=1 b1=1 right=0 ...". Line n is
    // applied at vblank IRQ n + 1, counting from release: tools/mame_wrally_
    // inputs.lua sets frame n's inputs in MAME's notifier n, and MAME's ports
    // take them at their next frame update, so the 68000 first reads them
    // after vblank n + 1 (the race's start, pressed at 700, is read from
    // frame 701).
    struct Step { int frame; std::string name; int val; };
    std::vector<Step> plan;
    size_t plan_i = 0;
    if (!inputs_path.empty()) {
        FILE* f = fopen(inputs_path.c_str(), "r");
        if (!f) { perror(inputs_path.c_str()); return 1; }
        char line[512];
        while (fgets(line, sizeof line, f)) {
            char* save = nullptr;
            char* tok = strtok_r(line, " \t\r\n", &save);
            if (!tok || tok[0] == '#') continue;
            int fr = atoi(tok);
            while ((tok = strtok_r(nullptr, " \t\r\n", &save))) {
                char* eq = strchr(tok, '=');
                if (!eq) continue;
                *eq = 0;
                plan.push_back({fr, tok, atoi(eq + 1)});
            }
        }
        fclose(f);
        fprintf(stderr, "inputs: %zu steps from %s\n", plan.size(), inputs_path.c_str());
    }
    uint8_t p1v = 0;
    // pause=N: the Pocket menu's pause as core_top.v makes it – board time
    // stops at the next vblank and starts again at the vblank N video frames
    // later (frames here count IRQ 6, which stops with board time).
    int pause_want = 0, pause_left = 0;
    bool vb_prev = false;
    long pauses = 0;
    auto apply_inputs = [&](int fr) {
        while (plan_i < plan.size() && plan[plan_i].frame <= fr) {
            const Step& st = plan[plan_i++];
            int bit = -1;
            // p1 = {b2, b1, up, down, left, right}
            if      (st.name == "right") bit = 0;
            else if (st.name == "left")  bit = 1;
            else if (st.name == "down")  bit = 2;
            else if (st.name == "up")    bit = 3;
            else if (st.name == "b1")    bit = 4;
            else if (st.name == "b2")    bit = 5;
            else if (st.name == "coin")    { t->coin    = st.val ? 1 : 0; continue; }
            else if (st.name == "start")   { t->start   = st.val ? 1 : 0; continue; }
            else if (st.name == "test")    { t->test    = st.val ? 1 : 0; continue; }
            else if (st.name == "service") { t->service = st.val ? 1 : 0; continue; }
            else if (st.name == "pause")   { pause_want = st.val; continue; }
            if (bit >= 0) {
                if (st.val) p1v |= (1u << bit); else p1v &= ~(1u << bit);
                t->p1 = p1v;
            }
        }
    };
    apply_inputs(0);

    // ------------------------------------------------------------ traces
    FILE* trace = trace_path.empty() ? nullptr : fopen(trace_path.c_str(), "w");
    FILE* mtrace = (trace && mcu_path != "none") ? fopen(mcu_path.c_str(), "w") : nullptr;
    long traced = 0, mtraced = 0;
    bool tracing = trace_from <= 0;
    auto traced_addr = [&](uint32_t a) {
        return !data_only || a >= 0x100000 || (a >= 0x60 && a < 0x80);
    };
    FILE* ticks = ticks_path.empty() ? nullptr : fopen(ticks_path.c_str(), "w");
    uint64_t bclk = 0;
    // the 68000: the bus cycle's last clock before AS rises
    bool as_prev = false;
    uint32_t c_addr = 0, c_data = 0, c_mask = 0, c_dec = 0; bool c_rd = false;
    // the video memories as the 68000 wrote them (--mem-dump)
    std::vector<uint16_t> sh_vram(0x2000, 0), sh_pal(0x2000, 0), sh_spr(0x800, 0), sh_vregs(4, 0);
    auto shadow = [&](std::vector<uint16_t>& m, uint32_t i, uint32_t d) {
        m[i] = (m[i] & ~c_mask) | (d & c_mask);
    };
    auto mem_dump = [&](int n) {
        auto put = [&](const char* name, const std::vector<uint16_t>& m) {
            char fn[1024];
            snprintf(fn, sizeof fn, "%s/%s_%05d.bin", outdir.c_str(), name, n);
            FILE* f = fopen(fn, "wb");
            for (uint16_t w : m) { uint8_t b[2] = { (uint8_t)w, (uint8_t)(w >> 8) }; fwrite(b, 1, 2, f); }
            fclose(f);
        };
        put("vram", sh_vram); put("palette", sh_pal); put("spriteram", sh_spr); put("vregs", sh_vregs);
    };
    // the DS5002: an access is a run of clocks with the same address and
    // direction. A read is written with the byte jt8051 took (dbg_x_take),
    // which may be on a clock after the access: until then it waits.
    bool x_prev = false; uint32_t x_addr = 0; bool x_wr = false; uint32_t x_data = 0;
    uint64_t x_start = 0; long x_n68 = 0; bool x_took = false;
    struct XRec { long n68; uint64_t t; uint32_t a; bool wr; uint32_t d; };
    bool x_pend = false; XRec x_rec{};
    auto mcu_write = [&](const XRec& r) {
        fprintf(mtrace, "%ld %llu %05x %c %02x\n", r.n68, (unsigned long long)r.t, r.a,
                r.wr ? 'W' : 'R', r.d & 0xff);
        mtraced++;
    };
    auto mcu_flush = [&]() {
        if (!mtrace || !tracing) return;
        if (x_pend) { mcu_write(x_rec); x_pend = false; }
        XRec r{x_n68, x_start, x_addr, x_wr, x_data};
        if (x_wr || x_took) mcu_write(r);
        else { x_rec = r; x_pend = true; }
    };

    // ------------------------------------------------------------- video
    std::vector<uint8_t> img(W * H * 3, 0);
    int x = 0, y = 0, frame = 0;
    int prev_hb = 1, prev_vb = 1;
    FILE* stats = fopen((outdir + "/stats.csv").c_str(), "w");
    fprintf(stats, "frame,cycles,bus_cycles,mcu_accesses,irq_line,owed_max,lost,wait0,wait1,wait2,wait3,wait4\n");
    int wait_all[NP] = {0};
    long lost = 0, lost_all = 0;
    int owed_max = 0;
    FILE* audio = audio_path.empty() ? nullptr : fopen(audio_path.c_str(), "wb");
    FILE* wlog = wlog_path.empty() ? nullptr : fopen(wlog_path.c_str(), "w");
    FILE* llog = late_path.empty() ? nullptr : fopen(late_path.c_str(), "w");
    long audio_n = 0;
    uint64_t bus_cycles = 0, bus_cycles_f = 0;
    long mcu_f = 0;
    bool irq_prev = false;
    long spr_len = 0, spr_max = 0, spr_cut = 0, spr_cut_at = 512;
    long tm_late = 0, diag_cut = 0;      // the shell's overlay flags 12 and 11, as it counts them

    // ------------------------------------------------------- save states
    const int NW = 0x8000;        // the file, in words
    std::vector<uint16_t> sbuf(NW, 0);
    enum { W_IDLE, W_ASK, W_ASKWAIT, W_READ, W_GO, W_GOWAIT, W_WRITE, W_LGO, W_LWAIT, W_DONE } wst = W_IDLE;
    int wk = 0, wc = 0;
    bool reading_resave = false;
    int froze_at = -1, froze_pic = 0;
    if (!load_path.empty()) {
        FILE* f = fopen(load_path.c_str(), "rb");
        if (!f) { perror(load_path.c_str()); return 1; }
        std::vector<uint8_t> b(NW * 2, 0);
        size_t n = fread(b.data(), 1, b.size(), f);
        fclose(f);
        if (n != b.size()) fprintf(stderr, "state: %s is %zu bytes, not %d\n", load_path.c_str(), n, NW * 2);
        for (int k = 0; k < NW; k++) sbuf[k] = (uint16_t)(b[2 * k] << 8 | b[2 * k + 1]);
        f = fopen((load_path + ".frame").c_str(), "r");
        if (f) { if (fscanf(f, "%d %d", &froze_at, &froze_pic) != 2) froze_at = -1; fclose(f); }
    }
    auto crc_add = [](uint32_t c, const uint8_t* p, size_t n) {
        static uint32_t tab[256]; static bool made = false;
        if (!made) {
            for (uint32_t i = 0; i < 256; i++) {
                uint32_t v = i;
                for (int k = 0; k < 8; k++) v = (v >> 1) ^ (0xEDB88320u & (0u - (v & 1)));
                tab[i] = v;
            }
            made = true;
        }
        c = ~c;
        for (size_t i = 0; i < n; i++) c = (c >> 8) ^ tab[(c ^ p[i]) & 0xff];
        return ~c;
    };
    int vframe = 0, pic_n = 0, stop_frame = -1;
    uint32_t pic_snd = 0, smp_crc = 0, bus_crc = 0;
    long bus_n = 0, smp_n = 0;
    FILE *fpics = nullptr, *fboard = nullptr, *fheld = nullptr;
    auto open_crcs = [&]() {
        if (fpics) fclose(fpics);
        if (fboard) fclose(fboard);
        fpics = fopen((outdir + "/pics.txt").c_str(), "w");
        fboard = fopen((outdir + "/board.txt").c_str(), "w");
    };
    auto fresh_crcs = [&]() { pic_snd = smp_crc = bus_crc = 0; bus_n = smp_n = 0; };
    if (crcs) open_crcs();
    uint64_t ask_cyc = 0;
    int save_no = 0;
    FILE* saves = save_every ? fopen((outdir + "/saves.csv").c_str(), "w") : nullptr;
    if (saves) fprintf(saves, "save,frame,clocks_to_freeze,line,dot,pc,mcu_pc,oki_busy\n");
    auto write_state = [&](std::string path) {
        if (save_every && !reading_resave) { char n[32]; snprintf(n, sizeof n, "_%05d.sta", frame); path += n; }
        FILE* f = fopen(path.c_str(), "wb");
        if (!f) { perror(path.c_str()); exit(1); }
        for (int k = 0; k < NW; k++) { uint8_t b2[2] = { (uint8_t)(sbuf[k] >> 8), (uint8_t)sbuf[k] }; fwrite(b2, 1, 2, f); }
        fclose(f);
        unsigned pc = (unsigned)sbuf[0x62] << 16 | sbuf[0x63];
        fprintf(stderr, "state: %s: froze in frame %d, line %u, dot %u, PC %06x%s, DS5002 PC %04x, OKI channels playing %d\n",
                    path.c_str(), frame, sbuf[0x20], sbuf[0x21] & 0x3ff, pc, sbuf[0x68] ? " (STOP)" : "",
                    (unsigned)R.wrally_board__DOT__dbg_x_pc, __builtin_popcount(sbuf[0x28] >> 8 & 15));
        f = fopen((path + ".frame").c_str(), "w");
        fprintf(f, "%d %d\n", frame, pic_n);
        fclose(f);
    };
    auto let_go = [&]() {
        fprintf(stderr, "state: let go at frame %d, clock %llu, %ld accesses traced (%ld the DS5002's)\n",
                frame, (unsigned long long)cyc, traced, mtraced);
        if (!load_path.empty()) {
            if (froze_at >= 0) {
                // the plan goes on from the frame the state froze in
                plan_i = 0; p1v = p1v & 0x20;
                t->p1 = p1v; t->coin = 0; t->start = 0; t->test = 0; t->service = 0;
                frame = froze_at; pic_n = froze_pic;
                apply_inputs(frame - 1);
            }
        }
        if (!load_path.empty() || from_letgo) {
            if (crcs) open_crcs();
            fresh_crcs();
        }
        if (after_frames > 0) stop_frame = frame + after_frames;
        wst = W_DONE;
    };

    // ---- --pocket: the bridge's side, on clk_74a
    enum { P_IDLE, P_ACK, P_POLL, P_DELAY, P_READ, P_STALL, P_WRITE, P_LRESET, P_LACK, P_LPOLL, P_WAITGO, P_DONE } ps = P_IDLE;
    const long FILE_BYTES = NW * 2, P_CHUNK = 4096, P_STALL_CLKS = 40000;
    long pa = 0, pt = 0, pchunk_end = 0;
    bool pfirst = true, p_resave = false, p_reset_n = true, p_letgo_seen = false;
    double pphase = 0;
    int menu_pics = 0, menu_after = 0;
    bool pic_paused = false, go_again = false;
    long black_clks = 0, abort_clks = 0;
    long ms_clk = 0, ms_p = 0, ms_m = 0, ms_o = 0, ms_a = 0, ms_pm = 0, ms_po = 0, ms_mo = 0, ms_n = 0;
    bool ms_hit = false;
    std::vector<uint8_t> pfile;
    auto p_clock = [&]() {
        br->bridge_rd = 0; br->bridge_wr = 0;
        switch (ps) {
        case P_IDLE:
            if (!save_path.empty() && load_path.empty() && (p_menu ? menu_pics > 5 : frame >= save_frame)) {
                br->savestate_start = 1; ps = P_ACK; p_resave = false;
                fprintf(stderr, "state: Savestate Start at frame %d\n", frame);
            } else if (!load_path.empty() && vframe >= load_frame) {
                pa = 0; pt = 0; pchunk_end = P_CHUNK;
                if (p_reset) { p_reset_n = false; br->reset_n = 0; }
                ps = P_WRITE;
            }
            break;
        case P_ACK:
            if (br->savestate_start_ack) { br->savestate_start = 0; ps = P_POLL; }
            break;
        case P_POLL:
            if (br->savestate_start_err) { fprintf(stderr, "state: Savestate Start answered an error\n"); exit(1); }
            if (br->savestate_start_ok) {
                pfile.assign(FILE_BYTES, 0); pa = 0; pt = 0; pfirst = true; pchunk_end = P_CHUNK;
                ps = P_DELAY;
            }
            break;
        case P_DELAY:
            if (++pt == 20000) { pt = 0; ps = P_READ; }
            break;
        case P_READ:
            // a pair: its address, the bus's value a few clocks on (what the
            // read before fetched), then this read's strobe
            if (pt == 0) br->bridge_addr = 0x40000000 + pa;
            if (pt == 4 && !pfirst) {
                uint32_t d = br->bridge_rd_data; long o = pa - 4;
                pfile[o] = d >> 24; pfile[o + 1] = d >> 16; pfile[o + 2] = d >> 8; pfile[o + 3] = d;
            }
            if (pt == 5) br->bridge_rd = 1;
            if (++pt == p_period) {
                pt = 0; pfirst = false;
                if (pa >= FILE_BYTES) {
                    for (int k = 0; k < NW; k++) sbuf[k] = (uint16_t)(pfile[2 * k] << 8 | pfile[2 * k + 1]);
                    write_state(p_resave ? resave_path : save_path);
                    ps = P_WAITGO;
                }
                else if (pa == pchunk_end) { ps = P_STALL; pt = 0; }
                else pa += 4;
            }
            break;
        case P_STALL:
            // a chunk gone to the card: the next starts with the pair just read, again
            if (++pt >= P_STALL_CLKS) { pt = 0; pfirst = true; pchunk_end += P_CHUNK; ps = P_READ; }
            break;
        case P_WRITE:
            if (pt == 0) {
                br->bridge_addr = 0x40000000 + pa;
                br->bridge_wr_data = (uint32_t)(sbuf[pa / 2] << 16 | sbuf[pa / 2 + 1]);
            }
            if (pt == 5) br->bridge_wr = 1;
            if (++pt == p_period) {
                pt = 0; pa += 4;
                if (pa == FILE_BYTES || (p_cut && pa >= p_cut)) {
                    if (p_noload) { fprintf(stderr, "state: the file stopped at %ld bytes, no Savestate Load\n", pa); ps = P_DONE; }
                    else { ps = p_reset ? P_LRESET : P_LACK; br->savestate_load = p_reset ? 0 : 1; }
                }
                else if (pa == pchunk_end) { pchunk_end += P_CHUNK; pt = -P_STALL_CLKS; }
            }
            break;
        case P_LRESET:
            // the Pocket's reset let go before Savestate Load
            if (++pt == 2000) { p_reset_n = true; br->reset_n = 1; }
            if (pt == 4000) { pt = 0; br->savestate_load = 1; ps = P_LACK; }
            break;
        case P_LACK:
            if (br->savestate_load_ack) { br->savestate_load = 0; ps = P_LPOLL; }
            break;
        case P_LPOLL:
            if (br->savestate_load_err) {
                fprintf(stderr, "state: Savestate Load answered an error (%s)\n", br->abort_rst ? "the game starts again" : "the game goes on");
                ps = P_DONE;
            } else if (br->savestate_load_ok) {
                if (!resave_path.empty()) { br->savestate_start = 1; ps = P_ACK; p_resave = true; }
                else ps = P_WAITGO;
            }
            break;
        default: break;
        }
        br->clk_74a = 1; br->eval();
        br->clk_74a = 0; br->eval();
    };

    while (frame < frames && (stop_frame < 0 || frame < stop_frame)) {
        if (br) {
            for (pphase += 74.25 / 48.0; pphase >= 1; pphase -= 1) p_clock();
            // the board's resets as core_top makes them
            bool hold = br->hold_reset, ab = br->abort_rst;
            t->rst = (!p_reset_n && !hold) || ab;
            t->ss_rst = ab;
            if (t->rst) { t->rom_loaded = 0; go_again = true; }
            else if (hold) { t->rom_loaded = 1; go_again = false; }
            black_clks += br->load_blank; abort_clks += ab;
            if (ps == P_WAITGO && t->ss_status == 0 && !p_letgo_seen && !br->pause_lift) { p_letgo_seen = true; let_go(); ps = P_DONE; }
        }
        // ---- the state window, a clock at a time
        if (!br) {
            t->ss_save = 0; t->ss_go = 0; t->ss_rd = 0; t->ss_wr = 0;
            switch (wst) {
            case W_IDLE:
                if (!save_path.empty() && load_path.empty() && frame >= save_frame) { wst = W_ASK; ask_cyc = cyc; reading_resave = false; }
                else if (!load_path.empty() && vframe >= load_frame) { wst = W_WRITE; wk = 0; wc = 0; }
                break;
            case W_ASK:
                t->ss_save = 1; wc = 0; wst = W_ASKWAIT; break;
            case W_ASKWAIT:
                if (++wc < 3) break;
                if (t->ss_status == 3) { fprintf(stderr, "state: the save found no point (error)\n"); return 1; }
                if (t->ss_status == 2) {
                    if (saves) {
                        fprintf(saves, "%d,%d,%llu,", save_no, frame, (unsigned long long)(cyc - ask_cyc));
                    }
                    wst = W_READ; wk = 0; wc = 0;
                }
                break;
            case W_READ:
                if (wc == 0) {
                    if (wk > 0) sbuf[wk - 1] = t->ss_do;
                    if (wk == NW) {
                        if (saves) {
                            fprintf(saves, "%u,%u,%04x%04x,%04x,%d\n", sbuf[0x20], sbuf[0x21] & 0x3ff, sbuf[0x62], sbuf[0x63],
                                    (unsigned)R.wrally_board__DOT__dbg_x_pc, __builtin_popcount(sbuf[0x28] >> 8 & 15));
                            fflush(saves);
                        }
                        write_state(reading_resave ? resave_path : save_path);
                        save_no++;
                        if (t->ss_status == 3) { fprintf(stderr, "state: error while reading\n"); return 1; }
                        wst = W_GO; break;
                    }
                    t->ss_addr = wk; t->ss_rd = 1;
                }
                if (++wc == 20) { wc = 0; wk++; }
                break;
            case W_GO:
                t->ss_go = 1; wc = 0; wst = W_GOWAIT; break;
            case W_GOWAIT:
                if (++wc < 4) break;
                if (t->ss_status == 3) { fprintf(stderr, "state: error at the let-go\n"); return 1; }
                if (t->ss_status == 0) {
                    if (save_every) { save_frame = frame + save_every; wst = W_IDLE; }
                    else let_go();
                }
                break;
            case W_WRITE:
                if (wc == 0) {
                    if (wk == 20 && !t->ss_loading) {
                        fprintf(stderr, "state: %s refused%s; the game goes on\n", load_path.c_str(), t->ss_refused ? " (header)" : "");
                        wst = W_DONE; break;
                    }
                    if (wk == NW) { wst = W_LGO; wc = 0; break; }
                    t->ss_addr = wk; t->ss_di = sbuf[wk]; t->ss_wr = 1;
                }
                if (++wc == 20) { wc = 0; wk++; }
                break;
            case W_LGO:
                if (++wc < 20) break;
                t->ss_go = 1; wc = 0; wst = W_LWAIT; break;
            case W_LWAIT:
                if (++wc < 4) break;
                if (t->ss_status == 3) { fprintf(stderr, "state: the load failed (error)\n"); return 1; }
                if (!resave_path.empty() && !reading_resave && t->ss_status == 2) { reading_resave = true; wst = W_ASK; break; }
                if (t->ss_status == 0) let_go();
                break;
            default: break;
            }
        }
        serve_rom();
        const bool frozen_before = t->ss_frozen;
        tick();
        if (measure) {
            // how the parts of a save's clean point fall, in its window
            int v = R.wrally_board__DOT__dbg_vcnt, b = R.wrally_board__DOT__dbg_ss;
            if (v >= 234 && v < 257) {
                ms_clk++; ms_p += b & 1; ms_m += b >> 1 & 1; ms_o += b >> 2 & 1; ms_a += b >> 4 & 1;
                ms_pm += (b & 3) == 3; ms_po += (b & 5) == 5; ms_mo += (b & 6) == 6;
                bool hit = (b & 7) == 7;
                if (hit && !ms_hit) ms_n++;
                ms_hit = hit;
            } else if (v == 257 && ms_clk) {
                fprintf(stderr, "point: frame %d: of %ld clocks 68000 %ld (started %ld) DS5002 %ld OKI %ld, two of them %ld %ld %ld, all %ld times\n",
                        frame, ms_clk, ms_p, ms_a, ms_m, ms_o, ms_pm, ms_po, ms_mo, ms_n);
                ms_clk = ms_p = ms_m = ms_o = ms_a = ms_pm = ms_po = ms_mo = ms_n = 0;
            }
        }
        // player 1's gear as core_top.v keeps it: a load sets it
        if (t->gear_we) {
            if (t->gear_d) p1v |= 0x20; else p1v &= ~0x20;
            t->p1 = p1v;
        }
        if (fpics && !t->ss_frozen && !(t->pause && p_menu)) {
            uint8_t b2[2] = { (uint8_t)t->snd, (uint8_t)(t->snd >> 8) };
            pic_snd = crc_add(pic_snd, b2, 2);
            if (t->snd_sample) { smp_crc = crc_add(smp_crc, b2, 2); smp_n++; }
        }
        // ---- the sprite engine's line
        if (R.wrally_board__DOT__dbg_spr_start) {
            if (R.wrally_board__DOT__dbg_spr_busy) {
                spr_cut++;
                long at = (R.wrally_board__DOT__dbg_spr_idx - 3) / 4;
                if (at < spr_cut_at) spr_cut_at = at;
            }
            spr_len = 0;
        } else if (R.wrally_board__DOT__dbg_spr_busy && ++spr_len > spr_max) spr_max = spr_len;
        if (audio && t->snd_sample) {
            int16_t s = (int16_t)t->snd;
            fwrite(&s, 2, 1, audio);
            audio_n++;
        }
        bclk += R.wrally_board__DOT__dbg_cen;
        if (frame >= 2) { tm_late += t->diag_tm_ovr; diag_cut += t->diag_spr_cut; }
        const bool vb_rise = R.wrally_board__DOT__dbg_vbirq && !vb_prev;   // high for a pixel
        vb_prev = R.wrally_board__DOT__dbg_vbirq;
        // core_top.v's board_go: a board out of its reset starts at a vblank
        if (go_again && vb_rise && !t->rst) { t->rom_loaded = 1; go_again = false; }
        if (p_menu && br && vb_rise && load_path.empty()) {
            // core_top.v's pause_b: the menu open and no save or load under way
            if (frame >= save_frame && menu_pics >= 0) menu_pics++;
            if (p_letgo_seen && ++menu_after > 10) menu_pics = -1;
            t->pause = menu_pics > 0 && !br->pause_lift;
        }
        else if (!scene && vb_rise) {
            if (t->pause && --pause_left <= 0) t->pause = 0;
            else if (!t->pause && pause_want > 0) {
                t->pause = 1; pause_left = pause_want; pause_want = 0; pauses++;
            }
        }
        if (llog && frame >= 2 && (t->diag_tm_ovr || R.wrally_board__DOT__dbg_tm_late0 || R.wrally_board__DOT__dbg_tm_late1))
            fprintf(llog, "%d %d %d %d %d %d %d %d\n", frame, (int)R.wrally_board__DOT__dbg_vcnt, (int)R.wrally_board__DOT__dbg_hcnt,
                    (int)t->diag_tm_ovr, (int)R.wrally_board__DOT__dbg_tm_late0, (int)R.wrally_board__DOT__dbg_tm_age0,
                    (int)R.wrally_board__DOT__dbg_tm_late1, (int)R.wrally_board__DOT__dbg_tm_age1);
        if ((int)t->diag_owed > owed_max) owed_max = t->diag_owed;
        lost += R.wrally_board__DOT__dbg_lost;
        if (ticks && R.wrally_board__DOT__dbg_irq) fprintf(ticks, "# irq %llu\n", (unsigned long long)bclk);

        // ---- 68000 bus monitor
        {
            bool as = R.wrally_board__DOT__dbg_as;
            if (as) {
                c_addr = (uint32_t)R.wrally_board__DOT__dbg_eab << 1;
                c_rd   = R.wrally_board__DOT__dbg_rw;
                uint32_t ds = R.wrally_board__DOT__dbg_ds;
                c_mask = (ds == 3) ? 0xffff : (ds == 2) ? 0xff00 : (ds == 1) ? 0x00ff : 0;
                c_data = c_rd ? R.wrally_board__DOT__dbg_din : R.wrally_board__DOT__dbg_dout;
                c_dec  = R.wrally_board__DOT__dbg_vdec;
            }
            if (t->ss_frozen || frozen_before) as = as_prev = false;     // the state's own cycles
            if (!as && as_prev) {
                bus_cycles++;
                if (fboard && c_mask) {
                    uint8_t b8[8] = { (uint8_t)c_addr, (uint8_t)(c_addr >> 8), (uint8_t)(c_addr >> 16), (uint8_t)c_rd,
                                      (uint8_t)(c_data & c_mask), (uint8_t)((c_data & c_mask) >> 8), (uint8_t)c_mask, (uint8_t)(c_mask >> 8) };
                    bus_crc = crc_add(bus_crc, b8, 8); bus_n++;
                }
                uint32_t stored = 0;
                if (!c_rd && c_mask) {
                    std::vector<uint16_t>* m = nullptr; uint32_t i = 0, d = c_data;
                    if (c_addr >= 0x100000 && c_addr < 0x104000) { m = &sh_vram; i = (c_addr >> 1) & 0x1fff; d = c_dec; }
                    else if (c_addr >= 0x108000 && c_addr < 0x108008) { m = &sh_vregs; i = (c_addr >> 1) & 3; }
                    else if (c_addr >= 0x200000 && c_addr < 0x204000) { m = &sh_pal; i = (c_addr >> 1) & 0x1fff; }
                    else if (c_addr >= 0x440000 && c_addr < 0x441000) { m = &sh_spr; i = (c_addr >> 1) & 0x7ff; }
                    if (m) { shadow(*m, i, d); stored = (*m)[i]; }
                }
                if (wlog && !c_rd && c_mask &&
                    ((c_addr >= 0x100000 && c_addr < 0x108010) || (c_addr >= 0x200000 && c_addr < 0x204000) ||
                     (c_addr >= 0x440000 && c_addr < 0x441000)))
                    fprintf(wlog, "%d %d %d %06x %04x %04x %04x\n", frame,
                            (int)R.wrally_board__DOT__dbg_vcnt, (int)R.wrally_board__DOT__dbg_hcnt,
                            c_addr, c_data & c_mask, c_mask, stored);
                if (trace && tracing && c_mask && traced_addr(c_addr)) {
                    fprintf(trace, "%06x %c %04x %04x\n", c_addr, c_rd ? 'R' : 'W', c_data & c_mask, c_mask);
                    traced++;
                    if (ticks) fprintf(ticks, "%llu\n", (unsigned long long)bclk);
                    if (trace_count > 0 && traced >= trace_count) {
                        fclose(trace); trace = nullptr;
                        if (mtrace) { fclose(mtrace); mtrace = nullptr; }
                    }
                }
            }
            as_prev = as;
        }
        // ---- DS5002 MOVX monitor
        {
            bool acc = R.wrally_board__DOT__dbg_x_rd || R.wrally_board__DOT__dbg_x_wr;
            uint32_t a = R.wrally_board__DOT__dbg_x_addr;
            bool wr = R.wrally_board__DOT__dbg_x_wr;
            if (x_prev && (!acc || a != x_addr || wr != x_wr)) mcu_flush();
            if (acc && (!x_prev || a != x_addr || wr != x_wr)) {
                x_addr = a; x_wr = wr; x_start = bclk; x_n68 = traced; x_took = false;
            }
            bool take = R.wrally_board__DOT__dbg_x_take;
            if (acc && wr) x_data = R.wrally_board__DOT__dbg_x_dout;
            if (acc && !wr && !x_took) x_data = R.wrally_board__DOT__dbg_x_din;
            if (take && acc && !wr) { x_data = R.wrally_board__DOT__dbg_x_din; x_took = true; }
            else if (take && x_pend) {
                x_rec.d = R.wrally_board__DOT__dbg_x_din;
                if (mtrace && tracing) mcu_write(x_rec);
                x_pend = false;
            }
            x_prev = acc;
        }

        // ---- frames: MAME marks its frame at the vblank IRQ
        {
            bool irq = R.wrally_board__DOT__dbg_irq;
            if (irq && !irq_prev) {
                if (frame + 1 >= trace_from) tracing = true;
                if (trace && tracing) fprintf(trace, "# frame %d\n", frame + 1);
                if (mem_dumps.count(frame + 1)) mem_dump(frame + 1);
                fprintf(stats, "%d,%llu,%llu,%ld,%d,%d,%ld,%d,%d,%d,%d,%d\n", frame, (unsigned long long)(cyc - cyc0),
                        (unsigned long long)(bus_cycles - bus_cycles_f), mtraced - mcu_f,
                        (int)R.wrally_board__DOT__dbg_vcnt, owed_max, lost,
                        w_max[0], w_max[1], w_max[2], w_max[3], w_max[4]);
                owed_max = 0;
                lost_all += lost; lost = 0;
                for (int p = 0; p < NP; p++) { if (w_max[p] > wait_all[p]) wait_all[p] = w_max[p]; w_max[p] = 0; }
                bus_cycles_f = bus_cycles; mcu_f = mtraced;
                fflush(stats);
                if (frame % 10 == 0)
                    fprintf(stderr, "frame %d of %d  (%ld accesses traced)\n", frame, frames, traced);
                frame++;
                if (fboard) fprintf(fboard, "%d %ld %08x %ld %08x\n", frame, smp_n, smp_crc, bus_n, bus_crc);
                smp_crc = bus_crc = 0; smp_n = bus_n = 0;
                apply_inputs(frame - 1);
            }
            irq_prev = irq;
        }

        // ---- video capture
        if (t->ce_pix) {
            int hb = t->hblank, vb = t->vblank;
            if (!hb && !vb) {
                if (!x && !y) pic_paused = t->pause && p_menu;
                if (x < W && y < H) {
                    uint8_t* px = &img[(y * W + x) * 3];
                    px[0] = t->r;
                    px[1] = t->g;
                    px[2] = t->b;
                }
                x++;
            }
            if (hb && !prev_hb && !vb) { y++; x = 0; }
            if (vb && !prev_vb) {
                vframe++;
                if (fpics && t->ss_frozen && !t->ss_loading && !save_path.empty()) {
                    if (!fheld) fheld = fopen((outdir + "/held.txt").c_str(), "w");
                    fprintf(fheld, "%d %08x\n", frame, crc_add(0, img.data(), img.size()));
                }
                if (!t->ss_frozen && !pic_paused) {
                    if (fpics) fprintf(fpics, "%d %08x %08x\n", pic_n, crc_add(0, img.data(), img.size()), pic_snd);
                    pic_n++; pic_snd = 0;
                }
#ifdef SDR_REAL
                rb_want = true;
#endif
                if (dumps.count(frame)) {
                    char fn[1024];
                    snprintf(fn, sizeof fn, "%s/frame_%05d.ppm", outdir.c_str(), frame);
                    FILE* f = fopen(fn, "wb");
                    fprintf(f, "P6\n%d %d\n255\n", W, H);
                    fwrite(img.data(), 1, img.size(), f);
                    fclose(f);
                }
                if (scene) { if (frame < 2) spr_max = spr_cut = 0, spr_cut_at = 512; frame++; }
                y = 0; x = 0;
            }
            prev_hb = hb; prev_vb = vb;
        }
    }

    if (fpics) fclose(fpics);
    if (fboard) fclose(fboard);
    if (fheld) fclose(fheld);
    if (saves) { fclose(saves); fprintf(stderr, "state: %d saves\n", save_no); }
    if (br) fprintf(stderr, "bridge: %ld clocks black for a load, %ld of the failed load's reset\n", black_clks, abort_clks);
    if (trace) fclose(trace);
    if (mtrace) fclose(mtrace);
    if (ticks) fclose(ticks);
    if (audio) fclose(audio);
    if (wlog) fclose(wlog);
    if (llog) fclose(llog);
    fclose(stats);
    fprintf(stderr, "board ticks lost %ld, longest waits (clocks) program %d tilemap0 %d tilemap1 %d "
                    "sprites %d oki %d\n",
            lost_all, wait_all[0], wait_all[1], wait_all[2], wait_all[3], wait_all[4]);
    fprintf(stderr, "sprites: longest line %ld clocks, %ld lines cut", spr_max, spr_cut);
    if (spr_cut) fprintf(stderr, " (the lowest at sprite %ld)", spr_cut_at);
    fprintf(stderr, "\n");
    fprintf(stderr, "overlay from frame 2: tilemap fetches late %ld, sprite lines cut %ld\n", tm_late, diag_cut);
    if (pauses) fprintf(stderr, "pauses %ld\n", pauses);
#ifdef SDR_REAL
    fprintf(stderr, "SDRAM protocol violations: %u\n", sd->violations);
#endif
    if (audio) fprintf(stderr, "audio: %ld samples\n", audio_n);
    fprintf(stderr, "%d frames, %ld 68000 accesses and %ld DS5002 accesses traced, %llu clocks\n",
            frames, traced, mtraced, (unsigned long long)(cyc - cyc0));
    t->final();
    delete t;
    return 0;
}
