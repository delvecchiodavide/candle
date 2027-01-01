// Detects a blow in the microphone signal. Plain C, no hardware.
#pragma once
#include <stdint.h>

#define BLOW_RATE   16000
#define BLOW_FRAME  256      // samples per call (16 ms)

// Calibrated on the Ball on 2027-01-01: blows from -36 to -27 dB, nearby voice about -65 dB.
#define BLOW_DB_MIN   (-44.0f)  // below: no blow
#define BLOW_DB_MAX   (-32.0f)  // above: full blow

typedef struct {
    float level_db;   // loudness, 0 = maximum
    float low_ratio;  // share of energy in the low frequencies
    float tonal;      // periodicity: high for voice and music, low for a blow
    float strength;   // result, 0..1
} blow_info_t;

void blow_reset(void);
blow_info_t blow_process(const int16_t *samples);
