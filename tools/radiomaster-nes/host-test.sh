#!/usr/bin/env bash
set -euo pipefail

src=tools/radiomaster-nes
engine=radio/src/radiomaster_nes/nes
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

cc -std=gnu11 -O2 -ffunction-sections -fdata-sections -I"$engine" \
  "$src/smoke_test.c" "$engine/nes_session.c" "$engine/cpu/nes6502.c" \
  "$engine"/nes/{nes,nes_ppu,nes_mmc,nesinput,nes_pal,mmclist}.c \
  "$engine/bitmap.c" "$engine"/mappers/map00{0,1,4,9}.c "$engine/sndhrdw/nes_apu.c" \
  -Wl,--gc-sections -lm -o "$out/smoke_test"

"$out/smoke_test"
