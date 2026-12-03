#ifndef LAD_PITCH_H
#define LAD_PITCH_H

#include <stdint.h>
#include <stdbool.h>

typedef struct LadPitch LadPitch;

LadPitch*   lad_pitch_create(uint32_t sample_rate);
void        lad_pitch_destroy(LadPitch* p);
void        lad_pitch_reset(LadPitch* p);
void        lad_pitch_set_params(LadPitch* p, float semitones, bool snap_semitone);
void        lad_pitch_process(LadPitch* p, const float* in, float* out, uint32_t frames);

/* Real-time zero-overhead chromatic tuner */
typedef struct LadTuner {
    float    ring[4096];
    uint32_t rpos;
    uint32_t hop;
    int      hist_midi[3];
    int      hist_idx;
    int      midi;
    float    cents;
    float    hz;
    uint32_t sr;
} LadTuner;

void lad_tuner_init(LadTuner* t, uint32_t sr);
void lad_tuner_feed(LadTuner* t, const float* samples, uint32_t frames);

#endif /* LAD_PITCH_H */
