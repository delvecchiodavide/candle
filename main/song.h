// "Happy Birthday" in music-box style, synthesized on the fly. Plain C, no hardware.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define SONG_RATE 16000

void song_start(void);
void song_stop(void);                       // fades out within a few hundredths of a second
bool song_active(void);
void song_render(int16_t *out, int n);      // mono
