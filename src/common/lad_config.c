#include "common/lad_config.h"
#include "audio/lad_wasapi.h"
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void init_default_map(LadSharedState* st) {
    memset(st->nodes, 0, sizeof(st->nodes));
    memset(st->wires, 0, sizeof(st->wires));

    LadDeviceList devs;
    lad_wasapi_enum_devices(&devs);

    /* Node 0: Default Input */
    LadMapNode* n0 = &st->nodes[0];
    n0->used = true;
    n0->kind = LAD_NODE_INPUT;
    n0->x = 140.0f; n0->y = 50.0f;
    n0->volume = 1.0f; n0->vol_lo = 0.0f; n0->vol_hi = 2.0f;
    n0->tuner_on = true;
    n0->normalize_on = false;
    n0->pitch_enabled = true;
    n0->pitch_st = -12.0f;
    n0->pitch_lo = -48.0f; n0->pitch_hi = 48.0f;
    n0->pitch_snap = false;
    n0->dry_wet = 1.0f;
    if (devs.num_inputs > 0) {
        uint32_t def = 0;
        for (uint32_t i = 0; i < devs.num_inputs; ++i) if (devs.inputs[i].is_default) { def = i; break; }
        snprintf(n0->name, sizeof(n0->name), "%s", devs.inputs[def].name);
        wcsncpy(n0->dev_id, devs.inputs[def].id, 255);
    } else {
        snprintf(n0->name, sizeof(n0->name), "Default Input");
    }

    /* Node 1: ASIO To App (Ch 1-2) */
    LadMapNode* n1 = &st->nodes[1];
    n1->used = true;
    n1->kind = LAD_NODE_ASIO_TO_HOST;
    n1->asio_pair = 0;
    n1->x = 140.0f; n1->y = 190.0f;
    n1->volume = 1.0f; n1->vol_lo = 0.0f; n1->vol_hi = 2.0f;
    snprintf(n1->name, sizeof(n1->name), "To App (ASIO 1-2)");

    /* Node 2: ASIO From App (Ch 1-2) */
    LadMapNode* n2 = &st->nodes[2];
    n2->used = true;
    n2->kind = LAD_NODE_ASIO_FROM_HOST;
    n2->asio_pair = 0;
    n2->x = 380.0f; n2->y = 50.0f;
    n2->volume = 1.0f; n2->vol_lo = 0.0f; n2->vol_hi = 2.0f;
    snprintf(n2->name, sizeof(n2->name), "From App (ASIO 1-2)");

    /* Node 3: Default Output */
    LadMapNode* n3 = &st->nodes[3];
    n3->used = true;
    n3->kind = LAD_NODE_OUTPUT;
    n3->x = 380.0f; n3->y = 190.0f;
    n3->volume = 1.0f; n3->vol_lo = 0.0f; n3->vol_hi = 2.0f;
    if (devs.num_outputs > 0) {
        uint32_t def = 0;
        for (uint32_t i = 0; i < devs.num_outputs; ++i) if (devs.outputs[i].is_default) { def = i; break; }
        snprintf(n3->name, sizeof(n3->name), "%s", devs.outputs[def].name);
        wcsncpy(n3->dev_id, devs.outputs[def].id, 255);
    } else {
        snprintf(n3->name, sizeof(n3->name), "Default Output");
    }

    /* Default wires: Input(0) -> ASIO To Host(1), ASIO From Host(2) -> Output(3) */
    st->wires[0] = (LadMapWire){ true, 0, 0, 1, 0, false };
    st->wires[1] = (LadMapWire){ true, 0, 1, 1, 1, false };
    st->wires[2] = (LadMapWire){ true, 2, 0, 3, 0, false };
    st->wires[3] = (LadMapWire){ true, 2, 1, 3, 1, false };
}

static void lad_init_defaults(LadSharedState* st) {
    memset(st, 0, sizeof(*st));
    st->magic          = LAD_SHMEM_MAGIC;
    st->version        = LAD_SHMEM_VERSION;
    st->struct_size    = (uint32_t)sizeof(LadSharedState);
    st->seq            = 1;
    st->buffer_samples = 128;
    st->sample_rate    = 48000;
    st->tuner_midi     = -1;
    init_default_map(st);
}

