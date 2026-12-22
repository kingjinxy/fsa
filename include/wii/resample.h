/* Movie audio for the Wii's 32000 Hz output. The THP files carry their samples at the GameCube's
   true rate, 32028.5 Hz (534.34 per 59.94 Hz frame), so this steps 1.000890625 input samples per
   output sample through a 16-tap windowed sinc. Stereo s16, both channels alike.
   Per output sample: push resample_wants() input samples, then resample_pull().
   The output lags the input by 8 samples. */
#pragma once
#include <math.h>
#include <string.h>

#define RS_TAPS 16
#define RS_PHASES 256
#define RS_STEP_FRAC 3825205u /* 0.000890625 * 2^32 */

typedef struct {
    short hist[RS_TAPS * 2][2]; /* each sample stored twice, RS_TAPS apart */
    unsigned int frac;
    int pos, wants;
} Resampler;

static float rs_table[RS_PHASES + 1][RS_TAPS]; /* [phase][tap], phase = fraction of a sample */

static inline void resample_reset(Resampler *r) {
    for (int p = 0; p <= RS_PHASES; p++) {
        float sum = 0;
        for (int k = 0; k < RS_TAPS; k++) {
            float x = k - (RS_TAPS / 2 - 1) - (float)p / RS_PHASES, a = 3.14159265f * x;
            float c = (x == 0 ? 1 : sinf(a) / a) * (0.5f + 0.5f * cosf(a / (RS_TAPS / 2)));
            rs_table[p][k] = c;
            sum += c;
        }
        for (int k = 0; k < RS_TAPS; k++) rs_table[p][k] /= sum;
    }
    memset(r, 0, sizeof *r);
    r->wants = RS_TAPS / 2 + 1; /* so the first output sits on the first input sample */
}

static inline int resample_wants(const Resampler *r) { return r->wants; }

static inline void resample_push(Resampler *r, short left, short right) {
    r->hist[r->pos][0] = r->hist[r->pos + RS_TAPS][0] = left;
    r->hist[r->pos][1] = r->hist[r->pos + RS_TAPS][1] = right;
    r->pos = (r->pos + 1) % RS_TAPS;
    r->wants--;
}

static inline void resample_pull(Resampler *r, int *left, int *right) {
    const short(*h)[2] = (const short(*)[2])&r->hist[r->pos]; /* oldest first */
    const float *a = rs_table[r->frac >> 24], *b = a + RS_TAPS;
    float t = (r->frac & 0xFFFFFF) * (1.0f / 0x1000000), l = 0, rr = 0;
    for (int k = 0; k < RS_TAPS; k++) {
        float c = a[k] + (b[k] - a[k]) * t;
        l += c * h[k][0];
        rr += c * h[k][1];
    }
    *left = (int)(l + (l < 0 ? -0.5f : 0.5f));
    *right = (int)(rr + (rr < 0 ? -0.5f : 0.5f));
    unsigned int before = r->frac;
    r->frac += RS_STEP_FRAC;
    r->wants += 1 + (r->frac < before);
}
