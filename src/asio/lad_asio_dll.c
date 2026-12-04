#include "asio/asio_sdk.h"
#include "common/lad_types.h"
#include "common/lad_config.h"
#include "audio/lad_wasapi.h"
#include "ui/lad_gui.h"

#include <olectl.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

static HMODULE g_hModule = NULL;
static volatile LONG g_obj_count = 0;

static uint64_t lad_qpc_now_ns(void) {
    static uint64_t s_freq = 0;
    if (s_freq == 0) {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        s_freq = (f.QuadPart > 0) ? (uint64_t)f.QuadPart : 10000000ULL;
    }
    LARGE_INTEGER qpc;
    QueryPerformanceCounter(&qpc);
    uint64_t t = (uint64_t)qpc.QuadPart;
    return (t / s_freq) * 1000000000ULL + ((t % s_freq) * 1000000000ULL) / s_freq;
}

static const GUID kCLSID_LadAsio = {
    0x7A4E9C21, 0x5B38, 0x4D92, { 0xA6, 0xF0, 0x81, 0xC3, 0xE5, 0x09, 0x4B, 0x12 }
};
static const GUID kIID_IUnknown_Local = {
    0x00000000, 0x0000, 0x0000, { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 }
};
static const GUID kIID_IClassFactory_Local = {
    0x00000001, 0x0000, 0x0000, { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 }
};

typedef struct LadAsioDriver {
    const IASIOVtbl* lpVtbl;
    volatile LONG    ref_count;
    HWND             sys_hwnd;
    char             err_msg[124];

    LadSharedState*  shmem;
    void*            shmem_handle;
    LadWasapiEngine* engine;

    ASIOSampleRate   sr;
    int32_t          buf_size;
    int32_t          in_active[LAD_ASIO_CHANNELS];
    int32_t          out_active[LAD_ASIO_CHANNELS];
    int32_t*         in_bufs[LAD_ASIO_CHANNELS][2];
    int32_t*         out_bufs[LAD_ASIO_CHANNELS][2];
    ASIOCallbacks    callbacks;
    bool             use_time_info;
    bool             buffers_created;
    bool             started;

    uint64_t         sample_pos;
    uint32_t         dbl_idx;
} LadAsioDriver;

static void asio_host_bridge_cb(void* user_ctx,
                                float* const* asio_in,
                                float* const* asio_out,
                                uint32_t frames) {
    LadAsioDriver* d = (LadAsioDriver*)user_ctx;
    if (!d || !d->started || !d->buffers_created) return;

    uint32_t idx = d->dbl_idx & 1u;
    uint32_t n = (frames <= (uint32_t)d->buf_size) ? frames : (uint32_t)d->buf_size;

    for (int ch = 0; ch < LAD_ASIO_CHANNELS; ++ch) {
        int32_t* dst = d->in_bufs[ch][idx];
        if (dst && d->in_active[ch]) {
            const float* src = asio_in[ch];
            for (uint32_t i = 0; i < n; ++i) {
                float v = src[i];
                if (v > 1.0f) v = 1.0f; else if (v < -1.0f) v = -1.0f;
                dst[i] = (int32_t)(v * 2147483647.0);
            }
        }
    }

    if (d->use_time_info && d->callbacks.bufferSwitchTimeInfo) {
        ASIOTime tm;
        memset(&tm, 0, sizeof(tm));
        uint64_t ns = lad_qpc_now_ns();
        tm.timeInfo.speed = 1.0;
        tm.timeInfo.systemTime.hi = (uint32_t)(ns >> 32);
        tm.timeInfo.systemTime.lo = (uint32_t)(ns & 0xFFFFFFFFu);
        tm.timeInfo.samplePosition.hi = (uint32_t)(d->sample_pos >> 32);
        tm.timeInfo.samplePosition.lo = (uint32_t)(d->sample_pos & 0xFFFFFFFFu);
        tm.timeInfo.sampleRate = d->sr;
        tm.timeInfo.flags = kSystemTimeValid | kSamplePositionValid | kSampleRateValid | kSpeedValid;
        d->callbacks.bufferSwitchTimeInfo(&tm, (int32_t)idx, ASIOTrue);
    } else if (d->callbacks.bufferSwitch) {
        d->callbacks.bufferSwitch((int32_t)idx, ASIOTrue);
    }

    for (int ch = 0; ch < LAD_ASIO_CHANNELS; ++ch) {
        float* dst = asio_out[ch];
        const int32_t* src = d->out_bufs[ch][idx];
        if (src && d->out_active[ch]) {
            for (uint32_t i = 0; i < n; ++i) {
                dst[i] = (float)((double)src[i] / 2147483648.0);
            }
        }
    }

    d->sample_pos += n;
    d->dbl_idx = idx ^ 1u;

    if (d->shmem && d->shmem->io_restart_req) {
        d->shmem->io_restart_req = false;
        if (d->callbacks.asioMessage) {
            d->callbacks.asioMessage(kAsioResetRequest, 0, NULL, NULL);
        }
    }
}

