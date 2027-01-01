#include "scene.h"
#include <math.h>
#include <string.h>

#define W SCENE_W
#define H SCENE_H
#define CX        120.0f
#define WICK_TOP  106.0f
#define FLAME_Y   84            // center of the light
#define GLOW_SHIFT 5
#define GLOW_N    (((120 * 120 + 160 * 160) >> GLOW_SHIFT) + 2)

// How much blowing it takes: a full puff puts it out in ~0.2 s, below a third of full strength never.
#define HEAT_LOSS 7.0f
#define HEAT_GAIN 0.8f

typedef struct { float r, g, b; } rgbf;
typedef struct { float x, y, vx, age, life, size; } puff_t;
typedef struct { float x, y, vx, vy, rot, spin, flip, w, h; uint8_t c; bool on; } paper_t;

#define N_PUFF  18
#define N_PAPER 80

static uint8_t *s_albedo;
static uint8_t s_glow[GLOW_N];
static uint8_t s_flame_lut[256][3];
static puff_t s_puff[N_PUFF];
static paper_t s_paper[N_PAPER];

static bool  s_lit;
static float s_t, s_heat, s_size, s_blow, s_boost, s_out_t, s_room, s_puff_acc, s_bend;
static bool  s_party, s_keep_party;
static uint32_t s_rng = 0x1234567;

static const uint8_t k_paper[6][3] = {
    {255, 82, 96}, {255, 200, 50}, {70, 210, 130}, {70, 160, 255}, {200, 110, 255}, {255, 140, 60}};

static float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static float smooth(float a, float b, float x)
{
    x = clampf((x - a) / (b - a), 0, 1);
    return x * x * (3 - 2 * x);
}
static float rnd(void)   // 0..1
{
    s_rng ^= s_rng << 13; s_rng ^= s_rng >> 17; s_rng ^= s_rng << 5;
    return (s_rng & 0xFFFFFF) / 16777216.0f;
}

// ---------- static artwork: cake and candle ----------

static void blend(int x, int y, rgbf c, float a)
{
    if (x < 0 || y < 0 || x >= W || y >= H || a <= 0) return;
    if (a > 1) a = 1;
    uint8_t *p = s_albedo + (y * W + x) * 3;
    p[0] += (c.r - p[0]) * a;
    p[1] += (c.g - p[1]) * a;
    p[2] += (c.b - p[2]) * a;
}

static void dome(float cx, float cy, float rx, float ry, rgbf c)
{
    for (int y = cy - ry - 2; y <= cy + ry + 2; y++)
        for (int x = cx - rx - 2; x <= cx + rx + 2; x++) {
            float dx = (x - cx) / rx, dy = (y - cy) / ry;
            float d = sqrtf(dx * dx + dy * dy);
            float shade = 1.0f - 0.30f * clampf(dy * 0.5f + 0.5f, 0, 1) - 0.18f * dx * dx;
            blend(x, y, (rgbf){c.r * shade, c.g * shade, c.b * shade}, (1 - d) * ry + 0.5f);
        }
}

