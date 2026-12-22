/* Host test of include/wii/resample.h: sines sampled at 32028.5 Hz must come out as the same
   sines sampled at 32000 Hz, and input must be used at the right rate. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "wii/resample.h"

int main(void) {
    const double in_rate = 32000 * 1.000890625, out_rate = 32000, pi = 3.14159265358979;
    static const struct { double hz, limit_db; } cases[] = {{440, -60}, {4000, -40}, {8000, -35}, {12000, -30}};
    for (int c = 0; c < 4; c++) {
        Resampler r;
        resample_reset(&r);
        long used = 0;
        double err = 0, sig = 0;
        const long n = 320000; /* 10 s */
        for (long i = 0; i < n; i++) {
            while (resample_wants(&r)) {
                short s = (short)lrint(20000 * sin(2 * pi * cases[c].hz * used++ / in_rate));
                resample_push(&r, s, (short)-s);
            }
            int left, right;
            resample_pull(&r, &left, &right);
            assert(abs(left + right) <= 1);
            if (i < 32) continue;
            double want = 20000 * sin(2 * pi * cases[c].hz * i / out_rate);
            err += (left - want) * (left - want);
            sig += want * want;
        }
        double db = 10 * log10(err / sig);
        printf("%5.0f Hz: error %.1f dB\n", cases[c].hz, db);
        assert(db < cases[c].limit_db);
        assert(labs(used - (long)(n * 1.000890625)) <= 10);
    }
    printf("PASS\n");
    return 0;
}
