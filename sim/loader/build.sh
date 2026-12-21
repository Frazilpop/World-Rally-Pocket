#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Build the ROM loader's bench. Run from the repository root.
#   sim/loader/build.sh                        build/obj_loader/tb_loader
#   build/obj_loader/tb_loader new.rom old.rom [more pairs]   (tb_loader.cpp)
# LOADER= another pocket_rom_loader.sv, OBJ= another build folder.
set -euo pipefail
OBJ="${OBJ:-build/obj_loader}"
mkdir -p "$OBJ" build/tmp
export TMPDIR="$PWD/build/tmp"
verilator --cc --exe --build -j 0 -O3 --x-assign fast --x-initial 0 \
  -Wno-fatal -Wno-lint -Wno-style -Wno-TIMESCALEMOD \
  --top-module tb_loader --Mdir "$OBJ" -o tb_loader -CFLAGS -O2 \
  sim/loader/tb_loader.sv sim/loader/dcfifo.sv third_party/pocket-utils/ip/data_loader.sv \
  "${LOADER:-pocket/src/fpga/core/pocket_rom_loader.sv}" \
  rtl/top/wrally_romsum.sv \
  rtl/mem/kaneko_sdram_x2.sv rtl/mem/kaneko_sdram.sv sim/mem/sdram_model.sv \
  sim/loader/tb_loader.cpp
