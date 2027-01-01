#include "blow.h"
#include <math.h>
#include <string.h>

// A blow on the microphone is loud noise, concentrated at low frequencies and not periodic.
// Voice can be loud and low, but it is periodic; a hiss is not low.

#define DECIM     8                       // 16 kHz -> 2 kHz
#define HIST      128                     // 64 ms at 2 kHz
#define LAG_MIN   4                       // 500 Hz
#define LAG_MAX   32                      // 62 Hz
#define STEP      (BLOW_FRAME / DECIM)

static float s_dc, s_lp1, s_lp2, s_strength;
static float s_hist[HIST];

static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static float smooth(float a, float b, float x)
{
    x = clamp01((x - a) / (b - a));
    return x * x * (3 - 2 * x);
}

void blow_reset(void)
{
    s_dc = s_lp1 = s_lp2 = s_strength = 0;
    memset(s_hist, 0, sizeof s_hist);
}

// Peak of the normalized autocorrelation after the first zero crossing.
static float periodicity(void)
{
    int crossed = 0;
    float best = 0;
    for (int lag = 1; lag <= LAG_MAX; lag++) {
        float xy = 0, xx = 1e-9f, yy = 1e-9f;
        for (int i = lag; i < HIST; i++) {
            float a = s_hist[i], b = s_hist[i - lag];
            xy += a * b; xx += a * a; yy += b * b;
        }
        float r = xy / sqrtf(xx * yy);
        if (r < 0) crossed = 1;
        if (crossed && lag >= LAG_MIN && r > best) best = r;
    }
    return best;
}

blow_info_t blow_process(const int16_t *samples)
{
    float total = 0, low = 0;
    memmove(s_hist, s_hist + STEP, (HIST - STEP) * sizeof(float));
    float *out = s_hist + HIST - STEP;

    for (int i = 0; i < BLOW_FRAME; i++) {
        float x = samples[i] / 32768.0f;
        s_dc += (x - s_dc) * 0.016f;          // removes the DC offset (~40 Hz)
        x -= s_dc;
        s_lp1 += (x - s_lp1) * 0.226f;        // low-pass (~600 Hz, 2 poles)
        s_lp2 += (s_lp1 - s_lp2) * 0.226f;
        total += x * x;
        low += s_lp2 * s_lp2;
        if (i % DECIM == DECIM - 1) *out++ = s_lp2;
    }

    blow_info_t r;
    r.level_db = 10 * log10f(total / BLOW_FRAME + 1e-10f);
    r.low_ratio = low / (total + 1e-9f);
    r.tonal = periodicity();

    float raw = clamp01((r.level_db - BLOW_DB_MIN) / (BLOW_DB_MAX - BLOW_DB_MIN))
              * smooth(0.08f, 0.13f, r.low_ratio)
              * (1 - smooth(0.50f, 0.75f, r.tonal));
    s_strength += (raw - s_strength) * (raw > s_strength ? 0.40f : 0.15f);
    r.strength = s_strength;
    return r;
}
