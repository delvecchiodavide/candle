#include "song.h"
#include <math.h>
#include <string.h>

#define BEAT    0.42f       // seconds per quarter note
#define VOICES  12
#define TABLE   1024
#define TAIL    1.2f        // ring-out after the last note

typedef struct { uint8_t midi; float beats; } note_t;
typedef struct { uint32_t phase, step; float amp, decay, attack; } voice_t;

// F major, high enough for a small speaker.
static const note_t k_melody[] = {
    {72, .75f}, {72, .25f}, {74, 1}, {72, 1}, {77, 1}, {76, 2},
    {72, .75f}, {72, .25f}, {74, 1}, {72, 1}, {79, 1}, {77, 2},
    {72, .75f}, {72, .25f}, {84, 1}, {81, 1}, {77, 1}, {76, 1}, {74, 1.5f},
    {82, .75f}, {82, .25f}, {81, 1}, {77, 1}, {79, 1}, {77, 3}};
#define N_MELODY (int)(sizeof k_melody / sizeof k_melody[0])

// Accompaniment: a chord on the second and third beat of every bar.
static const uint8_t k_chord[8][3] = {{65, 69, 72}, {64, 67, 70}, {64, 67, 70}, {65, 69, 72},
                                      {65, 69, 72}, {65, 70, 74}, {65, 69, 72}, {65, 69, 72}};

static float s_table[TABLE];
static voice_t s_voice[VOICES];
static int s_note, s_next_note, s_chord, s_next_chord, s_pos, s_end, s_slot;
static float s_gain, s_fade;
static bool s_active;

static int at(float beats) { return (int)(beats * BEAT * SONG_RATE); }

static void play(int midi, float amp, float seconds)
{
    voice_t *v = &s_voice[s_slot++ % VOICES];
    float f = 440 * powf(2, (midi - 69) / 12.0f);
    *v = (voice_t){.step = (uint32_t)(f / SONG_RATE * 4294967296.0f), .amp = amp, .decay = expf(-1 / (seconds * SONG_RATE))};
}

void song_start(void)
{
    for (int i = 0; i < TABLE; i++) {
        float p = i * 6.2831853f / TABLE;
        s_table[i] = (sinf(p) + 0.35f * sinf(2 * p) + 0.12f * sinf(3 * p) + 0.10f * sinf(4 * p)) / 1.4f;
    }
    memset(s_voice, 0, sizeof s_voice);
    s_note = s_next_note = s_chord = s_pos = s_slot = 0;
    s_next_chord = at(2);       // one-beat pickup, then the second beat of the first bar
    s_end = 0x7FFFFFFF;
    s_gain = 1; s_fade = 1;
    s_active = true;
}

void song_stop(void) { s_fade = expf(-1 / (0.012f * SONG_RATE)); }
bool song_active(void) { return s_active; }

void song_render(int16_t *out, int n)
{
    for (int i = 0; i < n; i++) {
        float mix = 0;
        if (s_active) {
            if (s_note < N_MELODY && s_pos >= s_next_note) {
                const note_t *m = &k_melody[s_note++];
                play(m->midi, 0.42f, 0.28f + 0.14f * m->beats);
                s_next_note += at(m->beats);
                if (s_note == N_MELODY) s_end = s_next_note + at(0) + (int)(TAIL * SONG_RATE);
            }
            if (s_chord < 16 && s_pos >= s_next_chord) {
                for (int k = 0; k < 3; k++) play(k_chord[s_chord / 2][k], 0.065f, 0.16f);
                s_next_chord += at(s_chord & 1 ? 2 : 1);
                // the sixth bar is half a beat longer: the accompaniment waits too
                if (s_chord == 11) s_next_chord += at(0.5f);
                s_chord++;
            }
            for (int k = 0; k < VOICES; k++) {
                voice_t *v = &s_voice[k];
                if (v->amp < 1e-4f) continue;
                v->attack += (1 - v->attack) * 0.02f;       // ~3 ms, avoids a click
                mix += s_table[v->phase >> 22] * v->amp * v->attack;
                v->phase += v->step;
                v->amp *= v->decay;
            }
            s_gain *= s_fade;
            mix *= s_gain;
            if (++s_pos >= s_end || s_gain < 1e-3f) s_active = false;
        }
        mix = mix > 1 ? 1 : mix < -1 ? -1 : mix;
        out[i] = (int16_t)(mix * 32000);
    }
}
