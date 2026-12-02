#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
  RM_NES_WIDTH = 256,
  RM_NES_HEIGHT = 224,
  RM_NES_MAX_HEIGHT = 320,
  RM_NES_MAX_WIDTH = RM_NES_WIDTH * RM_NES_MAX_HEIGHT / RM_NES_HEIGHT,
  RM_NES_AUDIO_RATE = 32000,
  RM_NES_AUDIO_MAX = (RM_NES_AUDIO_RATE + 59) / 60,
  RM_NES_A = 1,
  RM_NES_B = 2,
  RM_NES_SELECT = 4,
  RM_NES_START = 8,
  RM_NES_UP = 16,
  RM_NES_DOWN = 32,
  RM_NES_LEFT = 64,
  RM_NES_RIGHT = 128
};

typedef int (*rm_nes_reader)(void *context, void *destination, unsigned size);

enum rm_nes_result {
  RM_NES_OK,
  RM_NES_BUSY,
  RM_NES_IO,
  RM_NES_UNSUPPORTED,
  RM_NES_MEMORY,
  RM_NES_ENGINE,
  RM_NES_FORMAT,
  RM_NES_REGION,
  RM_NES_SIZE
};

enum rm_nes_result rm_nes_open(rm_nes_reader read, void *context, unsigned size);
unsigned rm_nes_mapper(void);
unsigned rm_nes_frame(unsigned buttons, uint16_t *pixels, int16_t *samples);
void rm_nes_set_video_size(unsigned width, unsigned height);
void rm_nes_close(void);

#ifdef __cplusplus
}
#endif
