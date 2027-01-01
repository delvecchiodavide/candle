// Test on the computer: blow detection and scene drawing.
#include "../main/blow.h"
#include "../main/scene.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
static void check(int ok, const char *what, float v) { printf("%s  %-46s %.2f\n", ok ? "OK  " : "FAIL", what, v); fails += !ok; }
static float white(void) { return rand() / (float)RAND_MAX * 2 - 1; }

enum { BLOW, PUFF, SOFT, VOICE_M, VOICE_K, HUM, HISS, QUIET, CLAP };
static float lp1, lp2, ph;
static float sample(int kind, int i)
{
    float t = i / (float)BLOW_RATE, n = white();
    lp1 += (n - lp1) * 0.06f; lp2 += (lp1 - lp2) * 0.25f;
    float wind = lp2 * (1 + 0.4f * sinf(t * 21)), f0, s = 0;
    switch (kind) {
    case BLOW: return wind * 0.20f + n * 0.055f;
    case PUFF: return fmodf(t, 1.0f) > 0.5f && fmodf(t, 1.0f) < 0.72f ? wind * 0.20f + n * 0.055f : n * 0.0001f;
    case SOFT: return (wind * 0.20f + n * 0.055f) * 0.22f;
    case VOICE_M: case VOICE_K:
        f0 = (kind == VOICE_M ? 115 : 290) * (1 + 0.04f * sinf(t * 5));
        ph += f0 / BLOW_RATE;
        for (int h = 1; h * f0 < 3500; h++) {
            float f = h * f0, a = 1 / (1 + powf((f - 600) / 250, 2)) + 0.6f / (1 + powf((f - 1300) / 300, 2)) + 0.25f / h;
            s += a * sinf(6.28318f * h * ph);
        }
        return s * 0.22f * (0.6f + 0.4f * sinf(t * 18));
    case HUM: ph += 120.0f / BLOW_RATE; return 0.5f * sinf(6.28318f * ph) + 0.1f * sinf(12.566f * ph) + n * 0.01f;
    case HISS: return n * 0.35f;
    case CLAP: { float k = fmodf(t, 0.7f); return n * 0.9f * expf(-k * 60) + wind * 2 * expf(-k * 40); }
    default: return n * 0.004f;
    }
}

// Feeds audio to the detector and the candle: returns the seconds until it goes out, or -1.
static float run(int kind, float secs, float *peak, blow_info_t *avg)
{
    int16_t b[BLOW_FRAME];
    float out = -1; int n = 0;
    blow_reset(); lp1 = lp2 = ph = 0; *peak = 0; memset(avg, 0, sizeof *avg);
    scene_press(); for (int i = 0; i < 60; i++) scene_step(0.025f, 0);
    int frames = secs * BLOW_RATE / BLOW_FRAME;
    for (int f = 0; f < frames; f++, n++) {
        for (int i = 0; i < BLOW_FRAME; i++) {
            float v = sample(kind, f * BLOW_FRAME + i);
            b[i] = 32767 * (v > 1 ? 1 : v < -1 ? -1 : v);
        }
        blow_info_t r = blow_process(b);
        if (r.strength > *peak) *peak = r.strength;
        avg->level_db += r.level_db; avg->low_ratio += r.low_ratio; avg->tonal += r.tonal;
        scene_step(BLOW_FRAME / (float)BLOW_RATE, r.strength);
        if (out < 0 && !scene_is_lit()) out = f * BLOW_FRAME / (float)BLOW_RATE;
    }
    avg->level_db /= n; avg->low_ratio /= n; avg->tonal /= n;
    return out;
}

// ---- contact sheet as BMP ----
#define COLS 4
#define ROWS 3
static uint8_t sheet[ROWS * 240][COLS * 240][3];
static uint16_t fb[240 * 240];
static void shot(int n)
{
    scene_render(fb);
    for (int y = 0; y < 240; y++) for (int x = 0; x < 240; x++) {
        uint16_t v = fb[y * 240 + x]; v = v << 8 | v >> 8;
        uint8_t *p = sheet[n / COLS * 240 + y][n % COLS * 240 + x];
        p[2] = (v >> 11) << 3; p[1] = (v >> 5 & 63) << 2; p[0] = (v & 31) << 3;
    }
}
static void advance(float s, float blow) { for (float t = 0; t < s; t += 0.025f) scene_step(0.025f, blow); }

int main(int argc, char **argv)
{
    static uint8_t albedo[SCENE_ALBEDO_BYTES];
    scene_init(albedo);
    static const struct { int kind; const char *name; int must; } T[] = {
        {BLOW, "firm blow: goes out", 1}, {PUFF, "short puff (220 ms): goes out", 1}, {SOFT, "gentle blow: stays lit", 0}, {VOICE_M, "adult voice: stays lit", 0},
        {VOICE_K, "child voice: stays lit", 0}, {HUM, "low hum: stays lit", 0}, {HISS, "loud hiss: stays lit", 0},
        {CLAP, "clapping: stays lit", 0}, {QUIET, "silence: stays lit", 0}};
    for (unsigned i = 0; i < sizeof T / sizeof T[0]; i++) {
        float pk; blow_info_t a;
        float s = run(T[i].kind, 5, &pk, &a);
        check(T[i].must ? (s > 0.1f && s < 1.5f) : s < 0, T[i].name, s);
        printf("        peak=%.2f db=%.1f low=%.2f tonal=%.2f\n", pk, a.level_db, a.low_ratio, a.tonal);
        if (T[i].kind == SOFT) check(pk > 0.1f, "gentle blow: the flame flickers", pk);
    }

    scene_init(albedo);
    advance(0.15f, 0); shot(0); advance(1.5f, 0); shot(1); advance(0.4f, 0); shot(2); advance(0.5f, 0.3f); shot(3);
    advance(0.1f, 0.9f); shot(4); advance(1.0f, 1);
    check(!scene_is_lit(), "scene: full blow puts it out", scene_is_lit());
    shot(5); advance(0.7f, 0); shot(6); advance(0.8f, 0); shot(7); advance(0.8f, 0); shot(8); advance(3, 0); shot(9);
    scene_press(); advance(0.2f, 0); shot(10); advance(1, 0); shot(11);
    check(scene_is_lit(), "scene: the button relights it", scene_is_lit());

    if (argc > 1) {
        FILE *f = fopen(argv[1], "wb");
        int w = COLS * 240, h = ROWS * 240; uint32_t sz = w * h * 3;
        uint8_t hd[54] = {'B', 'M'}; uint32_t v[] = {sz + 54, 0, 54, 40, (uint32_t)w, (uint32_t)-h, 1 | 24 << 16, 0, sz};
        memcpy(hd + 2, v, sizeof v);
        fwrite(hd, 1, 54, f); fwrite(sheet, 1, sz, f); fclose(f);
    }
    printf("%s\n", fails ? "TESTS FAILED" : "ALL TESTS PASSED");
    return fails != 0;
}
