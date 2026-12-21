// SPDX-License-Identifier: GPL-3.0-or-later
// World Rally (Pocket) — pocket_rom_loader against whole .rom files: what the
// SDRAM holds after a load must be the 1.0.x file (the graphics in fetch
// lines), byte for byte, whichever of the set's two files was loaded.
//
//   tb_loader <file.rom> <1.0.x file.rom> [<file> <1.0.x file> ...]
//
// The pairs are loaded one after the other without a reset between, so a mark
// left over from one load shows in the next. For each: every word of the
// file written once and once only, at the address and with the data SDRAM is
// to have; nothing overflowed; rom_loaded only after the last word; then all
// 5 MB read back through the controller. The sum a save state's header takes
// of the ROM (wrally_romsum) must be the SDRAM contents' own, so the same from
// either file; it runs on from one load to the next, so what is held to the
// file is each load's difference. APF's words come about 75 clocks of
// clk_74a apart, with some jitter.
#include "Vtb_loader.h"
#include "verilated.h"
#include <cstdio>
#include <cstdlib>
#include <vector>

static const size_t SIZE = 0x500000;

static std::vector<uint8_t> load(const char* p) {
    std::vector<uint8_t> d(SIZE);
    FILE* f = fopen(p, "rb");
    if (!f || fread(d.data(), 1, SIZE, f) != SIZE || fgetc(f) != EOF) {
        fprintf(stderr, "%s: not a 5 MB file\n", p); exit(2);
    }
    fclose(f);
    return d;
}

int main(int argc, char** argv) {
    if (argc < 3 || !(argc & 1)) { fprintf(stderr, "usage: tb_loader <rom> <1.0.x rom> [...]\n"); return 2; }
    Verilated::commandArgs(argc, argv);
    Vtb_loader* t = new Vtb_loader;
    srand(1);

    // half periods in thirds of a picosecond: 96, 48 and 74.25 MHz
    const uint64_t HF = 15625, HA = 20202;
    uint64_t tf = 0, ta = 7000;
    unsigned nf = 0;

    const std::vector<uint8_t>* want = nullptr;
    std::vector<uint8_t> seen;
    size_t written = 0, bad_wr = 0;
    auto word = [](const std::vector<uint8_t>& d, size_t w) { return (uint16_t)(d[2 * w] | d[2 * w + 1] << 8); };

    // one edge; returns 1 on a rising clk_74a, 2 on a rising clk (48)
    auto edge = [&]() -> int {
        if (ta < tf) {
            t->clk_74a = !t->clk_74a; ta += HA; t->eval();
            return t->clk_74a ? 1 : 0;
        }
        bool slow_rise = false;
        t->clk_fast = !t->clk_fast; tf += HF;
        if (t->clk_fast) { t->clk = !(nf++ & 1); slow_rise = t->clk; }
        t->eval();
        if (slow_rise && t->dl_wr && want) {
            size_t w = t->dl_addr;
            written++;
            if (w >= SIZE / 2 || seen[w]++ || t->dl_data != word(*want, w)) {
                if (bad_wr++ < 8) fprintf(stderr, "    write %06zx = %04x\n", 2 * w, t->dl_data);
            }
        }
        return slow_rise ? 2 : 0;
    };
    auto until = [&](int what, int n) { while (n) if (edge() == what) n--; };

    t->rst = 1; until(2, 20); t->rst = 0;
    while (!t->mem_ready) edge();

    int fails = 0;
    uint32_t sum0 = 0, words0 = 0;
    for (int a = 1; a < argc; a += 2) {
        std::vector<uint8_t> file = load(argv[a]), exp = load(argv[a + 1]);
        want = &exp; seen.assign(SIZE / 2, 0); written = bad_wr = 0;
        t->allcomplete = 0; until(2, 4);
        bool first = a == 1, early = false;
        for (size_t i = 0; i < SIZE; i += 4) {
            t->bridge_addr = i;
            t->bridge_wr_data = file[i] << 24 | file[i + 1] << 16 | file[i + 2] << 8 | file[i + 3];
            t->bridge_wr = 1; until(1, 1);
            t->bridge_wr = 0; until(1, 69 + rand() % 11);
            if (first && t->rom_loaded) early = true;
            if (!((i + 4) % 0x100000))
                fprintf(stderr, "%zu of 5 MB of %s\n", (i + 4) >> 20, argv[a]);
        }
        if (first && t->rom_loaded) early = true;
        t->allcomplete = 1;
        until(2, 4000);
        bool loaded = t->rom_loaded;

        size_t diff = 0;
        for (size_t w = 0; w < SIZE / 2; w += 4) {
            t->rd_addr = w; t->rd_req = 1;
            while (!(edge() == 2 && t->rd_ack)) {}
            uint64_t d = t->rd_dout;
            t->rd_req = 0; until(2, 2);
            for (int b = 0; b < 8; b++)
                if ((uint8_t)(d >> 8 * b) != exp[2 * w + b] && diff++ < 8)
                    fprintf(stderr, "    SDRAM %06zx = %02x, not %02x\n", 2 * w + b, (uint8_t)(d >> 8 * b), exp[2 * w + b]);
        }
        uint32_t ws = 0;
        for (size_t w = 0; w < SIZE / 2; w++) ws += word(exp, w) * (uint32_t)(2 * w + 1);
        uint32_t sum = t->sum - sum0, words = t->sum_words - words0;
        sum0 = t->sum; words0 = t->sum_words;
        bool ok = sum == ws && words == SIZE / 2 && !diff && !bad_wr && written == SIZE / 2 && loaded && !early && !t->overflow && !t->violations;
        printf("%s %s: %zu words written, %zu wrong or twice, %zu bytes of SDRAM not %s's, rom_loaded %s, overflow %d, SDRAM violations %u, sum %08x of %08x\n",
               ok ? "PASS" : "FAIL", argv[a], written, bad_wr, diff, argv[a + 1],
               early ? "EARLY" : loaded ? "after the last word" : "NEVER", t->overflow, t->violations, sum, ws);
        fails += !ok;
    }
    delete t;
    return fails ? 1 : 0;
}
