#include "nes_session.h"

#include <stdlib.h>
#include <string.h>

#include "noftypes.h"
#include "gui.h"
#include "nes/nes.h"
#include "nes/nes_rom.h"
#include "nes/nesinput.h"
#include "sndhrdw/nes_apu.h"

enum { BankSize = 8192, Overdraw = 8, Pitch = RM_NES_WIDTH + 2 * Overdraw };

static nes_t *session;
static rominfo_t *pending_cart;
static bitmap_t *surface;
static uint8_t *indexed_pixels;
static unsigned audio_phase;
static unsigned video_width = RM_NES_WIDTH, video_height = RM_NES_HEIGHT;
static uint8_t video_x[RM_NES_MAX_WIDTH];
static uint8_t video_y[RM_NES_MAX_HEIGHT];

void rm_nes_set_video_size(unsigned width, unsigned height)
{
  if (!width || !height || width > RM_NES_MAX_WIDTH || height > RM_NES_MAX_HEIGHT)
    return;
  video_width = width;
  video_height = height;
  for (unsigned x = 0; x < width; ++x)
    video_x[x] = x * RM_NES_WIDTH / width;
  for (unsigned y = 0; y < height; ++y)
    video_y[y] = y * RM_NES_HEIGHT / height;
}
static nesinput_t pad = {INP_JOYPAD0, 0};

rgb_t gui_pal[GUI_TOTALCOLORS];
uint16 myPalette[256];

void *_my_malloc(int size, char *file, int line)
{
  (void)file;
  (void)line;
  return size > 0 ? calloc(1, (size_t)size) : NULL;
}

void _my_free(void **data, char *file, int line)
{
  (void)file;
  (void)line;
  free(*data);
  *data = NULL;
}

void nofrendo_log_assert(int expr, int line, const char *file, char *msg)
{
  (void)expr;
  (void)line;
  (void)file;
  (void)msg;
}

int nofrendo_log_printf(const char *format, ...)
{
  (void)format;
  return 0;
}

void osd_getsoundinfo(sndinfo_t *info)
{
  info->sample_rate = RM_NES_AUDIO_RATE;
  info->bps = 16;
}

void vid_setpalette(rgb_t *pal)
{
  for (unsigned i = 0; i < 256; ++i)
    myPalette[i] = ((pal[i].r & 0xF8) << 8) | ((pal[i].g & 0xFC) << 3) | (pal[i].b >> 3);
}

bitmap_t *vid_getbuffer(void)
{
  return surface;
}

rominfo_t *rom_load(const char *filename)
{
  (void)filename;
  rominfo_t *cart = pending_cart;
  pending_cart = NULL;
  return cart;
}

void rom_free(rominfo_t **cart)
{
  if (!*cart) return;
  free((*cart)->rom);
  free((*cart)->vrom);
  free((*cart)->sram);
  free((*cart)->vram);
  free(*cart);
  *cart = NULL;
}

void nes_step_frame(void);

void rm_nes_close(void)
{
  nes_destroy(&session);
  bmp_destroy(&surface);
  free(indexed_pixels);
  indexed_pixels = NULL;
  pad.data = 0;
  audio_phase = 0;
}

enum rm_nes_result rm_nes_open(rm_nes_reader read, void *context, unsigned size)
{
  if (session) return RM_NES_BUSY;

  uint8_t header[16];
  if (size < sizeof(header)) return RM_NES_SIZE;
  if (!read(context, header, sizeof(header))) return RM_NES_IO;

  // iNES 1.0, single cartridge system, no trainer or four-screen VRAM.
  if (memcmp(header, "NES\x1a", 4) || (header[6] & 0x0C) || (header[7] & 0x0F))
    return RM_NES_FORMAT;
  if (header[9] & 1) return RM_NES_REGION;

