/* guess the BPM and where the first beat is */
#include <math.h>
#include <stdlib.h>
static void find_beat(const float *on, int n, float *bpm_out, float *first_out)
{
    float best = -1, bpm;
    *bpm_out = 120; *first_out = 0;
    for (bpm = 70.f; bpm <= 180.f; bpm += .05f) {
        double period = 6000.0 / bpm, inv = 1.0 / period;
        float h[64] = {0}, pref, top = 0; int i, b, at = 0;
        for (i = 0; i < n; i++) {
            double ph; if (on[i] <= 0) continue;
            ph = i * inv; ph -= (int)ph;
            h[(int)(ph * 64) & 63] += on[i];
        }
        for (b = 0; b < 64; b++) {
            float s = h[b] + .6f * (h[(b+1)&63] + h[(b+63)&63]);
            if (s > top) { top = s; at = b; }
        }
        pref = log2f(bpm / 120.f);
        top *= expf(-.6f * pref * pref);   /* prefer normal tempos, not half or double */
        if (top > best) { best = top; *bpm_out = bpm; *first_out = (float)((at + .5) / 64 * period / 100.0); }
    }
}