static void lad_get_ini_path(wchar_t* out, size_t cap) {
    wchar_t appdata[MAX_PATH] = L"";
    DWORD n = GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    if (n > 0 && n < MAX_PATH - 32) {
        swprintf(out, cap, L"%ls\\RigbyLad", appdata);
        CreateDirectoryW(out, NULL);
        swprintf(out, cap, L"%ls\\RigbyLad\\lad_v2.ini", appdata);
    } else {
        swprintf(out, cap, L"lad_v2.ini");
    }
}

LadSharedState* lad_shmem_open(void** out_handle) {
    HANDLE hMap = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE,
                                     0, (DWORD)sizeof(LadSharedState), LAD_SHMEM_NAME);
    if (!hMap) {
        if (out_handle) *out_handle = NULL;
        return NULL;
    }
    bool existed = (GetLastError() == ERROR_ALREADY_EXISTS);
    LadSharedState* st = (LadSharedState*)MapViewOfFile(hMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(LadSharedState));
    if (!st) {
        CloseHandle(hMap);
        if (out_handle) *out_handle = NULL;
        return NULL;
    }
    if (!existed || st->magic != LAD_SHMEM_MAGIC ||
        st->version != LAD_SHMEM_VERSION ||
        st->struct_size != (uint32_t)sizeof(LadSharedState)) {
        lad_init_defaults(st);
        lad_config_load(st);
    }
    if (out_handle) *out_handle = (void*)hMap;
    return st;
}

void lad_shmem_close(LadSharedState* st, void* handle) {
    if (st) UnmapViewOfFile(st);
    if (handle) CloseHandle((HANDLE)handle);
}

void lad_config_load(LadSharedState* st) {
    if (!st) return;
    wchar_t path[MAX_PATH];
    lad_get_ini_path(path, MAX_PATH);
    FILE* f = _wfopen(path, L"rb");
    if (!f) return;

    char line[1024];
    int cur_node = -1;
    int cur_wire = -1;
    bool cleared_map = false;

    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        if (!line[0]) continue;

        if (strncmp(line, "[node ", 6) == 0) {
            if (!cleared_map) {
                memset(st->nodes, 0, sizeof(st->nodes));
                memset(st->wires, 0, sizeof(st->wires));
                cleared_map = true;
            }
            cur_node = atoi(line + 6);
            cur_wire = -1;
            if (cur_node >= 0 && cur_node < LAD_MAP_MAX_NODES) {
                memset(&st->nodes[cur_node], 0, sizeof(LadMapNode));
                st->nodes[cur_node].used     = true;
                st->nodes[cur_node].volume   = 1.0f;
                st->nodes[cur_node].vol_lo   = 0.0f;
                st->nodes[cur_node].vol_hi   = 2.0f;
                st->nodes[cur_node].pitch_lo = -48.0f;
                st->nodes[cur_node].pitch_hi = 48.0f;
                st->nodes[cur_node].dry_wet  = 1.0f;
            } else cur_node = -1;
            continue;
        }
        if (strncmp(line, "[wire ", 6) == 0) {
            cur_wire = atoi(line + 6);
            cur_node = -1;
            if (cur_wire >= 0 && cur_wire < LAD_MAP_MAX_WIRES) {
                memset(&st->wires[cur_wire], 0, sizeof(LadMapWire));
                st->wires[cur_wire].used = true;
            } else cur_wire = -1;
            continue;
        }

        char* eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        const char* k = line;
        const char* v = eq + 1;

        if (cur_node >= 0) {
            LadMapNode* nd = &st->nodes[cur_node];
            if (strcmp(k, "kind") == 0)             nd->kind = (LadNodeKind)atoi(v);
            else if (strcmp(k, "name") == 0)        snprintf(nd->name, sizeof(nd->name), "%s", v);
            else if (strcmp(k, "dev_id") == 0)      MultiByteToWideChar(CP_UTF8, 0, v, -1, nd->dev_id, 256);
            else if (strcmp(k, "asio_pair") == 0)   nd->asio_pair = atoi(v);
            else if (strcmp(k, "x") == 0)           nd->x = (float)atof(v);
            else if (strcmp(k, "y") == 0)           nd->y = (float)atof(v);
            else if (strcmp(k, "volume") == 0)      nd->volume = (float)atof(v);
            else if (strcmp(k, "vol_lo") == 0)      nd->vol_lo = (float)atof(v);
            else if (strcmp(k, "vol_hi") == 0)      nd->vol_hi = (float)atof(v);
            else if (strcmp(k, "exclusive") == 0)   nd->exclusive = (atoi(v) != 0);
            else if (strcmp(k, "tuner_on") == 0)    nd->tuner_on = (atoi(v) != 0);
            else if (strcmp(k, "normalize_on") == 0) nd->normalize_on = (atoi(v) != 0);
            else if (strcmp(k, "muted") == 0)       nd->muted = (atoi(v) != 0);
            else if (strcmp(k, "pitch_enabled") == 0 || strcmp(k, "oct_enabled") == 0) nd->pitch_enabled = (atoi(v) != 0);
            else if (strcmp(k, "pitch_st") == 0)      nd->pitch_st = (float)atof(v);
            else if (strcmp(k, "pitch_lo") == 0)      nd->pitch_lo = (float)atof(v);
            else if (strcmp(k, "pitch_hi") == 0)      nd->pitch_hi = (float)atof(v);
            else if (strcmp(k, "pitch_snap") == 0 || strcmp(k, "oct_snap") == 0)       nd->pitch_snap = (atoi(v) != 0);
            else if (strcmp(k, "dry_wet") == 0)     nd->dry_wet = (float)atof(v);
        } else if (cur_wire >= 0) {
            LadMapWire* wr = &st->wires[cur_wire];
            if (strcmp(k, "src") == 0)      wr->src_node = atoi(v);
            else if (strcmp(k, "sp") == 0)  wr->src_pin  = atoi(v);
            else if (strcmp(k, "dst") == 0) wr->dst_node = atoi(v);
            else if (strcmp(k, "dp") == 0)  wr->dst_pin  = atoi(v);
            else if (strcmp(k, "muted") == 0) wr->muted = (atoi(v) != 0);
        } else {
            if (strcmp(k, "buffer_samples") == 0) {
                uint32_t b = (uint32_t)atoi(v);
                if (b >= 32 && b <= 2048) st->buffer_samples = b;
            } else if (strcmp(k, "sample_rate") == 0) {
                uint32_t sr = (uint32_t)atoi(v);
                if (sr == 44100 || sr == 48000 || sr == 96000) st->sample_rate = sr;
            }
        }
    }
    fclose(f);
}