  const unsigned mapper = (header[6] >> 4) | (header[7] & 0xF0);
  const unsigned prg = header[4], chr = header[5];
  switch (mapper) {
    case 0:
      if (!prg || prg > 2 || chr > 1) return RM_NES_SIZE;
      break;
    case 1:
      if (prg < 2 || prg > 16 || chr > 16) return RM_NES_SIZE;
      break;
    case 4:
      if (prg < 2 || prg > 16 || !chr || chr > 16) return RM_NES_SIZE;
      break;
    case 9:
      if (prg != 8 || chr != 16) return RM_NES_SIZE;
      break;
    default:
      return RM_NES_UNSUPPORTED;
  }

  const unsigned prg_size = prg * 2 * BankSize, chr_size = chr * BankSize;
  if (size != sizeof(header) + prg_size + chr_size) return RM_NES_SIZE;

  rominfo_t *cart = calloc(1, sizeof(*cart));
  if (!cart) return RM_NES_MEMORY;
  cart->rom_banks = prg;
  cart->vrom_banks = chr;
  cart->sram_banks = 8;
  cart->vram_banks = chr ? 0 : 1;
  cart->mapper_number = mapper;
  cart->mirror = header[6] & 1 ? MIRROR_VERT : MIRROR_HORIZ;
  cart->rom = malloc(prg_size);
  if (chr) cart->vrom = malloc(chr_size);
  else cart->vram = calloc(1, BankSize);
  cart->sram = calloc(1, BankSize);
  if (!cart->rom || (!cart->vrom && !cart->vram) || !cart->sram) {
    rom_free(&cart);
    return RM_NES_MEMORY;
  }
  if (!read(context, cart->rom, prg_size) ||
      (chr && !read(context, cart->vrom, chr_size))) {
    rom_free(&cart);
    return RM_NES_IO;
  }

  indexed_pixels = calloc(NES_SCREEN_HEIGHT, Pitch);
  if (indexed_pixels)
    surface = bmp_createhw(indexed_pixels, RM_NES_WIDTH, NES_SCREEN_HEIGHT, Pitch);
  if (surface) {
    for (unsigned y = 0; y < NES_SCREEN_HEIGHT; ++y)
      surface->line[y] += Overdraw;
    session = nes_create();
  }
  if (!session) {
    rom_free(&cart);
    rm_nes_close();
    return RM_NES_MEMORY;
  }

  pending_cart = cart;
  if (nes_insertcart("", session)) {
    // Nofrendo destroys the machine and cartridge on failure.
    session = NULL;
    rm_nes_close();
    return RM_NES_ENGINE;
  }

  static int registered;
  if (!registered) {
    input_register(&pad);
    registered = 1;
  }
  input_strobe();
  return RM_NES_OK;
}

unsigned rm_nes_frame(unsigned buttons, uint16_t *pixels, int16_t *samples)
{
  if (!session) return 0;
  pad.data = buttons;
  nes_step_frame();

  audio_phase += RM_NES_AUDIO_RATE;
  const unsigned count = audio_phase / 60;
  audio_phase %= 60;
  apu_process(samples, count);

  if (!pixels) return count;
  if (video_width == RM_NES_WIDTH && video_height == RM_NES_HEIGHT) {
    for (unsigned y = 0; y < RM_NES_HEIGHT; ++y) {
      const uint8_t *line = surface->line[y + 8];
      for (unsigned x = 0; x < RM_NES_WIDTH; ++x)
        *pixels++ = myPalette[line[x]];
    }
    return count;
  }

  for (unsigned y = 0; y < video_height; ++y, pixels += video_width) {
    if (y && video_y[y] == video_y[y - 1]) {
      memcpy(pixels, pixels - video_width, video_width * sizeof(*pixels));
    } else {
      const uint8_t *line = surface->line[video_y[y] + 8];
      for (unsigned x = 0; x < video_width; ++x)
        pixels[x] = myPalette[line[video_x[x]]];
    }
  }
  return count;
}
