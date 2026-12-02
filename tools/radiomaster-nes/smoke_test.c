#include "nes_session.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { RomSize = 262160 };
static uint8_t rom[RomSize];
static uint16_t pixels[RM_NES_WIDTH * RM_NES_HEIGHT];
static uint16_t scaled[RM_NES_MAX_WIDTH * RM_NES_MAX_HEIGHT + 1];
static int16_t samples[RM_NES_AUDIO_MAX];

struct reader {
  unsigned offset;
  unsigned limit;
};

static int read_rom(void *context, void *destination, unsigned size)
{
  struct reader *file = context;
  if (size > file->limit - file->offset) return 0;
  memcpy(destination, rom + file->offset, size);
  file->offset += size;
  return 1;
}

static void test_chr_latch(void)
{
  uint8_t program[] = {
    0xa9, 0x00, 0x8d, 0x00, 0x20,   // One-byte VRAM increments
    0xa9, 0x02, 0x8d, 0x00, 0xb0,   // Bank 2 when the low latch is FD
    0xa9, 0x03, 0x8d, 0x00, 0xc0,   // Bank 3 while the latch is FE
    0xa9, 0x3f, 0x8d, 0x06, 0x20,   // Palette at $3f00
    0xa9, 0x00, 0x8d, 0x06, 0x20,
    0xa9, 0x0f, 0x8d, 0x07, 0x20,   // Black backdrop
    0xa9, 0x30, 0x8d, 0x07, 0x20,   // White for pattern value 1
    0xa9, 0x20, 0x8d, 0x06, 0x20,   // Name table at $2000
    0xa9, 0x00, 0x8d, 0x06, 0x20,
    0xa9, 0xfd, 0x8d, 0x07, 0x20,   // Trigger FD on the first tile
    0xa9, 0x03, 0x8d, 0x05, 0x20,   // Fine X scroll exercises overdraw
    0xa9, 0x00, 0x8d, 0x05, 0x20,
    0xa9, 0x08, 0x8d, 0x01, 0x20,   // Enable the background with left masking
    0x4c, 0x00, 0xe0                // Remain in the idle loop
  };
  program[sizeof(program) - 2] = sizeof(program) - 3;
  memcpy(rom + 16 + 15 * 8192, program, sizeof(program));
  memset(rom + 16 + 131072 + 2 * 4096, 0xff, 8);

  struct reader read = {0, RomSize};
  assert(rm_nes_open(read_rom, &read, RomSize) == RM_NES_OK);
  for (int i = 0; i < 4; ++i) rm_nes_frame(0, pixels, samples);
  assert(pixels[20] == 0xffff && pixels[0] != pixels[20]);
  rm_nes_close();
}