static void draw_static(void)
{
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint8_t *p = s_albedo + (y * W + x) * 3;
            float v = y / (float)H;
            p[0] = 34 + 22 * v; p[1] = 24 + 8 * v; p[2] = 62 + 10 * v;
        }

    // pleated paper cup
    for (int y = 200; y < H; y++) {
        float half = 62 - (y - 200) * 0.32f;
        for (int x = CX - half - 1; x <= CX + half + 1; x++) {
            float u = (x - CX) / half;
            float pleat = 0.80f + 0.20f * cosf(asinf(clampf(u, -1, 1)) * 18);
            blend(x, y, (rgbf){90 * pleat, 190 * pleat, 205 * pleat}, half - fabsf(x - CX) + 0.5f);
        }
    }
    // frosting
    dome(CX, 203, 70, 15, (rgbf){255, 150, 185});
    dome(CX, 191, 54, 14, (rgbf){255, 166, 196});
    dome(CX, 180, 36, 11, (rgbf){255, 184, 208});
    // sprinkles
    static const int8_t sp[14][2] = {{-58, 203}, {-44, 209}, {-40, 192}, {-27, 201}, {-24, 184}, {-12, 210}, {-8, 196},
                                     {10, 206}, {20, 194}, {26, 183}, {33, 208}, {42, 196}, {56, 205}, {0, 0}};
    for (int i = 0; i < 13; i++) {
        const uint8_t *c = k_paper[i % 6];
        float ang = i * 1.9f, px = CX + sp[i][0], py = (uint8_t)sp[i][1];
        for (float k = -3; k <= 3; k += 0.5f) {
            float fx = px + cosf(ang) * k, fy = py + sinf(ang) * k;
            for (int yy = fy - 2; yy <= fy + 2; yy++)
                for (int xx = fx - 2; xx <= fx + 2; xx++)
                    blend(xx, yy, (rgbf){c[0], c[1], c[2]}, 1.9f - hypotf(xx - fx, yy - fy));
        }
    }
    // striped candle, shaded like a cylinder
    const float half = 11, top = 116, bot = 180;
    for (int y = top - 4; y <= bot + 4; y++)
        for (int x = CX - half - 1; x <= CX + half + 1; x++) {
            float u = (x - CX) / half, arc = 3.5f * sqrtf(clampf(1 - u * u, 0, 1));
            float cover = clampf(half - fabsf(x - CX) + 0.5f, 0, 1)
                        * clampf(y - (top - arc) + 0.5f, 0, 1) * clampf(bot + arc - y + 0.5f, 0, 1);
            float stripe = sinf((y + asinf(clampf(u, -1, 1)) * 9) * 0.36f);
            float k = smooth(-0.15f, 0.15f, stripe);
            float shade = 1.0f - 0.42f * u * u;
            rgbf c = {(255 * k + 80 * (1 - k)) * shade, (250 * k + 170 * (1 - k)) * shade, (240 * k + 255 * (1 - k)) * shade};
            if (y < top + arc) c = (rgbf){255, 244, 214};   // wax on top
            blend(x, y, c, cover);
        }
    // wick
    for (int y = WICK_TOP; y < 117; y++)
        for (int x = CX - 3; x <= CX + 3; x++)
            blend(x, y, (rgbf){58, 44, 40}, 1.9f - fabsf(x - CX));
}

static void build_luts(void)
{
    for (int i = 0; i < GLOW_N; i++) {
        float d = sqrtf((float)(i << GLOW_SHIFT));
        s_glow[i] = 255 * (0.62f * expf(-d * d / 1900.0f) + 0.38f * expf(-d / 62.0f));
    }
    static const float stop[5][4] = {   // temperature, r, g, b
        {0.00f, 232, 70, 8}, {0.30f, 255, 130, 14}, {0.55f, 255, 190, 46}, {0.78f, 255, 232, 130}, {1.00f, 255, 252, 226}};
    for (int i = 0; i < 256; i++) {
        float t = i / 255.0f;
        int k = 0;
        while (k < 3 && t > stop[k + 1][0]) k++;
        float f = (t - stop[k][0]) / (stop[k + 1][0] - stop[k][0]);
        for (int c = 0; c < 3; c++) s_flame_lut[i][c] = stop[k][c + 1] + (stop[k + 1][c + 1] - stop[k][c + 1]) * f;
    }
}

// ---------- state ----------

void scene_init(uint8_t *albedo)
{
    s_albedo = albedo;
    draw_static();
    build_luts();
    memset(s_puff, 0, sizeof s_puff);
    memset(s_paper, 0, sizeof s_paper);
    s_t = s_size = s_blow = s_boost = s_room = s_bend = 0;
    s_lit = false;
    s_out_t = 100;
    scene_press();
}

bool scene_is_lit(void) { return s_lit; }
void scene_keep_party(bool on) { s_keep_party = on; }

void scene_press(void)
{
    s_boost = 1;
    if (s_lit) return;
    s_lit = true;
    s_heat = 1;
    s_size = 0;
}

static void put_out(void)
{
    s_lit = false;
    s_out_t = 0;
    s_puff_acc = 0;
    s_party = false;
}

static void throw_confetti(void)
{
    for (int i = 0; i < N_PAPER; i++) {
        s_paper[i] = (paper_t){
            .x = rnd() * W, .y = -6 - rnd() * 170, .vx = (rnd() - 0.5f) * 30, .vy = 55 + rnd() * 50,
            .rot = rnd() * 6.28f, .spin = (rnd() - 0.5f) * 7, .flip = rnd() * 6.28f,
            .w = 3.5f + rnd() * 2.5f, .h = 2.0f + rnd() * 1.5f, .c = i % 6, .on = true};
    }
}

