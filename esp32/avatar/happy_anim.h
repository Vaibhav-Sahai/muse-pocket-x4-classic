// Original Muse Pocket placeholder. SPDX-License-Identifier: Apache-2.0
#pragma once
#include <stdint.h>
#define HAPPY_ANIM_WIDTH 56
#define HAPPY_ANIM_HEIGHT 59
#define HAPPY_ANIM_FRAMES 2 // awake, asleep
#define HAPPY_ANIM_FRAME_MS 40
extern const uint16_t happy_anim_palette[];
extern const uint8_t happy_anim_frames[HAPPY_ANIM_FRAMES][HAPPY_ANIM_HEIGHT * HAPPY_ANIM_WIDTH];
