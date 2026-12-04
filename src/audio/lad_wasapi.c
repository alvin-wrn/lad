#ifndef COBJMACROS
#define COBJMACROS
#endif

#include "audio/lad_wasapi.h"
#include "dsp/lad_pitch.h"
#include "dsp/lad_norm.h"

#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <avrt.h>
#include <functiondiscoverykeys_devpkey.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static const GUID kCLSID_MMDeviceEnumerator = {0xBCDE0395,0xE52F,0x467C,{0x8E,0x3D,0xC4,0x57,0x92,0x91,0x69,0x2E}};
static const GUID kIID_IMMDeviceEnumerator  = {0xA95664D2,0x9614,0x4F35,{0xA7,0x46,0xDE,0x8D,0xB6,0x36,0x17,0xE6}};
static const GUID kIID_IAudioClient         = {0x1CB9AD4C,0xDBFA,0x4C32,{0xB1,0x78,0xC2,0xF5,0x68,0xA7,0x03,0xB2}};
static const GUID kIID_IAudioRenderClient   = {0xF294ACFC,0x3146,0x4483,{0xA7,0xBF,0xAD,0xDC,0xA7,0xC2,0x60,0xE2}};
static const GUID kIID_IAudioCaptureClient  = {0xC8ADBD64,0xE71E,0x48A0,{0xA4,0xDE,0x18,0x5C,0x39,0x5C,0xD3,0x17}};

static const PROPERTYKEY kPKEY_Device_FriendlyName = {
    {0xa45c254e,0xdf1c,0x4efd,{0x80,0x20,0x67,0xd1,0x46,0xa8,0x50,0xe0}}, 14
};

#ifndef AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
#define AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM 0x80000000
#endif
#ifndef AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY
#define AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY 0x08000000
#endif
#ifndef AUDCLNT_STREAMFLAGS_LOOPBACK
#define AUDCLNT_STREAMFLAGS_LOOPBACK 0x00020000
#endif
#ifndef VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK
#define VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK L"VAD\\Process_Loopback"
#endif

typedef enum LAD_PROCESS_LOOPBACK_MODE {
    LAD_PROCESS_LOOPBACK_MODE_INCLUDE = 0,
    LAD_PROCESS_LOOPBACK_MODE_EXCLUDE = 1
} LAD_PROCESS_LOOPBACK_MODE;

typedef struct LAD_AUDIOCLIENT_PROCESS_LOOPBACK_PARAMS {
    DWORD                     TargetProcessId;
    LAD_PROCESS_LOOPBACK_MODE ProcessLoopbackMode;
} LAD_AUDIOCLIENT_PROCESS_LOOPBACK_PARAMS;

typedef enum LAD_AUDIOCLIENT_ACTIVATION_TYPE {
    LAD_AUDIOCLIENT_ACTIVATION_TYPE_DEFAULT          = 0,
    LAD_AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK = 1
} LAD_AUDIOCLIENT_ACTIVATION_TYPE;

typedef struct LAD_AUDIOCLIENT_ACTIVATION_PARAMS {
    LAD_AUDIOCLIENT_ACTIVATION_TYPE ActivationType;
    union {
        LAD_AUDIOCLIENT_PROCESS_LOOPBACK_PARAMS ProcessLoopbackParams;
    } DUMMYUNIONNAME;
} LAD_AUDIOCLIENT_ACTIVATION_PARAMS;

typedef struct LadBlobPropVariant {
    VARTYPE vt;
    WORD    wReserved1;
    WORD    wReserved2;
    WORD    wReserved3;
    ULONG   cbSize;
    BYTE*   pBlobData;
} LadBlobPropVariant;

static const GUID kIID_LadActivateHandler = {0x41d949ab,0x9862,0x444a,{0x80,0xf6,0xc2,0x61,0x33,0x4d,0xa5,0xeb}};
static const GUID kIID_LadAgileObject     = {0x94ea2b94,0xe9cc,0x49e0,{0xc0,0xff,0xee,0x64,0xca,0x8f,0x5b,0x90}};
static const GUID kIID_IUnknown_Sys       = {0x00000000,0x0000,0x0000,{0xc0,0x00,0x00,0x00,0x00,0x00,0x00,0x46}};

typedef struct ILadActOp ILadActOp;
typedef struct ILadActHandler ILadActHandler;

typedef struct ILadActOpVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(ILadActOp* This, REFIID riid, void** ppv);
    ULONG   (STDMETHODCALLTYPE *AddRef)(ILadActOp* This);
    ULONG   (STDMETHODCALLTYPE *Release)(ILadActOp* This);
    HRESULT (STDMETHODCALLTYPE *GetActivateResult)(ILadActOp* This, HRESULT* actHr, IUnknown** iface);
} ILadActOpVtbl;
struct ILadActOp { ILadActOpVtbl* lpVtbl; };

typedef struct ILadActHandlerVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(ILadActHandler* This, REFIID riid, void** ppv);
    ULONG   (STDMETHODCALLTYPE *AddRef)(ILadActHandler* This);
    ULONG   (STDMETHODCALLTYPE *Release)(ILadActHandler* This);
    HRESULT (STDMETHODCALLTYPE *ActivateCompleted)(ILadActHandler* This, ILadActOp* op);
} ILadActHandlerVtbl;
struct ILadActHandler { ILadActHandlerVtbl* lpVtbl; };