void scene_step(float dt, float blow)
{
    s_t += dt;
    s_blow = clampf(blow, 0, 1);
    s_boost *= expf(-dt * 3.5f);

    if (s_lit) {
        s_heat += (HEAT_GAIN - HEAT_LOSS * s_blow * s_blow) * dt;
        if (s_heat > 1) s_heat = 1;
        s_size += (1 - s_size) * (1 - expf(-dt * 6));
        float side = sinf(s_t * 1.7f) + 0.5f * sinf(s_t * 4.3f);
        float target = s_blow * (side > 0 ? 1.0f : -1.0f) * (0.75f + 0.25f * sinf(s_t * 31));
        s_bend += (target - s_bend) * (1 - expf(-dt * 12));
        if (s_heat <= 0) put_out();
    } else {
        s_out_t += dt;
        s_size = 0;
        s_bend = 0;
        s_puff_acc += dt;
        if (s_out_t < 2.4f && s_puff_acc > 0.14f) {
            s_puff_acc = 0;
            for (int i = 0; i < N_PUFF; i++)
                if (s_puff[i].life <= 0) {
                    s_puff[i] = (puff_t){CX, WICK_TOP - 2, (rnd() - 0.5f) * 5, 0, 2.2f + rnd() * 0.5f, 3.5f + rnd()};
                    break;
                }
        }
        if (!s_party && s_out_t > 0.8f) { s_party = true; throw_confetti(); }
    }

    // once the candle is out, the room light slowly comes up
    s_room += ((s_lit ? 0.0f : 1.0f) - s_room) * (1 - expf(-dt * (s_lit ? 5 : 1.8f)));

    for (int i = 0; i < N_PUFF; i++) {
        puff_t *p = &s_puff[i];
        if (p->life <= 0) continue;
        p->age += dt;
        if (p->age >= p->life) { p->life = 0; continue; }
        p->y -= 34 * dt;
        p->x += (p->vx + 16 * sinf(p->y * 0.07f + s_t * 1.1f) * clampf(p->age, 0, 1)) * dt;
    }
    for (int i = 0; i < N_PAPER; i++) {
        paper_t *p = &s_paper[i];
        if (!p->on) continue;
        p->x += (p->vx + 18 * sinf(p->flip * 0.5f)) * dt;
        p->y += p->vy * dt;
        p->rot += p->spin * dt;
        p->flip += 7 * dt;
        if (p->y > H + 8) {
            p->on = s_keep_party && !s_lit;
            p->y = -8 - rnd() * 40;
            p->x = rnd() * W;
        }
    }
}

// ---------- per-frame drawing ----------

// 4x4 dithering: hides the banding of the 16-bit format.
static const uint8_t k_dither[4][4] = {{0, 4, 1, 5}, {6, 2, 7, 3}, {1, 5, 0, 4}, {7, 3, 6, 2}};

static inline uint16_t pack(int r, int g, int b, int x, int y)
{
    int d = k_dither[y & 3][x & 3];
    r += d; g += d >> 1; b += d;
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (b > 255) b = 255;
    uint16_t c = (r >> 3) << 11 | (g >> 2) << 5 | b >> 3;
    return (uint16_t)(c << 8 | c >> 8);
}

static void mix_px(uint16_t *fb, int x, int y, const uint8_t *c, float a)
{
    if (x < 0 || y < 0 || x >= W || y >= H || a <= 0.004f) return;
    if (a > 1) a = 1;
    uint16_t v = fb[y * W + x];
    v = (uint16_t)(v << 8 | v >> 8);
    // the background is already dithered: only round here, to avoid adding more grain
    int r = (v >> 11) * 255 / 31, g = (v >> 5 & 63) * 255 / 63, b = (v & 31) * 255 / 31, k = a * 256;
    r += (c[0] - r) * k >> 8; g += (c[1] - g) * k >> 8; b += (c[2] - b) * k >> 8;
    v = (r * 31 + 127) / 255 << 11 | (g * 63 + 127) / 255 << 5 | (b * 31 + 127) / 255;
    fb[y * W + x] = (uint16_t)(v << 8 | v >> 8);
}

