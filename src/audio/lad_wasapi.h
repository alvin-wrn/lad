#ifndef LAD_WASAPI_H
#define LAD_WASAPI_H

#include "common/lad_types.h"

void lad_wasapi_enum_devices(LadDeviceList* list);

typedef void (*LadAudioHostCallback)(void* user_ctx,
                                     float* const* asio_in,
                                     float* const* asio_out,
                                     uint32_t frames);

typedef struct LadWasapiEngine LadWasapiEngine;

LadWasapiEngine* lad_wasapi_start(LadSharedState* shmem,
                                  LadAudioHostCallback host_cb,
                                  void* host_ctx,
                                  uint32_t host_buf_frames,
                                  uint32_t requested_sr);
void lad_wasapi_stop(LadWasapiEngine* eng);
uint32_t lad_wasapi_get_sample_rate(const LadWasapiEngine* eng);
uint32_t lad_wasapi_get_latency_frames(const LadWasapiEngine* eng);

#endif /* LAD_WASAPI_H */
