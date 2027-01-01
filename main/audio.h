#pragma once
#include "blow.h"
#include "esp_err.h"
#include <stdbool.h>
esp_err_t audio_start(void);      // microphone and speaker, each in its own task
blow_info_t audio_blow(void);     // latest result: the audio is never kept
void audio_sing(bool on);         // starts "Happy Birthday", or fades it out
bool audio_singing(void);