void scene_render(uint16_t *fb)
{
    const float flick = 0.94f + 0.035f * sinf(s_t * 9.1f) + 0.025f * sinf(s_t * 23.7f + 1);
    const float jitter = s_blow * (0.5f * sinf(s_t * 47) + 0.5f * sinf(s_t * 71 + 2));
    const float size = s_size * (0.72f + 0.28f * clampf(s_heat, 0, 1));
    const float ember = s_lit ? 0 : clampf(1 - s_out_t / 1.8f, 0, 1);

    const int light = 256 * clampf(size * flick * (1 - 0.35f * s_blow + 0.12f * jitter) + 0.2f * s_boost * size, 0, 1.2f);
    const int amb_r = 70 + 150 * s_room, amb_g = 66 + 158 * s_room, amb_b = 92 + 140 * s_room;

    const float fh = 64 * size * (0.97f + 0.05f * sinf(s_t * 7.3f) + 0.14f * s_boost) * (1 - 0.42f * s_blow + 0.10f * jitter);
    const float fw = 17 * sqrtf(size) * (1 + 0.22f * s_blow);
    const float base = WICK_TOP + 7;

    for (int y = 0; y < H; y++) {
        const uint8_t *al = s_albedo + y * W * 3;
        uint16_t *out = fb + y * W;
        // the screen is round: no need to compute anything outside the circle
        int dy0 = 2 * y - 239, half = 0;
        while (4 * half * half + dy0 * dy0 < 242 * 242 && half < 120) half++;
        const int x0 = 120 - half, x1 = 120 + half;
        memset(out, 0, W * sizeof *out);

        bool has_flame = false;
        float v = 0, inv_w = 0, cx = CX;
        if (fh > 2) {
            v = (base - y) / fh;
            if (v > 0 && v < 1) {
                float w = fw * 2.35f * sqrtf(v) * (1 - v) * (1 + 0.25f * v);
                if (w > 0.4f) {
                    has_flame = true;
                    inv_w = 1 / w;
                    cx = CX + s_bend * 46 * v * v + (2.6f * sinf(s_t * 5.3f - v * 4) + 3.5f * jitter) * v;
                }
            }
        }
        const int gy = (y - FLAME_Y) * (y - FLAME_Y);
        for (int x = x0; x < x1; x++) {
            const uint8_t *p = al + x * 3;
            int dx = x - 120;
            int gl = s_glow[(dx * dx + gy) >> GLOW_SHIFT] * light >> 8;
            int r = (p[0] * (amb_r + gl) >> 8) + (gl * 92 >> 8);
            int g = (p[1] * (amb_g + (gl * 210 >> 8)) >> 8) + (gl * 44 >> 8);
            int b = (p[2] * (amb_b + (gl * 130 >> 8)) >> 8) + (gl * 10 >> 8);
            if (has_flame) {
                float u = (x - cx) * inv_w, e = 1 - u * u;
                if (e > 0) {
                    float temp = clampf(e * (1.18f - 0.62f * v), 0, 1);
                    const uint8_t *c = s_flame_lut[(int)(temp * 255)];
                    float a = clampf(e * 3.2f, 0, 1) * clampf((1 - v) * 7, 0, 1);
                    float blue = clampf(1 - v * 5.5f, 0, 1);
                    a *= 1 - 0.55f * blue;
                    int k = a * 256, q = blue * 200;
                    int fr = c[0] + ((70 - c[0]) * q >> 8), fg = c[1] + ((120 - c[1]) * q >> 8), fb_ = c[2] + ((255 - c[2]) * q >> 8);
                    r += (fr - r) * k >> 8; g += (fg - g) * k >> 8; b += (fb_ - b) * k >> 8;
                }
            }
            out[x] = pack(r, g, b, x, y);
        }
    }

    if (ember > 0) {
        static const uint8_t c[3] = {255, 96, 24};
        for (int y = -5; y <= 5; y++)
            for (int x = -5; x <= 5; x++)
                mix_px(fb, 120 + x, (int)WICK_TOP + 1 + y, c, ember * (1.15f - sqrtf(x * x + y * y) * 0.27f));
    }
    for (int i = 0; i < N_PUFF; i++) {
        const puff_t *p = &s_puff[i];
        if (p->life <= 0) continue;
        static const uint8_t c[3] = {205, 205, 218};
        float k = p->age / p->life, rad = p->size + 11 * k, a = 0.34f * (1 - k) * smooth(0, 0.12f, k), inv = 1 / (rad * rad);
        for (int y = p->y - rad; y <= p->y + rad; y++)
            for (int x = p->x - rad; x <= p->x + rad; x++) {
                float q = 1 - ((x - p->x) * (x - p->x) + (y - p->y) * (y - p->y)) * inv;
                if (q > 0) mix_px(fb, x, y, c, a * q * q);
            }
    }
    for (int i = 0; i < N_PAPER; i++) {
        const paper_t *p = &s_paper[i];
        if (!p->on || p->y < -8) continue;
        float cs = cosf(p->rot), sn = sinf(p->rot), f = cosf(p->flip), hh = p->h * (0.25f + 0.75f * fabsf(f));
        uint8_t c[3];
        for (int j = 0; j < 3; j++) c[j] = k_paper[p->c][j] * (f > 0 ? 1.0f : 0.72f);
        for (int y = p->y - 7; y <= p->y + 7; y++)
            for (int x = p->x - 7; x <= p->x + 7; x++) {
                float dx = x - p->x, dy = y - p->y;
                float ex = p->w - fabsf(dx * cs + dy * sn), ey = hh - fabsf(dy * cs - dx * sn);
                mix_px(fb, x, y, c, clampf((ex < ey ? ex : ey) + 0.5f, 0, 1));
            }
    }
}