void lad_config_save(const LadSharedState* st) {
    if (!st) return;
    wchar_t path[MAX_PATH];
    lad_get_ini_path(path, MAX_PATH);
    FILE* f = _wfopen(path, L"wb");
    if (!f) return;

    fprintf(f, "buffer_samples=%u\n", st->buffer_samples);
    fprintf(f, "sample_rate=%u\n",    st->sample_rate);

    for (int i = 0; i < LAD_MAP_MAX_NODES; ++i) {
        const LadMapNode* nd = &st->nodes[i];
        if (!nd->used) continue;
        char dev_u8[512] = "";
        WideCharToMultiByte(CP_UTF8, 0, nd->dev_id, -1, dev_u8, sizeof(dev_u8), NULL, NULL);
        fprintf(f, "[node %d]\n", i);
        fprintf(f, "kind=%d\n", (int)nd->kind);
        fprintf(f, "name=%s\n", nd->name);
        fprintf(f, "dev_id=%s\n", dev_u8);
        fprintf(f, "asio_pair=%d\n", nd->asio_pair);
        fprintf(f, "x=%.1f\ny=%.1f\n", nd->x, nd->y);
        fprintf(f, "volume=%.4f\nvol_lo=%.4f\nvol_hi=%.4f\n", nd->volume, nd->vol_lo, nd->vol_hi);
        fprintf(f, "exclusive=%d\ntuner_on=%d\nnormalize_on=%d\nmuted=%d\n",
                nd->exclusive ? 1 : 0, nd->tuner_on ? 1 : 0,
                nd->normalize_on ? 1 : 0, nd->muted ? 1 : 0);
        fprintf(f, "pitch_enabled=%d\npitch_st=%.4f\npitch_lo=%.4f\npitch_hi=%.4f\npitch_snap=%d\ndry_wet=%.4f\n",
                nd->pitch_enabled ? 1 : 0, nd->pitch_st, nd->pitch_lo, nd->pitch_hi,
                nd->pitch_snap ? 1 : 0, nd->dry_wet);
    }

    for (int i = 0; i < LAD_MAP_MAX_WIRES; ++i) {
        const LadMapWire* wr = &st->wires[i];
        if (!wr->used) continue;
        fprintf(f, "[wire %d]\nsrc=%d\nsp=%d\ndst=%d\ndp=%d\nmuted=%d\n",
                i, wr->src_node, wr->src_pin, wr->dst_node, wr->dst_pin, wr->muted ? 1 : 0);
    }
    fclose(f);
}
