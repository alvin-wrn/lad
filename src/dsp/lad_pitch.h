#ifndef LAD_OCTAVER_H
#define LAD_OCTAVER_H

#include <stdint.h>
#include <stdbool.h>

typedef struct LadOctaver LadOctaver;

LadOctaver* lad_octaver_create(uint32_t sample_rate);
void        lad_octaver_destroy(LadOctaver* oct);
void        lad_octaver_reset(LadOctaver* oct);
void        lad_octaver_set_params(LadOctaver* oct, float semitones, bool snap_semitone);
void        lad_octaver_process(LadOctaver* oct, const float* in, float* out, uint32_t frames);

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

#endif /* LAD_OCTAVER_H */
