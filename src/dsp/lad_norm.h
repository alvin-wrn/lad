#ifndef LAD_NORM_H
#define LAD_NORM_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>

typedef struct LadInputNormState {
    float env;
    float gain;
} LadInputNormState;

static inline void lad_norm_reset(LadInputNormState* s) {
    if (!s) return;
    s->env  = 0.0f;
    s->gain = 1.0f;
}

static inline float lad_norm_soft_limit(float x) {
    float a = fabsf(x);
    if (a <= 0.90f) return x;
    float y = 0.90f + 0.08f * tanhf((a - 0.90f) / 0.08f);
    return (x < 0.0f) ? -y : y;
}

/* Zero-latency stereo input normalizer:
 * - Tracks stereo peak envelope with fast attack (~2.5 ms) and musical release (~320 ms).
 * - Targets -3.0 dBFS (~0.708) nominal peak while tapering boost near the -56 dBFS noise floor.
 * - Applies identical smoothed gain to L and R so stereo imaging stays intact. */
static inline void lad_norm_process(LadInputNormState* s, float* buf_l, float* buf_r,
                                    uint32_t frames, uint32_t sr) {
    if (!s || !buf_l || !buf_r || frames == 0) return;
    if (sr < 8000u) sr = 48000u;
    if (!isfinite(s->env) || s->env < 0.0f) s->env = 0.0f;
    if (!isfinite(s->gain) || s->gain <= 0.0f) s->gain = 1.0f;

    const float fs     = (float)sr;
    const float atk    = 1.0f - expf(-1.0f / (0.0025f * fs));
    const float rel    = 1.0f - expf(-1.0f / (0.320f  * fs));
    const float g_down = 1.0f - expf(-1.0f / (0.0040f * fs));
    const float g_up   = 1.0f - expf(-1.0f / (0.160f  * fs));

    const float target    = 0.70794578f; /* -3.0 dBFS nominal headroom */
    const float floor_lo  = 0.0015f;     /* ~ -56.5 dBFS silence / hiss floor */
    const float floor_hi  = 0.0080f;     /* ~ -42.0 dBFS full boost threshold */
    const float min_gain  = 0.05f;       /* -26 dB max attenuation */
    const float max_gain  = 12.0f;       /* +21.6 dB max boost */

    float env  = s->env;
    float gain = s->gain;

    for (uint32_t i = 0; i < frames; ++i) {
        float l = buf_l[i];
        float r = buf_r[i];
        if (!isfinite(l)) l = 0.0f;
        if (!isfinite(r)) r = 0.0f;

        float al = fabsf(l);
        float ar = fabsf(r);
        float pk = (al > ar) ? al : ar;

        env += ((pk > env) ? atk : rel) * (pk - env);

        float desired;
        if (env <= floor_lo) {
            desired = 1.0f;
        } else {
            desired = target / env;
            float boost_cap = max_gain;
            if (env < floor_hi) {
                float t = (env - floor_lo) / (floor_hi - floor_lo);
                boost_cap = 1.0f + t * (max_gain - 1.0f);
            }
            if (desired > boost_cap) desired = boost_cap;
            if (desired < min_gain)  desired = min_gain;
        }

        gain += ((desired < gain) ? g_down : g_up) * (desired - gain);

        buf_l[i] = lad_norm_soft_limit(l * gain);
        buf_r[i] = lad_norm_soft_limit(r * gain);
    }

    s->env  = env;
    s->gain = gain;
}

#endif
