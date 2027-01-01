// The candle: state, animation and drawing. Plain C, no hardware.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define SCENE_W 240
#define SCENE_H 240
#define SCENE_ALBEDO_BYTES (SCENE_W * SCENE_H * 3)

void scene_init(uint8_t *albedo);              // buffer of SCENE_ALBEDO_BYTES
void scene_press(void);                        // button: relights, or livens up the flame
void scene_step(float dt, float blow);         // blow: 0..1
void scene_render(uint16_t *fb);               // RGB565 big-endian, 240x240
bool scene_is_lit(void);
void scene_keep_party(bool on);                // while true, the confetti keeps falling