typedef struct LadLoopHandler {
    ILadActHandler iface;
    volatile LONG  ref_cnt;
    HANDLE         done_evt;
    HRESULT        act_hr;
    IAudioClient*  client;
} LadLoopHandler;

static HRESULT STDMETHODCALLTYPE llh_QI(ILadActHandler* This, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    if (memcmp(riid, &kIID_IUnknown_Sys, sizeof(GUID)) == 0 ||
        memcmp(riid, &kIID_LadActivateHandler, sizeof(GUID)) == 0 ||
        memcmp(riid, &kIID_LadAgileObject, sizeof(GUID)) == 0) {
        *ppv = This;
        This->lpVtbl->AddRef(This);
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE llh_AddRef(ILadActHandler* This)  { return (ULONG)InterlockedIncrement(&((LadLoopHandler*)This)->ref_cnt); }
static ULONG STDMETHODCALLTYPE llh_Release(ILadActHandler* This) { return (ULONG)InterlockedDecrement(&((LadLoopHandler*)This)->ref_cnt); }
static HRESULT STDMETHODCALLTYPE llh_Completed(ILadActHandler* This, ILadActOp* op) {
    LadLoopHandler* self = (LadLoopHandler*)This;
    HRESULT hr_a = E_FAIL;
    IUnknown* unk = NULL;
    if (SUCCEEDED(op->lpVtbl->GetActivateResult(op, &hr_a, &unk))) {
        self->act_hr = hr_a;
        if (SUCCEEDED(hr_a) && unk) {
            unk->lpVtbl->QueryInterface(unk, &kIID_IAudioClient, (void**)&self->client);
            unk->lpVtbl->Release(unk);
        }
    }
    SetEvent(self->done_evt);
    return S_OK;
}
static ILadActHandlerVtbl g_llh_vtbl = { llh_QI, llh_AddRef, llh_Release, llh_Completed };

typedef HRESULT (WINAPI *PFN_ActAudioIfaceAsync)(LPCWSTR, REFIID, PROPVARIANT*, ILadActHandler*, ILadActOp**);

static IAudioClient* open_process_exclusion_loopback_client(void) {
    HMODULE hm = GetModuleHandleW(L"mmdevapi.dll");
    if (!hm) hm = LoadLibraryW(L"mmdevapi.dll");
    if (!hm) return NULL;
    PFN_ActAudioIfaceAsync fn = (PFN_ActAudioIfaceAsync)(void*)GetProcAddress(hm, "ActivateAudioInterfaceAsync");
    if (!fn) return NULL;

    LAD_AUDIOCLIENT_ACTIVATION_PARAMS params;
    ZeroMemory(&params, sizeof(params));
    params.ActivationType = LAD_AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
    params.ProcessLoopbackParams.TargetProcessId = GetCurrentProcessId();
    params.ProcessLoopbackParams.ProcessLoopbackMode = LAD_PROCESS_LOOPBACK_MODE_EXCLUDE;

    LadBlobPropVariant pv;
    ZeroMemory(&pv, sizeof(pv));
    pv.vt = VT_BLOB;
    pv.cbSize = sizeof(params);
    pv.pBlobData = (BYTE*)&params;

    LadLoopHandler h;
    ZeroMemory(&h, sizeof(h));
    h.iface.lpVtbl = &g_llh_vtbl;
    h.ref_cnt = 1;
    h.done_evt = CreateEventW(NULL, TRUE, FALSE, NULL);
    h.act_hr = E_FAIL;
    if (!h.done_evt) return NULL;

    ILadActOp* op = NULL;
    HRESULT hr = fn(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, &kIID_IAudioClient, (PROPVARIANT*)&pv, &h.iface, &op);
    if (SUCCEEDED(hr)) {
        WaitForSingleObject(h.done_evt, 2500);
        if (op) op->lpVtbl->Release(op);
    }
    CloseHandle(h.done_evt);
    return SUCCEEDED(h.act_hr) ? h.client : NULL;
}

static void enum_flow(IMMDeviceEnumerator* pEnum, EDataFlow flow, LadAudioDevice* arr, uint32_t* cnt) {
    *cnt = 0;
    LPWSTR def_id = NULL;
    IMMDevice* pDef = NULL;
    if (SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(pEnum, flow, eConsole, &pDef)) && pDef) {
        IMMDevice_GetId(pDef, &def_id);
        IMMDevice_Release(pDef);
    }

    IMMDeviceCollection* pCol = NULL;
    if (FAILED(IMMDeviceEnumerator_EnumAudioEndpoints(pEnum, flow, DEVICE_STATE_ACTIVE, &pCol)) || !pCol) {
        if (def_id) CoTaskMemFree(def_id);
        return;
    }

    UINT count = 0;
    IMMDeviceCollection_GetCount(pCol, &count);
    for (UINT i = 0; i < count && *cnt < LAD_MAX_DEVICES; ++i) {
        IMMDevice* pDev = NULL;
        if (FAILED(IMMDeviceCollection_Item(pCol, i, &pDev)) || !pDev) continue;

        LPWSTR dev_id = NULL;
        IMMDevice_GetId(pDev, &dev_id);

        LadAudioDevice* d = &arr[*cnt];
        memset(d, 0, sizeof(*d));
        if (dev_id) {
            wcsncpy(d->id, dev_id, 255);
            d->is_default = (def_id && wcscmp(dev_id, def_id) == 0);
        }

        IPropertyStore* pStore = NULL;
        if (SUCCEEDED(IMMDevice_OpenPropertyStore(pDev, STGM_READ, &pStore)) && pStore) {
            PROPVARIANT pv;
            PropVariantInit(&pv);
            if (SUCCEEDED(IPropertyStore_GetValue(pStore, &kPKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR && pv.pwszVal) {
                WideCharToMultiByte(CP_UTF8, 0, pv.pwszVal, -1, d->name, LAD_MAX_STR, NULL, NULL);
            }
            PropVariantClear(&pv);
            IPropertyStore_Release(pStore);
        }
        if (!d->name[0]) snprintf(d->name, LAD_MAX_STR, "Audio Device %u", (unsigned)i + 1);

        IAudioClient* pAc = NULL;
        if (SUCCEEDED(IMMDevice_Activate(pDev, &kIID_IAudioClient, CLSCTX_ALL, NULL, (void**)&pAc)) && pAc) {
            WAVEFORMATEX* pwfx = NULL;
            if (SUCCEEDED(IAudioClient_GetMixFormat(pAc, &pwfx)) && pwfx) {
                d->sample_rate = pwfx->nSamplesPerSec;
                d->channels    = pwfx->nChannels;
                CoTaskMemFree(pwfx);
            }
            IAudioClient_Release(pAc);
        }

        if (dev_id) CoTaskMemFree(dev_id);
        IMMDevice_Release(pDev);
        (*cnt)++;
    }
    IMMDeviceCollection_Release(pCol);
    if (def_id) CoTaskMemFree(def_id);
}

void lad_wasapi_enum_devices(LadDeviceList* list) {
    if (!list) return;
    memset(list, 0, sizeof(*list));
    HRESULT hrCo = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    IMMDeviceEnumerator* pEnum = NULL;
    if (SUCCEEDED(CoCreateInstance(&kCLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL,
                                   &kIID_IMMDeviceEnumerator, (void**)&pEnum)) && pEnum) {
        enum_flow(pEnum, eCapture, list->inputs,  &list->num_inputs);
        enum_flow(pEnum, eRender,  list->outputs, &list->num_outputs);
        IMMDeviceEnumerator_Release(pEnum);
    }
    if (hrCo == S_OK || hrCo == S_FALSE) CoUninitialize();
}

#define RING_SZ   16384
#define RING_MASK (RING_SZ - 1)
#define MAX_BLK   2048

typedef struct NodeIoRuntime {
    bool                 active;
    LadNodeKind          kind;
    IMMDevice*           dev;
    IAudioClient*        ac;
    IAudioCaptureClient* cc;
    IAudioRenderClient*  rc;
    WAVEFORMATEX*        wfx;
    uint32_t             buf_frames;
    uint32_t             sr;
    uint32_t             ch;
    uint32_t             bits;
    bool                 is_float;
    bool                 is_loopback;

    float                ring_l[RING_SZ];
    float                ring_r[RING_SZ];
    uint32_t             wp, rp;
    bool                 primed;
    double               phase;

    LadPitch*            pitch;
    LadInputNormState    norm;
    float                buf_l[MAX_BLK];
    float                buf_r[MAX_BLK];
    float                pitch_tmp[MAX_BLK];
} NodeIoRuntime;

struct LadWasapiEngine {
    LadSharedState*      shmem;
    LadAudioHostCallback host_cb;
    void*                host_ctx;
    uint32_t             host_buf;
    uint32_t             sr;
    volatile bool        running;
    HANDLE               thread;
    HANDLE               stop_evt;
    LadTuner             tuner;

    NodeIoRuntime        io[LAD_MAP_MAX_NODES];
    float                asio_in_buf[LAD_ASIO_CHANNELS][MAX_BLK];
    float                asio_out_buf[LAD_ASIO_CHANNELS][MAX_BLK];
};

static bool wfx_is_float(const WAVEFORMATEX* wfx) {
    if (wfx->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) return true;
    if (wfx->wFormatTag == WAVE_FORMAT_EXTENSIBLE && wfx->cbSize >= 22) {
        const WAVEFORMATEXTENSIBLE* ext = (const WAVEFORMATEXTENSIBLE*)wfx;
        static const GUID kSubFloat = {0x00000003,0x0000,0x0010,{0x80,0x00,0x00,0xaa,0x00,0x38,0x9b,0x71}};
        if (memcmp(&ext->SubFormat, &kSubFloat, sizeof(GUID)) == 0) return true;
    }
    return false;
}

static IMMDevice* open_endpoint(IMMDeviceEnumerator* pEnum, EDataFlow flow, const wchar_t* wanted_id) {
    IMMDevice* pDev = NULL;
    if (wanted_id && wanted_id[0]) {
        if (SUCCEEDED(IMMDeviceEnumerator_GetDevice(pEnum, wanted_id, &pDev)) && pDev) {
            DWORD state = 0;
            if (SUCCEEDED(IMMDevice_GetState(pDev, &state)) && (state & DEVICE_STATE_ACTIVE)) {
                return pDev;
            }
            IMMDevice_Release(pDev);
            pDev = NULL;
        }
    }
    IMMDeviceEnumerator_GetDefaultAudioEndpoint(pEnum, flow, eConsole, &pDev);
    return pDev;
}

static bool init_node_io(IMMDeviceEnumerator* pEnum, NodeIoRuntime* r, const LadMapNode* nd,
                         uint32_t req_sr, uint32_t req_buf, HANDLE ren_evt) {
    memset(r, 0, sizeof(*r));
    r->kind = nd->kind;
    lad_norm_reset(&r->norm);
    if (nd->kind == LAD_NODE_ASIO_TO_HOST || nd->kind == LAD_NODE_ASIO_FROM_HOST) return true;

    bool is_out = (nd->kind == LAD_NODE_OUTPUT);
    bool is_lb  = (nd->kind == LAD_NODE_LOOPBACK);
    r->is_loopback = is_lb;

    if (is_lb && wcscmp(nd->dev_id, L"SYSTEM_LOOPBACK") == 0) {
        r->ac = open_process_exclusion_loopback_client();
        if (!r->ac) return false;
        WAVEFORMATEX* wfx = (WAVEFORMATEX*)CoTaskMemAlloc(sizeof(WAVEFORMATEX));
        if (!wfx) { IAudioClient_Release(r->ac); r->ac = NULL; return false; }
        wfx->wFormatTag      = WAVE_FORMAT_IEEE_FLOAT;
        wfx->nChannels       = 2;
        wfx->nSamplesPerSec  = req_sr;
        wfx->wBitsPerSample  = 32;
        wfx->nBlockAlign     = 8;
        wfx->nAvgBytesPerSec = req_sr * 8;
        wfx->cbSize          = 0;
        r->wfx = wfx;

        REFERENCE_TIME dur = 1000000; /* 100 ms ring in WASAPI so startup / burst packets never drop */
        HRESULT hr = IAudioClient_Initialize(r->ac, AUDCLNT_SHAREMODE_SHARED,
                                             AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                             dur, 0, r->wfx, NULL);
        if (FAILED(hr)) {
            CoTaskMemFree(r->wfx); r->wfx = NULL;
            IAudioClient_Release(r->ac); r->ac = NULL;
            return false;
        }
        UINT32 bsz = 0;
        IAudioClient_GetBufferSize(r->ac, &bsz);
        r->buf_frames = bsz;
        r->sr         = r->wfx->nSamplesPerSec;
        r->ch         = r->wfx->nChannels;
        r->bits       = r->wfx->wBitsPerSample;
        r->is_float   = true;
        IAudioClient_GetService(r->ac, &kIID_IAudioCaptureClient, (void**)&r->cc);
        r->pitch = lad_pitch_create(req_sr);
        IAudioClient_Start(r->ac);
        r->active = true;
        return true;
    }

    EDataFlow flow = (is_out || is_lb) ? eRender : eCapture;
    r->dev = open_endpoint(pEnum, flow, nd->dev_id);
    if (!r->dev) return false;

    if (FAILED(IMMDevice_Activate(r->dev, &kIID_IAudioClient, CLSCTX_ALL, NULL, (void**)&r->ac)) || !r->ac) {
        IMMDevice_Release(r->dev); r->dev = NULL;
        return false;
    }
    if (FAILED(IAudioClient_GetMixFormat(r->ac, &r->wfx)) || !r->wfx) {
        IAudioClient_Release(r->ac); r->ac = NULL;
        IMMDevice_Release(r->dev); r->dev = NULL;
        return false;
    }

    REFERENCE_TIME dur = (REFERENCE_TIME)((double)req_buf * 10000000.0 / (double)(r->wfx->nSamplesPerSec > 0 ? r->wfx->nSamplesPerSec : req_sr));
    if (dur < 20000) dur = 20000;

    HRESULT hr = E_FAIL;
    if (nd->exclusive && !is_lb) {
        r->wfx->nSamplesPerSec = req_sr;
        r->wfx->nAvgBytesPerSec = r->wfx->nSamplesPerSec * r->wfx->nBlockAlign;
        hr = IAudioClient_Initialize(r->ac, AUDCLNT_SHAREMODE_EXCLUSIVE,
                                     (is_out && ren_evt) ? AUDCLNT_STREAMFLAGS_EVENTCALLBACK : 0,
                                     dur, dur, r->wfx, NULL);
    }
    if (FAILED(hr)) {
        DWORD flags = is_lb ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0;
        if (is_out && ren_evt) flags |= AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
        if (is_out && r->wfx->nSamplesPerSec != req_sr) {
            r->wfx->nSamplesPerSec = req_sr;
            r->wfx->nAvgBytesPerSec = r->wfx->nSamplesPerSec * r->wfx->nBlockAlign;
            flags |= AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        }
        hr = IAudioClient_Initialize(r->ac, AUDCLNT_SHAREMODE_SHARED, flags, dur, 0, r->wfx, NULL);
    }
    if (FAILED(hr)) {
        CoTaskMemFree(r->wfx); r->wfx = NULL;
        IAudioClient_Release(r->ac); r->ac = NULL;
        IMMDevice_Release(r->dev); r->dev = NULL;
        return false;
    }

    if (is_out && ren_evt) IAudioClient_SetEventHandle(r->ac, ren_evt);
    UINT32 bsz = 0;
    IAudioClient_GetBufferSize(r->ac, &bsz);
    r->buf_frames = bsz;
    r->sr         = r->wfx->nSamplesPerSec;
    r->ch         = r->wfx->nChannels;
    r->bits       = r->wfx->wBitsPerSample;
    r->is_float   = wfx_is_float(r->wfx);

    if (is_out) {
        IAudioClient_GetService(r->ac, &kIID_IAudioRenderClient, (void**)&r->rc);
        BYTE* pData = NULL;
        if (r->rc && SUCCEEDED(IAudioRenderClient_GetBuffer(r->rc, bsz, &pData)) && pData) {
            memset(pData, 0, bsz * r->wfx->nBlockAlign);
            IAudioRenderClient_ReleaseBuffer(r->rc, bsz, AUDCLNT_BUFFERFLAGS_SILENT);
        }
    } else {
        IAudioClient_GetService(r->ac, &kIID_IAudioCaptureClient, (void**)&r->cc);
        r->pitch = lad_pitch_create(req_sr);
    }

    IAudioClient_Start(r->ac);
    r->active = true;
    return true;
}

static void close_node_io(NodeIoRuntime* r) {
    if (r->ac)  { IAudioClient_Stop(r->ac); IAudioClient_Release(r->ac); }
    if (r->cc)  IAudioCaptureClient_Release(r->cc);
    if (r->rc)  IAudioRenderClient_Release(r->rc);
    if (r->wfx) CoTaskMemFree(r->wfx);
    if (r->dev) IMMDevice_Release(r->dev);
    if (r->pitch) lad_pitch_destroy(r->pitch);
    memset(r, 0, sizeof(*r));
}

static void decode_pcm_sample(const uint8_t* p, uint32_t ch, uint32_t bits, bool is_float, float* out_l, float* out_r) {
    float l = 0.0f, r = 0.0f;
    if (is_float && bits == 32) {
        const float* fp = (const float*)p;
        l = fp[0];
        r = (ch > 1) ? fp[1] : l;
    } else if (bits == 16) {
        const int16_t* sp = (const int16_t*)p;
        l = (float)sp[0] * (1.0f / 32768.0f);
        r = (ch > 1) ? (float)sp[1] * (1.0f / 32768.0f) : l;
    } else if (bits == 32) {
        const int32_t* ip = (const int32_t*)p;
        l = (float)((double)ip[0] / 2147483648.0);
        r = (ch > 1) ? (float)((double)ip[1] / 2147483648.0) : l;
    }
    *out_l = l;
    *out_r = r;
}

static void encode_pcm_frames(uint8_t* dst, const float* l, const float* r, uint32_t frames,
                              uint32_t ch, uint32_t bits, bool is_float) {
    if (is_float && bits == 32) {
        float* fp = (float*)dst;
        for (uint32_t i = 0; i < frames; ++i) {
            float vl = l[i], vr = r[i];
            if (vl > 1.0f) vl = 1.0f; else if (vl < -1.0f) vl = -1.0f;
            if (vr > 1.0f) vr = 1.0f; else if (vr < -1.0f) vr = -1.0f;
            fp[i * ch + 0] = vl;
            if (ch > 1) fp[i * ch + 1] = vr;
            for (uint32_t c = 2; c < ch; ++c) fp[i * ch + c] = 0.0f;
        }
    } else if (bits == 16) {
        int16_t* sp = (int16_t*)dst;
        for (uint32_t i = 0; i < frames; ++i) {
            float vl = l[i], vr = r[i];
            if (vl > 1.0f) vl = 1.0f; else if (vl < -1.0f) vl = -1.0f;
            if (vr > 1.0f) vr = 1.0f; else if (vr < -1.0f) vr = -1.0f;
            sp[i * ch + 0] = (int16_t)(vl * 32767.0f);
            if (ch > 1) sp[i * ch + 1] = (int16_t)(vr * 32767.0f);
            for (uint32_t c = 2; c < ch; ++c) sp[i * ch + c] = 0;
        }
    } else if (bits == 32) {
        int32_t* ip = (int32_t*)dst;
        for (uint32_t i = 0; i < frames; ++i) {
            float vl = l[i], vr = r[i];
            if (vl > 1.0f) vl = 1.0f; else if (vl < -1.0f) vl = -1.0f;
            if (vr > 1.0f) vr = 1.0f; else if (vr < -1.0f) vr = -1.0f;
            ip[i * ch + 0] = (int32_t)(vl * 2147483647.0);
            if (ch > 1) ip[i * ch + 1] = (int32_t)(vr * 2147483647.0);
            for (uint32_t c = 2; c < ch; ++c) ip[i * ch + c] = 0;
        }
    }
}

static void drain_node_capture(NodeIoRuntime* r) {
    if (!r->active || !r->cc || !r->wfx) return;
    UINT32 pkt = 0;
    uint32_t bpf = r->wfx->nBlockAlign;
    while (SUCCEEDED(IAudioCaptureClient_GetNextPacketSize(r->cc, &pkt)) && pkt > 0) {
        BYTE* data = NULL;
        UINT32 num_frames = 0;
        DWORD flags = 0;
        if (FAILED(IAudioCaptureClient_GetBuffer(r->cc, &data, &num_frames, &flags, NULL, NULL))) break;
        bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
        uint32_t wp = r->wp;
        for (UINT32 i = 0; i < num_frames; ++i) {
            float l = 0.0f, r_s = 0.0f;
            if (!silent && data) {
                decode_pcm_sample(data + i * bpf, r->ch, r->bits, r->is_float, &l, &r_s);
            }
            r->ring_l[wp & RING_MASK] = l;
            r->ring_r[wp & RING_MASK] = r_s;
            wp++;
        }
        r->wp = wp;
        IAudioCaptureClient_ReleaseBuffer(r->cc, num_frames);
    }
}

static void pull_node_resampled(NodeIoRuntime* r, uint32_t target_sr, uint32_t out_frames) {
    if (!r->active || r->sr == 0) {
        memset(r->buf_l, 0, out_frames * sizeof(float));
        memset(r->buf_r, 0, out_frames * sizeof(float));
        return;
    }
    uint32_t wp = r->wp;
    int32_t avail_s = (int32_t)(wp - r->rp);
    uint32_t pad = out_frames + (r->is_loopback ? 960u : 640u);
    if (!r->primed) {
        if (avail_s < (int32_t)pad) {
            memset(r->buf_l, 0, out_frames * sizeof(float));
            memset(r->buf_r, 0, out_frames * sizeof(float));
            return;
        }
        r->rp = wp - pad;
        r->phase = 0.0;
        r->primed = true;
    }
    avail_s = (int32_t)(wp - r->rp);
    if (avail_s < 2) {
        r->rp = wp;
        r->phase = 0.0;
        r->primed = false;
        memset(r->buf_l, 0, out_frames * sizeof(float));
        memset(r->buf_r, 0, out_frames * sizeof(float));
        return;
    }
    if ((uint32_t)avail_s > out_frames + 3200u) {
        r->rp = wp - (out_frames + 960u);
        r->phase = 0.0;
    }

    double ratio = (double)r->sr / (double)target_sr;
    double ph = r->phase;
    uint32_t rp = r->rp;
    for (uint32_t i = 0; i < out_frames; ++i) {
        uint32_t adv = (uint32_t)ph;
        ph -= (double)adv;
        rp += adv;
        if ((int32_t)(wp - rp) < 2) {
            memset(&r->buf_l[i], 0, (out_frames - i) * sizeof(float));
            memset(&r->buf_r[i], 0, (out_frames - i) * sizeof(float));
            r->rp = wp;
            r->phase = 0.0;
            r->primed = false;
            return;
        }
        float f = (float)ph;
        uint32_t i0 = rp & RING_MASK;
        uint32_t i1 = (rp + 1u) & RING_MASK;
        r->buf_l[i] = r->ring_l[i0] + f * (r->ring_l[i1] - r->ring_l[i0]);
        r->buf_r[i] = r->ring_r[i0] + f * (r->ring_r[i1] - r->ring_r[i0]);
        ph += ratio;
    }
    uint32_t fin = (uint32_t)ph;
    rp += fin;
    if ((int32_t)(wp - rp) < 0) rp = wp;
    r->rp = rp;
    r->phase = ph - (double)fin;
}

static DWORD WINAPI wasapi_thread_proc(LPVOID param) {
    LadWasapiEngine* e = (LadWasapiEngine*)param;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);

    DWORD task_idx = 0;
    HANDLE hTask = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task_idx);

    IMMDeviceEnumerator* pEnum = NULL;
    CoCreateInstance(&kCLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &kIID_IMMDeviceEnumerator, (void**)&pEnum);

    HANDLE hRenEvt = CreateEventW(NULL, FALSE, FALSE, NULL);
    uint32_t req_buf = (e->host_buf > 0) ? e->host_buf : e->shmem->buffer_samples;
    if (req_buf < 32) req_buf = 64;
    if (req_buf > MAX_BLK) req_buf = MAX_BLK;

    int primary_out = -1;
    for (int n = 0; n < LAD_MAP_MAX_NODES; ++n) {
        const LadMapNode* nd = &e->shmem->nodes[n];
        if (!nd->used) continue;
        bool is_prim = (nd->kind == LAD_NODE_OUTPUT && primary_out < 0);
        if (init_node_io(pEnum, &e->io[n], nd, e->sr, req_buf, is_prim ? hRenEvt : NULL)) {
            if (is_prim && e->io[n].active) primary_out = n;
        }
    }

    lad_tuner_init(&e->tuner, e->sr);
    e->shmem->actual_sr  = e->sr;
    e->shmem->actual_buf = req_buf;

    LadMapNode snap_nodes[LAD_MAP_MAX_NODES];
    LadMapWire snap_wires[LAD_MAP_MAX_WIRES];
    memcpy(snap_nodes, e->shmem->nodes, sizeof(snap_nodes));
    memcpy(snap_wires, e->shmem->wires, sizeof(snap_wires));
    uint32_t snap_seq = e->shmem->seq;

    HANDLE waits[2] = { e->stop_evt, hRenEvt };
    while (e->running) {
        if (primary_out >= 0) {
            DWORD w = WaitForMultipleObjects(2, waits, FALSE, 20);
            if (w == WAIT_OBJECT_0 || !e->running) break;
        } else {
            DWORD w = WaitForSingleObject(e->stop_evt, 3);
            if (w == WAIT_OBJECT_0 || !e->running) break;
        }

        /* 1) Drain all active Capture / Loopback nodes */
        for (int n = 0; n < LAD_MAP_MAX_NODES; ++n) {
            if (e->io[n].active && (e->io[n].kind == LAD_NODE_INPUT || e->io[n].kind == LAD_NODE_LOOPBACK)) {
                drain_node_capture(&e->io[n]);
            }
        }

        uint32_t avail = req_buf;
        if (primary_out >= 0 && e->io[primary_out].ac) {
            UINT32 pad = 0;
            if (SUCCEEDED(IAudioClient_GetCurrentPadding(e->io[primary_out].ac, &pad))) {
                avail = (e->io[primary_out].buf_frames > pad) ? (e->io[primary_out].buf_frames - pad) : 0;
            } else {
                avail = 0;
            }
        }
        if (avail < req_buf) continue;

        uint32_t step = req_buf;
        while (avail >= step && e->running) {
            for (int n = 0; n < LAD_MAP_MAX_NODES; ++n) {
                if (e->io[n].active && (e->io[n].kind == LAD_NODE_INPUT || e->io[n].kind == LAD_NODE_LOOPBACK)) {
                    drain_node_capture(&e->io[n]);
                }
            }
            uint32_t cur_seq = e->shmem->seq;
            if (cur_seq != snap_seq) {
                memcpy(snap_nodes, e->shmem->nodes, sizeof(snap_nodes));
                memcpy(snap_wires, e->shmem->wires, sizeof(snap_wires));
                snap_seq = cur_seq;
            }
            float in_pk = 0.0f;
            bool any_tuner = false;

            /* 2) Pull + Gain + Tuner + Zero-Latency Pitch for every active Input / Loopback node */
            for (int n = 0; n < LAD_MAP_MAX_NODES; ++n) {
                const LadMapNode* nd = &snap_nodes[n];
                NodeIoRuntime* r = &e->io[n];
                if (!nd->used || !r->active) continue;
                if (nd->kind != LAD_NODE_INPUT && nd->kind != LAD_NODE_LOOPBACK) continue;

                pull_node_resampled(r, e->sr, step);
                if (nd->normalize_on && !nd->muted) {
                    lad_norm_process(&r->norm, r->buf_l, r->buf_r, step, e->sr);
                } else {
                    lad_norm_reset(&r->norm);
                }
                float g = nd->muted ? 0.0f : nd->volume;
                for (uint32_t i = 0; i < step; ++i) {
                    r->buf_l[i] *= g;
                    r->buf_r[i] *= g;
                    float a = fabsf(r->buf_l[i]);
                    if (a > in_pk) in_pk = a;
                }

                if (nd->tuner_on) {
                    any_tuner = true;
                    lad_tuner_feed(&e->tuner, r->buf_l, step);
                    e->shmem->tuner_midi  = e->tuner.midi;
                    e->shmem->tuner_cents = e->tuner.cents;
                    e->shmem->tuner_hz    = e->tuner.hz;
                }

                if (r->pitch && nd->pitch_enabled && fabsf(nd->pitch_st) >= 0.001f) {
                    lad_pitch_set_params(r->pitch, nd->pitch_st, nd->pitch_snap);
                    lad_pitch_process(r->pitch, r->buf_l, r->pitch_tmp, step);
                    float wet = nd->dry_wet;
                    if (wet < 0.0f) wet = 0.0f;
                    if (wet > 1.0f) wet = 1.0f;
                    float dry = 1.0f - wet;
                    for (uint32_t i = 0; i < step; ++i) {
                        float m = dry * r->buf_l[i] + wet * r->pitch_tmp[i];
                        r->buf_l[i] = m;
                        r->buf_r[i] = m;
                    }
                }
            }
            e->shmem->in_peak = in_pk;
            if (!any_tuner) e->shmem->tuner_midi = -1;

            /* 3) Clear ASIO bus & Output mix buffers */
            for (int c = 0; c < LAD_ASIO_CHANNELS; ++c) {
                memset(e->asio_in_buf[c],  0, step * sizeof(float));
                memset(e->asio_out_buf[c], 0, step * sizeof(float));
            }
            for (int n = 0; n < LAD_MAP_MAX_NODES; ++n) {
                if (snap_nodes[n].used && snap_nodes[n].kind == LAD_NODE_OUTPUT) {
                    memset(e->io[n].buf_l, 0, step * sizeof(float));
                    memset(e->io[n].buf_r, 0, step * sizeof(float));
                }
            }

            /* 4) Route Input/Loopback wires -> ASIO To Host */
            for (int w = 0; w < LAD_MAP_MAX_WIRES; ++w) {
                const LadMapWire* wr = &snap_wires[w];
                if (!wr->used || wr->muted || wr->src_node < 0 || wr->src_node >= LAD_MAP_MAX_NODES ||
                    wr->dst_node < 0 || wr->dst_node >= LAD_MAP_MAX_NODES) continue;
                const LadMapNode* sn = &snap_nodes[wr->src_node];
                const LadMapNode* dn = &snap_nodes[wr->dst_node];
                if (!sn->used || !dn->used) continue;
                if ((sn->kind == LAD_NODE_INPUT || sn->kind == LAD_NODE_LOOPBACK) &&
                    dn->kind == LAD_NODE_ASIO_TO_HOST) {
                    int ch = dn->asio_pair * 2 + (wr->dst_pin & 1);
                    if (ch >= 0 && ch < LAD_ASIO_CHANNELS) {
                        const float* src = (wr->src_pin == 0) ? e->io[wr->src_node].buf_l : e->io[wr->src_node].buf_r;
                        float* dst = e->asio_in_buf[ch];
                        float g = dn->muted ? 0.0f : dn->volume;
                        for (uint32_t i = 0; i < step; ++i) dst[i] += src[i] * g;
                    }
                }
            }

            /* 5) Run ASIO Host callback (or loop-through in Standalone Monitor) */
            if (e->host_cb) {
                float* ain[LAD_ASIO_CHANNELS];
                float* aout[LAD_ASIO_CHANNELS];
                for (int c = 0; c < LAD_ASIO_CHANNELS; ++c) {
                    ain[c]  = e->asio_in_buf[c];
                    aout[c] = e->asio_out_buf[c];
                }
                e->host_cb(e->host_ctx, ain, aout, step);
            } else {
                for (int c = 0; c < LAD_ASIO_CHANNELS; ++c) {
                    memcpy(e->asio_out_buf[c], e->asio_in_buf[c], step * sizeof(float));
                }
            }

            /* 6) Route Input/Loopback/ASIO_FROM_HOST wires -> Physical Outputs */
            for (int w = 0; w < LAD_MAP_MAX_WIRES; ++w) {
                const LadMapWire* wr = &snap_wires[w];
                if (!wr->used || wr->muted || wr->src_node < 0 || wr->src_node >= LAD_MAP_MAX_NODES ||
                    wr->dst_node < 0 || wr->dst_node >= LAD_MAP_MAX_NODES) continue;
                const LadMapNode* sn = &snap_nodes[wr->src_node];
                const LadMapNode* dn = &snap_nodes[wr->dst_node];
                if (!sn->used || !dn->used || dn->kind != LAD_NODE_OUTPUT) continue;

                const float* src = NULL;
                float g = dn->muted ? 0.0f : dn->volume;
                if (sn->kind == LAD_NODE_INPUT || sn->kind == LAD_NODE_LOOPBACK) {
                    src = (wr->src_pin == 0) ? e->io[wr->src_node].buf_l : e->io[wr->src_node].buf_r;
                } else if (sn->kind == LAD_NODE_ASIO_FROM_HOST) {
                    int ch = sn->asio_pair * 2 + (wr->src_pin & 1);
                    if (ch >= 0 && ch < LAD_ASIO_CHANNELS) {
                        src = e->asio_out_buf[ch];
                        g *= sn->muted ? 0.0f : sn->volume;
                    }
                }
                if (src) {
                    float* dst = (wr->dst_pin == 0) ? e->io[wr->dst_node].buf_l : e->io[wr->dst_node].buf_r;
                    for (uint32_t i = 0; i < step; ++i) dst[i] += src[i] * g;
                }
            }

            /* 7) Write all active Output nodes to WASAPI Render */
            float out_pk = 0.0f;
            for (int n = 0; n < LAD_MAP_MAX_NODES; ++n) {
                NodeIoRuntime* r = &e->io[n];
                if (!r->active || r->kind != LAD_NODE_OUTPUT || !r->rc || !r->wfx) continue;

                for (uint32_t i = 0; i < step; ++i) {
                    float al = fabsf(r->buf_l[i]);
                    float ar = fabsf(r->buf_r[i]);
                    if (al > out_pk) out_pk = al;
                    if (ar > out_pk) out_pk = ar;
                }

                UINT32 pad = 0;
                if (SUCCEEDED(IAudioClient_GetCurrentPadding(r->ac, &pad)) && (r->buf_frames - pad) >= step) {
                    BYTE* dst = NULL;
                    if (SUCCEEDED(IAudioRenderClient_GetBuffer(r->rc, step, &dst)) && dst) {
                        encode_pcm_frames(dst, r->buf_l, r->buf_r, step, r->ch, r->bits, r->is_float);
                        IAudioRenderClient_ReleaseBuffer(r->rc, step, 0);
                    }
                }
            }
            e->shmem->out_peak = out_pk;
            e->shmem->callback_count++;
            avail -= step;
        }
    }

    for (int n = 0; n < LAD_MAP_MAX_NODES; ++n) close_node_io(&e->io[n]);
    if (pEnum)   IMMDeviceEnumerator_Release(pEnum);
    if (hRenEvt) CloseHandle(hRenEvt);
    if (hTask)   AvRevertMmThreadCharacteristics(hTask);
    CoUninitialize();
    return 0;
}

LadWasapiEngine* lad_wasapi_start(LadSharedState* shmem, LadAudioHostCallback host_cb,
                                  void* host_ctx, uint32_t host_buf_frames, uint32_t requested_sr) {
    if (!shmem) return NULL;
    LadWasapiEngine* e = (LadWasapiEngine*)calloc(1, sizeof(LadWasapiEngine));
    if (!e) return NULL;
    e->shmem    = shmem;
    e->host_cb  = host_cb;
    e->host_ctx = host_ctx;
    e->host_buf = host_buf_frames;
    e->sr       = (requested_sr > 0) ? requested_sr : (shmem->sample_rate > 0 ? shmem->sample_rate : 48000);
    e->running  = true;
    e->stop_evt = CreateEventW(NULL, TRUE, FALSE, NULL);
    e->thread   = CreateThread(NULL, 0, wasapi_thread_proc, e, 0, NULL);
    if (!e->thread) {
        CloseHandle(e->stop_evt);
        free(e);
        return NULL;
    }
    return e;
}

void lad_wasapi_stop(LadWasapiEngine* eng) {
    if (!eng) return;
    eng->running = false;
    if (eng->stop_evt) SetEvent(eng->stop_evt);
    if (eng->thread) {
        if (WaitForSingleObject(eng->thread, 5000) != WAIT_OBJECT_0) {
            return;
        }
        CloseHandle(eng->thread);
    }
    if (eng->stop_evt) CloseHandle(eng->stop_evt);
    free(eng);
}

uint32_t lad_wasapi_get_sample_rate(const LadWasapiEngine* eng) {
    return eng ? eng->sr : 48000;
}

uint32_t lad_wasapi_get_latency_frames(const LadWasapiEngine* eng) {
    if (!eng) return 128;
    return (eng->host_buf > 0) ? eng->host_buf : 128;
}
