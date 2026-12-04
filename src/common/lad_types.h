#ifndef LAD_TYPES_H
#define LAD_TYPES_H

#include <stdint.h>
#include <stdbool.h>
#include <wchar.h>

#define LAD_APP_NAME        "Light Audio Driver (LAD)"
#define LAD_ASIO_NAME       "Light Audio Driver"
#define LAD_SHMEM_NAME      L"Local\\RigbyLadSharedMem_v5"
#define LAD_SHMEM_VERSION   5u
#define LAD_MAX_DEVICES     32
#define LAD_MAX_STR         128

#define LAD_MAP_MAX_NODES   24
#define LAD_MAP_MAX_WIRES   48
#define LAD_ASIO_CHANNELS   8

/* CLSID for Light Audio Driver: {7A4E9C21-5B38-4D92-A6F0-81C3E5094B12} */
static const uint8_t LAD_CLSID_BYTES[16] = {
    0x21, 0x9C, 0x4E, 0x7A,
    0x38, 0x5B,
    0x92, 0x4D,
    0xA6, 0xF0, 0x81, 0xC3, 0xE5, 0x09, 0x4B, 0x12
};

typedef struct LadAudioDevice {
    wchar_t  id[256];
    char     name[LAD_MAX_STR];
    bool     is_default;
    uint32_t sample_rate;
    uint32_t channels;
} LadAudioDevice;

typedef struct LadDeviceList {
    LadAudioDevice inputs[LAD_MAX_DEVICES];
    uint32_t       num_inputs;
    LadAudioDevice outputs[LAD_MAX_DEVICES];
    uint32_t       num_outputs;
} LadDeviceList;

typedef enum LadNodeKind {
    LAD_NODE_INPUT          = 0, /* Physical WASAPI Capture (with built-in Pitch + Gain) */
    LAD_NODE_LOOPBACK       = 1, /* WASAPI Loopback Capture (with built-in Pitch + Gain) */
    LAD_NODE_ASIO_TO_HOST   = 2, /* Feeds ASIO Input pair (ch 2*pair, 2*pair+1) to DAW/Guitar Rig */
    LAD_NODE_ASIO_FROM_HOST = 3, /* Receives ASIO Output pair from DAW/Guitar Rig */
    LAD_NODE_OUTPUT         = 4  /* Physical WASAPI Render Output */
} LadNodeKind;

typedef struct LadMapNode {
    bool        used;
    LadNodeKind kind;
    char        name[64];
    wchar_t     dev_id[256];
    int32_t     asio_pair;     /* 0..3 -> ASIO channels 1-2, 3-4, 5-6, 7-8 */
    float       x, y;          /* World coordinates in Map */

    /* Audio & WASAPI per-node settings */
    float       volume;        /* 0.0 .. 2.0 (or manual limit) */
    float       vol_lo, vol_hi;
    bool        exclusive;
    bool        tuner_on;
    bool        normalize_on;
    bool        muted;

    /* Per-Input Zero-Latency Pitch Shifter */
    bool        pitch_enabled;
    float       pitch_st;      /* e.g. -0.4, -12.0, +12.0 */
    float       pitch_lo;      /* Editable min limit (default -48.0) */
    float       pitch_hi;      /* Editable max limit (default +48.0) */
    bool        pitch_snap;    /* Optional integer semitone snap */
    float       dry_wet;       /* 0.0 .. 1.0 */
} LadMapNode;

typedef struct LadMapWire {
    bool    used;
    int32_t src_node;
    int32_t src_pin; /* 0 = L, 1 = R */
    int32_t dst_node;
    int32_t dst_pin; /* 0 = L, 1 = R */
    bool    muted;
} LadMapWire;

typedef struct LadSharedState {
    uint32_t magic;           /* 'LAD2' = 0x3244414C */
    uint32_t version;         /* LAD_SHMEM_VERSION */
    uint32_t struct_size;     /* sizeof(LadSharedState) ABI guard */
    uint32_t seq;             /* Incremented on parameter/graph changes */

    /* Global driver timing */
    uint32_t buffer_samples;  /* 64, 128, 256, 512 */
    uint32_t sample_rate;     /* 44100 or 48000 */
    bool     io_restart_req;

    /* Free-wiring multi-I/O Map */
    LadMapNode nodes[LAD_MAP_MAX_NODES];
    LadMapWire wires[LAD_MAP_MAX_WIRES];

    /* Live telemetry */
    volatile int32_t  asio_active;
    volatile int32_t  mon_active;
    volatile uint32_t actual_sr;
    volatile uint32_t actual_buf;
    volatile float    in_peak;
    volatile float    out_peak;
    volatile int32_t  tuner_midi;
    volatile float    tuner_cents;
    volatile float    tuner_hz;
    volatile uint32_t callback_count;
} LadSharedState;

#define LAD_SHMEM_MAGIC 0x3244414Cu

#endif /* LAD_TYPES_H */