int main(void)
{
  // Original synthetic ROM, no commercial game data. Configure the backdrop
  // from the A button and select a switchable MMC2 PRG bank at $A000.
  const uint8_t header[] = {'N', 'E', 'S', 0x1a, 8, 16, 0x90};
  memcpy(rom, header, sizeof(header));

  const uint8_t program[] = {
    0xa9, 0x01, 0x8d, 0x15, 0x40,   // Enable pulse channel 1
    0xa9, 0x3f, 0x8d, 0x00, 0x40,   // Constant volume and length halt
    0xa9, 0x80, 0x8d, 0x02, 0x40,   // Timer low byte
    0xa9, 0x08, 0x8d, 0x03, 0x40,   // Timer high byte and length
    0xa9, 0x01,             // LDA #1
    0x8d, 0x00, 0xa0,       // STA $A000 (MMC2 bank 1 at $8000)
    0x4c, 0xfe, 0x9f        // JMP $9ffe
  };
  memcpy(rom + 16 + 15 * 8192, program, sizeof(program));
  rom[16 + 131072 - 4] = 0x00;
  rom[16 + 131072 - 3] = 0xe0;
  const uint8_t bank[] = {
    0xa9, 0x01, 0x8d, 0x16, 0x40,   // Strobe controller
    0xa9, 0x00, 0x8d, 0x16, 0x40,
    0xa9, 0x3f, 0x8d, 0x06, 0x20,   // Set PPU address $3f00
    0xa9, 0x00, 0x8d, 0x06, 0x20,
    0xad, 0x16, 0x40,               // Read A bit
    0x29, 0x01,
    0x09, 0x20,                     // Palette colour $20 or $21
    0x8d, 0x07, 0x20,
    0x4c, 0x00, 0x80
  };
  memcpy(rom + 16 + 8192, bank, sizeof(bank));

  // Jump back to $8000 using an operand crossing the non-contiguous
  // switchable/fixed PRG bank boundary.
  rom[16 + 2 * 8192 - 2] = 0x4c;
  rom[16 + 2 * 8192 - 1] = 0x00;
  rom[16 + 13 * 8192] = 0x80;

  struct reader read = {0, 15};
  assert(rm_nes_open(read_rom, &read, RomSize) == RM_NES_IO);
  read = (struct reader){0, RomSize - 1};
  assert(rm_nes_open(read_rom, &read, RomSize) == RM_NES_IO);
  read = (struct reader){0, RomSize - 1};
  assert(rm_nes_open(read_rom, &read, RomSize - 1) == RM_NES_SIZE);
  rom[6] = 0xc0;
  read = (struct reader){0, RomSize};
  assert(rm_nes_open(read_rom, &read, RomSize) == RM_NES_UNSUPPORTED);
  rom[6] = 0x90;

  for (int attempt = 0; attempt < 3; ++attempt) {
    read = (struct reader){0, RomSize};
    assert(rm_nes_open(read_rom, &read, RomSize) == RM_NES_OK);
    assert(rm_nes_open(read_rom, &read, RomSize) == RM_NES_BUSY);
    unsigned generated = 0;
    int audible = 0;
    for (int frame = 0; frame < 3; ++frame) {
      unsigned count = rm_nes_frame(0, pixels, samples);
      generated += count;
      for (unsigned i = 0; i < count; ++i)
        audible |= samples[i] != 0;
    }
    assert(generated == 1600 && audible);
    uint16_t colour = pixels[0];
    assert(colour != 0);
    for (int frame = 0; frame < 4; ++frame) rm_nes_frame(RM_NES_A, pixels, samples);
    assert(pixels[0] != 0 && pixels[0] != colour);
    rm_nes_close();
    rm_nes_close();
  }
  test_chr_latch();
  const unsigned mappers[] = {0, 1, 4};
  for (unsigned index = 0; index < sizeof(mappers) / sizeof(*mappers); ++index) {
    const unsigned mapper = mappers[index];
    memset(rom + 16, 0, sizeof(rom) - 16);
    rom[4] = mapper ? 4 : 1;
    rom[5] = mapper == 4 ? 1 : 0;
    rom[6] = mapper << 4;
    const unsigned prg_end = 16 + rom[4] * 16384;
    const unsigned size = prg_end + rom[5] * 8192;
    unsigned bank_offset = 16;
    rom[prg_end - 3] = 0x80;
    if (mapper == 1) {
      // Reset in fixed bank and serially select PRG bank 1 at $8000.
      const uint8_t select[] = {
        0xa2, 0x05, 0xa9, 0x01, 0x8d, 0x00, 0xe0, 0x4a,
        0xca, 0xd0, 0xf9, 0x4c, 0x00, 0x80
      };
      memcpy(rom + prg_end - 16384, select, sizeof(select));
      rom[prg_end - 3] = 0xc0;
      bank_offset += 16384;
    } else if (mapper == 4) {
      // Select 8 KiB PRG bank 1, then jump to the banked window.
      const uint8_t select[] = {
        0xa9, 0x06, 0x8d, 0x00, 0x80, 0xa9, 0x01, 0x8d, 0x01, 0x80,
        0x4c, 0x00, 0x80
      };
      memcpy(rom + prg_end - 8192, select, sizeof(select));
      rom[prg_end - 3] = 0xe0;
      bank_offset += 8192;
    }
    memcpy(rom + bank_offset, bank, sizeof(bank));
    read = (struct reader){0, size};
    rom[9] = 1;
    assert(rm_nes_open(read_rom, &read, size) == RM_NES_REGION);
    rom[9] = 0;
    read = (struct reader){0, size};
    assert(rm_nes_open(read_rom, &read, size) == RM_NES_OK);
    rm_nes_set_video_size(RM_NES_WIDTH, RM_NES_HEIGHT);
    for (int frame = 0; frame < 4; ++frame) rm_nes_frame(0, pixels, samples);
    uint16_t colour = pixels[0];
    assert(colour != 0);

    rm_nes_set_video_size(RM_NES_MAX_WIDTH, RM_NES_MAX_HEIGHT);
    scaled[RM_NES_MAX_WIDTH * RM_NES_MAX_HEIGHT] = 0x1234;
    assert(rm_nes_frame(RM_NES_A, NULL, samples) > 0);
    for (int frame = 0; frame < 4; ++frame) rm_nes_frame(RM_NES_A, scaled, samples);
    assert(scaled[0] != colour && scaled[0] != 0);
    assert(scaled[RM_NES_MAX_WIDTH * RM_NES_MAX_HEIGHT - 1] == scaled[0]);
    assert(scaled[RM_NES_MAX_WIDTH * RM_NES_MAX_HEIGHT] == 0x1234);
    rm_nes_close();
  }
  // Boot every additional mapper with the same program in every 8 KiB bank.
  // Read a trainer byte at $7000 and use it to set the visible backdrop.
  const unsigned extra[] = {2, 3, 7, 8, 10, 11, 15, 16, 18, 21, 22, 23, 25, 32, 33, 34, 41, 46, 64, 65, 66, 70, 73, 75, 78, 79, 85, 87, 93, 94, 160, 229, 231};
  const unsigned size = 16 + 512 + 32768 + 8192;
  for (unsigned i = 0; i < sizeof(extra) / sizeof(*extra); ++i) {
    memset(rom, 0, size);
    memcpy(rom, header, 4);
    rom[4] = 2;
    rom[5] = 1;
    rom[6] = (extra[i] << 4) | 12;
    rom[7] = (extra[i] & 0xf0) | 8;
    rom[16] = 0x30;
    for (unsigned page = 0; page < 4; ++page) {
      uint8_t *base = rom + 528 + page * 8192;
      const uint8_t boot[] = {0xa9,0x3f,0x8d,6,0x20,0xa9,0,0x8d,6,0x20,
                              0xad,0,0x70,0x8d,7,0x20,0x4c,16,0x80};
      memcpy(base, boot, sizeof(boot));
      base[8192 - 3] = 0x80;
    }
    read = (struct reader){0, size};
    assert(rm_nes_open(read_rom, &read, size) == RM_NES_OK);
    rm_nes_set_video_size(RM_NES_WIDTH, RM_NES_HEIGHT);
    for (int frame = 0; frame < 3; ++frame) rm_nes_frame(0, pixels, samples);
    assert(pixels[0] == 0xffff);
    rm_nes_close();
  }
  puts("NROM, MMC1/MMC3 PRG, MMC2 PRG/CHR, scaled RGB565, input, PCM and loader checks passed");
}
