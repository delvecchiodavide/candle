// Checks the song's pitch, timing and level, and saves it as WAV.
#include "../main/song.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int16_t pcm[SONG_RATE * 30];
static double power(int from, int n, double f)
{
    double re = 0, im = 0;
    for (int i = 0; i < n; i++) { double w = 6.283185307 * f * i / SONG_RATE, h = 0.5 - 0.5 * cos(6.283185307 * i / n); re += pcm[from + i] * h * cos(w); im += pcm[from + i] * h * sin(w); }
    return re * re + im * im;
}
int main(int argc, char **argv)
{
    // score written separately: C C D C F E / ... an octave above middle C
    static const char *names = "C5 C5 D5 C5 F5 E5 C5 C5 D5 C5 G5 F5 C5 C5 C6 A5 F5 E5 D5 B5b B5b A5 F5 G5 F5";
    static const double beats[] = {.75,.25,1,1,1,2, .75,.25,1,1,1,2, .75,.25,1,1,1,1,1.5, .75,.25,1,1,1,3};
    static const struct { const char *n; double f; } F[] = {{"C5",523.25},{"D5",587.33},{"E5",659.26},{"F5",698.46},{"G5",783.99},{"A5",880},{"B5b",932.33},{"C6",1046.5}};
    int fails = 0, n = 0, peak = 0;
    song_start();
    while (song_active() && n < SONG_RATE * 29) { song_render(pcm + n, 256); n += 256; }
    for (int i = 0; i < n; i++) if (abs(pcm[i]) > peak) peak = abs(pcm[i]);
    char buf[200], *tok; strcpy(buf, names); double t = 0; int i = 0, right = 0;
    for (tok = strtok(buf, " "); tok; tok = strtok(NULL, " "), i++) {
        int from = (t + 0.01) * SONG_RATE, len = fmin(beats[i] * 0.42, 0.3) * 0.95 * SONG_RATE;
        const char *best = ""; double bp = 0;
        for (unsigned k = 0; k < sizeof F / sizeof F[0]; k++) { double p = power(from, len, F[k].f); if (p > bp) { bp = p; best = F[k].n; } }
        if (!strcmp(best, tok)) right++; else printf("  note %d: expected %s, heard %s\n", i + 1, tok, best);
        t += beats[i] * 0.42;
    }
    printf("correct notes %d/%d, length %.1f s, peak %.0f%%\n", right, i, n / (double)SONG_RATE, peak / 327.67);
    fails += right != i || peak > 32000 * 0.99 || peak < 8000 || n > SONG_RATE * 16;
    song_start(); song_render(pcm, SONG_RATE); song_stop(); int k = 0;
    int16_t tmp[256]; while (song_active() && k < 100) { song_render(tmp, 256); k++; }
    printf("stopped in %d ms\n", k * 16); fails += k > 12;
    if (argc > 1) {
        song_start(); n = 0; while (song_active()) { song_render(pcm + n, 256); n += 256; }
        FILE *f = fopen(argv[1], "wb"); uint32_t b = n * 2, r = SONG_RATE, v; 
        fwrite("RIFF", 1, 4, f); v = b + 36; fwrite(&v, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); v = 16; fwrite(&v, 4, 1, f); v = 1 | 1 << 16; fwrite(&v, 4, 1, f);
        fwrite(&r, 4, 1, f); v = r * 2; fwrite(&v, 4, 1, f); v = 2 | 16 << 16; fwrite(&v, 4, 1, f); fwrite("data", 1, 4, f); fwrite(&b, 4, 1, f); fwrite(pcm, 2, n, f); fclose(f);
    }
    puts(fails ? "TESTS FAILED" : "ALL TESTS PASSED");
    return fails != 0;
}