static HRESULT STDMETHODCALLTYPE lad_QueryInterface(void* This, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    if (memcmp(riid, &kIID_IUnknown_Local, sizeof(GUID)) == 0 ||
        memcmp(riid, &kCLSID_LadAsio, sizeof(GUID)) == 0) {
        *ppv = This;
        ((IASIO*)This)->lpVtbl->AddRef(This);
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE lad_AddRef(void* This) {
    LadAsioDriver* d = (LadAsioDriver*)This;
    return (ULONG)InterlockedIncrement(&d->ref_count);
}

static ULONG STDMETHODCALLTYPE lad_Release(void* This) {
    LadAsioDriver* d = (LadAsioDriver*)This;
    ULONG r = (ULONG)InterlockedDecrement(&d->ref_count);
    if (r == 0) {
        if (d->started) d->lpVtbl->stop(This);
        if (d->buffers_created) d->lpVtbl->disposeBuffers(This);
        if (d->shmem) {
            InterlockedDecrement((volatile LONG*)&d->shmem->asio_active);
            lad_shmem_close(d->shmem, d->shmem_handle);
        }
        free(d);
        InterlockedDecrement(&g_obj_count);
    }
    return r;
}

static void lad_notify_gui_sync(void) {
    HWND gui = FindWindowW(L"RigbyLadGuiClass", NULL);
    if (gui) PostMessageW(gui, WM_APP + 1, 0, 0);
}

static ASIOBool ASIO_METHOD lad_init(void* This, void* sysHandle) {
    LadAsioDriver* d = (LadAsioDriver*)This;
    d->sys_hwnd = (HWND)sysHandle;
    if (!d->shmem) {
        d->shmem = lad_shmem_open(&d->shmem_handle);
        if (d->shmem) {
            d->sr = (double)(d->shmem->sample_rate > 0 ? d->shmem->sample_rate : 48000);
            d->buf_size = (int32_t)(d->shmem->buffer_samples > 0 ? d->shmem->buffer_samples : 128);
            InterlockedIncrement((volatile LONG*)&d->shmem->asio_active);
            lad_notify_gui_sync();
        }
    }
    return ASIOTrue;
}

static void ASIO_METHOD lad_getDriverName(void* This, char* name) {
    (void)This;
    if (name) snprintf(name, 32, "%s", LAD_ASIO_NAME);
}

static int32_t ASIO_METHOD lad_getDriverVersion(void* This) {
    (void)This;
    return 2;
}

static void ASIO_METHOD lad_getErrorMessage(void* This, char* string) {
    LadAsioDriver* d = (LadAsioDriver*)This;
    if (string) snprintf(string, 124, "%s", d->err_msg[0] ? d->err_msg : "No error");
}

static ASIOError ASIO_METHOD lad_getChannels(void* This, int32_t* numIn, int32_t* numOut) {
    (void)This;
    if (numIn)  *numIn  = LAD_ASIO_CHANNELS;
    if (numOut) *numOut = LAD_ASIO_CHANNELS;
    return ASE_OK;
}

static ASIOError ASIO_METHOD lad_getLatencies(void* This, int32_t* inLat, int32_t* outLat) {
    LadAsioDriver* d = (LadAsioDriver*)This;
    int32_t b = d->buf_size > 0 ? d->buf_size : 128;
    if (inLat)  *inLat  = b;
    if (outLat) *outLat = b;
    return ASE_OK;
}

static ASIOError ASIO_METHOD lad_getBufferSize(void* This, int32_t* minSz, int32_t* maxSz, int32_t* prefSz, int32_t* gran) {
    LadAsioDriver* d = (LadAsioDriver*)This;
    int32_t pref = (d->shmem && d->shmem->buffer_samples >= 32) ? (int32_t)d->shmem->buffer_samples : 128;
    if (minSz)  *minSz  = 64;
    if (maxSz)  *maxSz  = 1024;
    if (prefSz) *prefSz = pref;
    if (gran)   *gran   = 64;
    return ASE_OK;
}

static ASIOError ASIO_METHOD lad_canSampleRate(void* This, ASIOSampleRate sr) {
    (void)This;
    if (fabs(sr - 44100.0) < 1.0 || fabs(sr - 48000.0) < 1.0 || fabs(sr - 96000.0) < 1.0) {
        return ASE_OK;
    }
    return ASE_NoClock;
}

static ASIOError ASIO_METHOD lad_getSampleRate(void* This, ASIOSampleRate* sr) {
    LadAsioDriver* d = (LadAsioDriver*)This;
    if (sr) *sr = d->sr;
    return ASE_OK;
}

static ASIOError ASIO_METHOD lad_setSampleRate(void* This, ASIOSampleRate sr) {
    LadAsioDriver* d = (LadAsioDriver*)This;
    if (lad_canSampleRate(This, sr) != ASE_OK) return ASE_NoClock;
    d->sr = sr;
    if (d->shmem) d->shmem->sample_rate = (uint32_t)(sr + 0.5);
    return ASE_OK;
}

static ASIOError ASIO_METHOD lad_getClockSources(void* This, ASIOClockSource* clocks, int32_t* numSources) {
    (void)This;
    if (clocks && numSources && *numSources > 0) {
        clocks[0].index = 0;
        clocks[0].associatedChannel = -1;
        clocks[0].associatedGroup = -1;
        clocks[0].isCurrentSource = ASIOTrue;
        snprintf(clocks[0].name, 32, "Internal WASAPI Clock");
        *numSources = 1;
    } else if (numSources) {
        *numSources = 1;
    }
    return ASE_OK;
}

static ASIOError ASIO_METHOD lad_setClockSource(void* This, int32_t ref) {
    (void)This;
    return (ref == 0) ? ASE_OK : ASE_InvalidParameter;
}

static ASIOError ASIO_METHOD lad_getSamplePosition(void* This, ASIOSamples* sPos, ASIOTimeStamp* tStamp) {
    LadAsioDriver* d = (LadAsioDriver*)This;
    if (sPos) {
        sPos->hi = (uint32_t)(d->sample_pos >> 32);
        sPos->lo = (uint32_t)(d->sample_pos & 0xFFFFFFFFu);
    }
    if (tStamp) {
        uint64_t ns = lad_qpc_now_ns();
        tStamp->hi = (uint32_t)(ns >> 32);
        tStamp->lo = (uint32_t)(ns & 0xFFFFFFFFu);
    }
    return ASE_OK;
}

static ASIOError ASIO_METHOD lad_getChannelInfo(void* This, ASIOChannelInfo* info) {
    LadAsioDriver* d = (LadAsioDriver*)This;
    if (!info || info->channel < 0 || info->channel >= LAD_ASIO_CHANNELS) return ASE_InvalidParameter;
    info->channelGroup = info->channel / 2;
    info->type = ASIOSTInt32LSB;
    if (info->isInput) {
        info->isActive = d->in_active[info->channel];
        snprintf(info->name, 32, "LAD In %d", info->channel + 1);
    } else {
        info->isActive = d->out_active[info->channel];
        snprintf(info->name, 32, "LAD Out %d", info->channel + 1);
    }
    return ASE_OK;
}

static ASIOError ASIO_METHOD lad_disposeBuffers(void* This) {
    LadAsioDriver* d = (LadAsioDriver*)This;
    if (d->started) {
        d->started = false;
        lad_wasapi_stop(d->engine);
        d->engine = NULL;
    }
    for (int ch = 0; ch < LAD_ASIO_CHANNELS; ++ch) {
        for (int b = 0; b < 2; ++b) {
            free(d->in_bufs[ch][b]);  d->in_bufs[ch][b]  = NULL;
            free(d->out_bufs[ch][b]); d->out_bufs[ch][b] = NULL;
        }
        d->in_active[ch]  = ASIOFalse;
        d->out_active[ch] = ASIOFalse;
    }
    d->buffers_created = false;
    return ASE_OK;
}

static ASIOError ASIO_METHOD lad_createBuffers(void* This, ASIOBufferInfo* infos, int32_t numChannels,
                                   int32_t bufferSize, ASIOCallbacks* callbacks) {
    LadAsioDriver* d = (LadAsioDriver*)This;
    if (!infos || !callbacks || bufferSize < 32 || bufferSize > 2048) return ASE_InvalidParameter;
    if (d->buffers_created) lad_disposeBuffers(This);

    d->buf_size  = bufferSize;
    d->callbacks = *callbacks;
    d->use_time_info = (callbacks->asioMessage &&
                        callbacks->asioMessage(kAsioSupportsTimeInfo, 0, NULL, NULL) == 1);

    for (int32_t i = 0; i < numChannels; ++i) {
        int ch = infos[i].channelNum;
        if (ch < 0 || ch >= LAD_ASIO_CHANNELS) return ASE_InvalidParameter;
        int32_t* b0 = (int32_t*)calloc((size_t)bufferSize, sizeof(int32_t));
        int32_t* b1 = (int32_t*)calloc((size_t)bufferSize, sizeof(int32_t));
        if (!b0 || !b1) {
            free(b0); free(b1);
            lad_disposeBuffers(This);
            return ASE_NoMemory;
        }
        infos[i].buffers[0] = b0;
        infos[i].buffers[1] = b1;
        if (infos[i].isInput) {
            d->in_bufs[ch][0] = b0;
            d->in_bufs[ch][1] = b1;
            d->in_active[ch]  = ASIOTrue;
        } else {
            d->out_bufs[ch][0] = b0;
            d->out_bufs[ch][1] = b1;
            d->out_active[ch]  = ASIOTrue;
        }
    }
    d->buffers_created = true;
    return ASE_OK;
}

static ASIOError ASIO_METHOD lad_start(void* This) {
    LadAsioDriver* d = (LadAsioDriver*)This;
    if (!d->buffers_created) return ASE_InvalidMode;
    if (d->started) return ASE_OK;
    d->sample_pos = 0;
    d->dbl_idx = 0;
    d->started = true;
    if (d->shmem) {
        d->shmem->io_restart_req = false;
        lad_notify_gui_sync();
        for (int wait_i = 0; wait_i < 40 && d->shmem->mon_active > 0; ++wait_i) {
            Sleep(10);
        }
    }
    d->engine = lad_wasapi_start(d->shmem, asio_host_bridge_cb, d,
                                 (uint32_t)d->buf_size, (uint32_t)(d->sr + 0.5));
    if (!d->engine) {
        d->started = false;
        snprintf(d->err_msg, sizeof(d->err_msg), "Failed to initialize WASAPI audio engine");
        return ASE_HWMalfunction;
    }
    return ASE_OK;
}

static ASIOError ASIO_METHOD lad_stop(void* This) {
    LadAsioDriver* d = (LadAsioDriver*)This;
    d->started = false;
    if (d->engine) {
        lad_wasapi_stop(d->engine);
        d->engine = NULL;
    }
    return ASE_OK;
}

static ASIOError ASIO_METHOD lad_controlPanel(void* This) {
    LadAsioDriver* d = (LadAsioDriver*)This;
    if (!d->shmem) d->shmem = lad_shmem_open(&d->shmem_handle);
    lad_gui_open_thread(d->shmem, d->sys_hwnd);
    return ASE_OK;
}

static ASIOError ASIO_METHOD lad_future(void* This, int32_t selector, void* opt) {
    (void)This; (void)opt;
    switch (selector) {
        case kAsioCanTimeInfo:
        case kAsioCanReportOverload:
            return ASE_SUCCESS;
        default:
            return ASE_InvalidParameter;
    }
}

static ASIOError ASIO_METHOD lad_outputReady(void* This) {
    (void)This;
    return ASE_NotPresent;
}

static const IASIOVtbl kLadAsioVtbl = {
    lad_QueryInterface,
    lad_AddRef,
    lad_Release,
    lad_init,
    lad_getDriverName,
    lad_getDriverVersion,
    lad_getErrorMessage,
    lad_start,
    lad_stop,
    lad_getChannels,
    lad_getLatencies,
    lad_getBufferSize,
    lad_canSampleRate,
    lad_getSampleRate,
    lad_setSampleRate,
    lad_getClockSources,
    lad_setClockSource,
    lad_getSamplePosition,
    lad_getChannelInfo,
    lad_createBuffers,
    lad_disposeBuffers,
    lad_controlPanel,
    lad_future,
    lad_outputReady
};

typedef struct LadFactory {
    const IClassFactoryVtbl* lpVtbl;
    volatile LONG            ref_count;
} LadFactory;

static HRESULT STDMETHODCALLTYPE cf_QueryInterface(IClassFactory* This, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    if (memcmp(riid, &kIID_IUnknown_Local, sizeof(GUID)) == 0 ||
        memcmp(riid, &kIID_IClassFactory_Local, sizeof(GUID)) == 0) {
        *ppv = This;
        This->lpVtbl->AddRef(This);
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE cf_AddRef(IClassFactory* This) {
    LadFactory* f = (LadFactory*)This;
    return (ULONG)InterlockedIncrement(&f->ref_count);
}

static ULONG STDMETHODCALLTYPE cf_Release(IClassFactory* This) {
    LadFactory* f = (LadFactory*)This;
    ULONG r = (ULONG)InterlockedDecrement(&f->ref_count);
    if (r == 0) {
        free(f);
        InterlockedDecrement(&g_obj_count);
    }
    return r;
}

static HRESULT STDMETHODCALLTYPE cf_CreateInstance(IClassFactory* This, IUnknown* pUnkOuter, REFIID riid, void** ppv) {
    (void)This;
    if (pUnkOuter) return CLASS_E_NOAGGREGATION;
    LadAsioDriver* d = (LadAsioDriver*)calloc(1, sizeof(LadAsioDriver));
    if (!d) return E_OUTOFMEMORY;
    d->lpVtbl    = &kLadAsioVtbl;
    d->ref_count = 1;
    d->sr        = 48000.0;
    d->buf_size  = 128;
    InterlockedIncrement(&g_obj_count);
    HRESULT hr = d->lpVtbl->QueryInterface(d, riid, ppv);
    d->lpVtbl->Release(d);
    return hr;
}

static HRESULT STDMETHODCALLTYPE cf_LockServer(IClassFactory* This, BOOL fLock) {
    (void)This;
    if (fLock) InterlockedIncrement(&g_obj_count);
    else       InterlockedDecrement(&g_obj_count);
    return S_OK;
}

static const IClassFactoryVtbl kLadFactoryVtbl = {
    cf_QueryInterface,
    cf_AddRef,
    cf_Release,
    cf_CreateInstance,
    cf_LockServer
};

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_hModule = hinst;
        DisableThreadLibraryCalls(hinst);
    }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID* ppv) {
    if (!ppv) return E_POINTER;
    if (memcmp(rclsid, &kCLSID_LadAsio, sizeof(GUID)) != 0) {
        *ppv = NULL;
        return CLASS_E_CLASSNOTAVAILABLE;
    }
    LadFactory* f = (LadFactory*)calloc(1, sizeof(LadFactory));
    if (!f) return E_OUTOFMEMORY;
    f->lpVtbl    = &kLadFactoryVtbl;
    f->ref_count = 1;
    InterlockedIncrement(&g_obj_count);
    HRESULT hr = f->lpVtbl->QueryInterface((IClassFactory*)f, riid, ppv);
    f->lpVtbl->Release((IClassFactory*)f);
    return hr;
}

STDAPI DllCanUnloadNow(void) {
    return (g_obj_count == 0) ? S_OK : S_FALSE;
}

STDAPI DllRegisterServer(void) {
    wchar_t path[MAX_PATH] = L"";
    GetModuleFileNameW(g_hModule, path, MAX_PATH);
    return lad_asio_register_dll(path) ? S_OK : SELFREG_E_CLASS;
}

STDAPI DllUnregisterServer(void) {
    return lad_asio_unregister_dll() ? S_OK : SELFREG_E_CLASS;
}
