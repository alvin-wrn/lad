#include "ui/lad_gui.h"
#include "ui/lad_icon_data.h"
#include "common/lad_config.h"
#include "audio/lad_wasapi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <shellapi.h>

#define LAD_W 1240
#define LAD_H 760

#define TITLEBAR_H 28
#define TOP_H      42
#define SB_W       268
#define INSP_H     192

/* Rigby Chromatic Hierarchy (Borderless, zero separator lines) */
#define COL_STAGE      RGB(16, 16, 18)   /* #101012 - Deepest map canvas */
#define COL_TRANSPORT  RGB(19, 19, 22)   /* #131316 - Transport strip */
#define COL_CARD       RGB(23, 23, 27)   /* #17171B - Titlebar, Sidebar, Inspector */
#define COL_NODE       RGB(29, 29, 35)   /* #1D1D23 - Map node card */
#define COL_NODE_SEL   RGB(44, 24, 36)   /* #2C1824 - Selected node tint */
#define COL_CONTROL    RGB(35, 35, 42)   /* #23232A - Interactive pills & inputs */
#define COL_HOVER      RGB(48, 48, 58)   /* #30303A - Hover state */
#define COL_TEXT       RGB(244, 244, 246)
#define COL_TEXT_SOFT  RGB(198, 198, 210)
#define COL_MUTED      RGB(132, 132, 146)
#define COL_MAGENTA    RGB(157, 23, 77)  /* #9D174D */
#define COL_MAGENTA_HI RGB(190, 24, 93)  /* #BE185D */
#define COL_WIRE_DIM   RGB(98, 26, 58)   /* Subtle semi-transparent wire */
#define COL_GREEN      RGB(74, 222, 128)
#define COL_AMBER      RGB(251, 191, 36)
#define COL_CYAN       RGB(56, 189, 248)
#define COL_RED        RGB(185, 28, 28)

typedef struct SbEntry {
    LadNodeKind kind;
    int32_t     dev_idx;
    char        label[64];
    RECT        rect;
} SbEntry;

typedef struct LadGuiState {
    LadSharedState*  shmem;
    bool             is_standalone;
    LadDeviceList    devs;
    HFONT            f_tb, f_bold, f_reg, f_xs;
    bool             monitor_on;
    LadWasapiEngine* mon_eng;
    char             toast[128];
    DWORD            toast_until;
    bool             is_reg;
    uint32_t         reg_tick;

    /* Map viewport & interaction */
    float            zoom, pan_x, pan_y;
    int              sel_node;
    bool             sel_nodes[LAD_MAP_MAX_NODES];
    bool             sel_wires[LAD_MAP_MAX_WIRES];
    int              hov_wire;
    int              drag_node;
    int              drag_ox, drag_oy;
    float            drag_start_x[LAD_MAP_MAX_NODES];
    float            drag_start_y[LAD_MAP_MAX_NODES];
    bool             marquee;
    int              marq_x0, marq_y0, marq_x1, marq_y1;
    bool             panning;
    int              pan_lx, pan_ly;

    bool             wiring;
    int              wire_src_node, wire_src_pin;
    bool             wire_from_in;
    int              mouse_x, mouse_y;

    /* Node / Wire Context Menu */
    int              ctx_mode; /* 0=none, 1=node, 2=wire */
    int              ctx_idx;
    int              ctx_x, ctx_y;
    RECT             r_ctx_rect;

    /* Sidebar */
    int              sb_scroll;
    bool             sb_sec_open[4];
    RECT             r_sb_sec_hdr[4];
    SbEntry          sb_items[96];
    int              sb_cnt;
    int              sb_drag_idx;

    /* Anti-aliased 32x32 SDF vector icon masks */
    bool             icons_ready;
    uint8_t          icon_masks[5][32 * 32];

    /* Info tooltip */
    const char*      tooltip_txt;
    int              tooltip_x, tooltip_y;

    /* Inspector dragging & text editing */
    int              drag_sl; /* 1=pitch, 2=mix, 3=vol */
    int              edit_mode; /* 0=none, 1=pitch_val, 2=pitch_lo, 3=pitch_hi, 4=vol_val, 5=vol_lo, 6=vol_hi */
    char             edit_buf[32];

    /* Titlebar & Header Hitboxes */
    RECT r_tb_min, r_tb_max, r_tb_close;
    RECT r_hdr_reg, r_hdr_bufs[4], r_sb_refresh;
    RECT r_map_vp;
    RECT r_node_box[LAD_MAP_MAX_NODES];
    RECT r_in_pin[LAD_MAP_MAX_NODES][2];
    RECT r_out_pin[LAD_MAP_MAX_NODES][2];

    /* Inspector hitboxes */
    RECT r_insp_del, r_insp_mute, r_insp_excl, r_insp_tuner, r_insp_norm;
    RECT r_insp_vol_lo, r_insp_vol_sl, r_insp_vol_hi, r_insp_vol_val;
    RECT r_insp_pitch_on, r_insp_snap;
    RECT r_insp_pitch_lo, r_insp_pitch_sl, r_insp_pitch_hi, r_insp_pitch_val;
    RECT r_insp_mix_sl;
} LadGuiState;

static void format_clsid_w(wchar_t* out, size_t cap) {
    swprintf(out, cap, L"{7A4E9C21-5B38-4D92-A6F0-81C3E5094B12}");
}

static bool reg_one_arch(const wchar_t* dll_path, REGSAM wow_flag) {
    if (!dll_path || !dll_path[0]) return false;
    wchar_t clsid[64];
    format_clsid_w(clsid, 64);

    wchar_t key_clsid[160], key_inproc[192];
    swprintf(key_clsid, 160, L"SOFTWARE\\Classes\\CLSID\\%ls", clsid);
    swprintf(key_inproc, 192, L"SOFTWARE\\Classes\\CLSID\\%ls\\InprocServer32", clsid);

    HKEY hk = NULL;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, key_clsid, 0, NULL, 0, KEY_WRITE | wow_flag, NULL, &hk, NULL) != ERROR_SUCCESS) return false;
    RegSetValueExW(hk, NULL, 0, REG_SZ, (const BYTE*)L"Light Audio Driver", sizeof(L"Light Audio Driver"));
    RegCloseKey(hk);

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, key_inproc, 0, NULL, 0, KEY_WRITE | wow_flag, NULL, &hk, NULL) != ERROR_SUCCESS) return false;
    RegSetValueExW(hk, NULL, 0, REG_SZ, (const BYTE*)dll_path, (DWORD)((wcslen(dll_path) + 1) * sizeof(wchar_t)));
    RegSetValueExW(hk, L"ThreadingModel", 0, REG_SZ, (const BYTE*)L"Apartment", sizeof(L"Apartment"));
    RegCloseKey(hk);

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\ASIO\\Light Audio Driver", 0, NULL, 0, KEY_WRITE | wow_flag, NULL, &hk, NULL) != ERROR_SUCCESS) return false;
    RegSetValueExW(hk, L"CLSID", 0, REG_SZ, (const BYTE*)clsid, (DWORD)((wcslen(clsid) + 1) * sizeof(wchar_t)));
    RegSetValueExW(hk, L"Description", 0, REG_SZ, (const BYTE*)L"Light Audio Driver", sizeof(L"Light Audio Driver"));
    RegCloseKey(hk);
    return true;
}

bool lad_asio_is_registered(void) {
    HKEY hk64 = NULL, hk32 = NULL;
    bool ok64 = (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\ASIO\\Light Audio Driver", 0, KEY_READ | KEY_WOW64_64KEY, &hk64) == ERROR_SUCCESS);
    bool ok32 = (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\ASIO\\Light Audio Driver", 0, KEY_READ | KEY_WOW64_32KEY, &hk32) == ERROR_SUCCESS);
    if (hk64) RegCloseKey(hk64);
    if (hk32) RegCloseKey(hk32);
    return ok64 && ok32;
}

bool lad_asio_register_dll(const wchar_t* dll_path) {
    if (!dll_path || !dll_path[0]) return false;
    wchar_t dir[MAX_PATH] = L"";
    wcsncpy(dir, dll_path, MAX_PATH - 1);
    wchar_t* slash = wcsrchr(dir, L'\\');
    if (slash) *(slash + 1) = L'\0';
    else dir[0] = L'\0';

    wchar_t dll64[MAX_PATH], dll32[MAX_PATH];
    swprintf(dll64, MAX_PATH, L"%lsLadAsio64.dll", dir);
    swprintf(dll32, MAX_PATH, L"%lsLadAsio32.dll", dir);

    bool ok64 = reg_one_arch(dll64, KEY_WOW64_64KEY);
    bool ok32 = reg_one_arch(dll32, KEY_WOW64_32KEY);
    return ok64 || ok32;
}

bool lad_asio_unregister_dll(void) {
    wchar_t clsid[64], key_inproc[192], key_clsid[160];
    format_clsid_w(clsid, 64);
    swprintf(key_inproc, 192, L"SOFTWARE\\Classes\\CLSID\\%ls\\InprocServer32", clsid);
    swprintf(key_clsid, 160, L"SOFTWARE\\Classes\\CLSID\\%ls", clsid);
    REGSAM flags[2] = { KEY_WOW64_64KEY, KEY_WOW64_32KEY };
    for (int i = 0; i < 2; ++i) {
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\ASIO\\Light Audio Driver", flags[i], 0);
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, key_inproc, flags[i], 0);
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, key_clsid, flags[i], 0);
    }
    return true;
}

static void fill_rect_solid(HDC hdc, RECT r, COLORREF bg) {
    HBRUSH br = CreateSolidBrush(bg);
    FillRect(hdc, &r, br);
    DeleteObject(br);
}

static void fill_round(HDC hdc, RECT r, COLORREF bg, int rad) {
    HBRUSH br = CreateSolidBrush(bg);
    HPEN pen = CreatePen(PS_NULL, 0, 0);
    HGDIOBJ ob = SelectObject(hdc, br);
    HGDIOBJ op = SelectObject(hdc, pen);
    RoundRect(hdc, r.left, r.top, r.right + 1, r.bottom + 1, rad, rad);
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
    DeleteObject(br);
    DeleteObject(pen);
}

static void draw_txt(HDC hdc, RECT r, const char* txt, COLORREF col, HFONT f, UINT fmt) {
    wchar_t wbuf[256];
    MultiByteToWideChar(CP_UTF8, 0, txt ? txt : "", -1, wbuf, 256);
    HGDIOBJ of = SelectObject(hdc, f);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, col);
    DrawTextW(hdc, wbuf, -1, &r, fmt | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(hdc, of);
}

/* Crisp vector/SVG-style window control glyphs (no ASCII) */
static void draw_tb_glyph(HDC hdc, RECT r, int kind, COLORREF col) {
    int cx = (r.left + r.right) / 2;
    int cy = (r.top + r.bottom) / 2;
    HPEN pen = CreatePen(PS_SOLID, 1, col);
    HGDIOBJ op = SelectObject(hdc, pen);
    HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    if (kind == 0) { /* Minimize */
        MoveToEx(hdc, cx - 5, cy, NULL);
        LineTo(hdc, cx + 6, cy);
    } else if (kind == 1) { /* Maximize */
        Rectangle(hdc, cx - 4, cy - 4, cx + 5, cy + 5);
    } else { /* Close */
        MoveToEx(hdc, cx - 4, cy - 4, NULL); LineTo(hdc, cx + 5, cy + 5);
        MoveToEx(hdc, cx + 4, cy - 4, NULL); LineTo(hdc, cx - 5, cy + 5);
    }
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
    DeleteObject(pen);
}

/* 4x4 Supersampled Anti-Aliased SDF Vector Icons (32x32) */
static float sdf_seg(float px, float py, float ax, float ay, float bx, float by) {
    float pax = px - ax, pay = py - ay, bax = bx - ax, bay = by - ay;
    float d2 = bax * bax + bay * bay;
    float h = (d2 > 1e-6f) ? ((pax * bax + pay * bay) / d2) : 0.0f;
    if (h < 0.0f) h = 0.0f;
    if (h > 1.0f) h = 1.0f;
    float dx = pax - bax * h, dy = pay - bay * h;
    return sqrtf(dx * dx + dy * dy);
}

static float sdf_round_box(float px, float py, float bx, float by, float r) {
    float qx = fabsf(px) - bx + r;
    float qy = fabsf(py) - by + r;
    float mx = (qx > 0.0f ? qx : 0.0f);
    float my = (qy > 0.0f ? qy : 0.0f);
    float inside = (qx > qy ? qx : qy);
    if (inside > 0.0f) inside = 0.0f;
    return sqrtf(mx * mx + my * my) + inside - r;
}

static float eval_icon_sdf(int kind, float x, float y) {
    /* Coordinates in [-16 .. +16] */
    if (kind == 0) { /* Studio Condenser Mic */
        float d_cap = sdf_round_box(x, y + 4.0f, 4.2f, 7.2f, 4.0f);
        float d_arc = 1e9f;
        if (y >= -2.5f) {
            float r = sqrtf(x * x + (y + 1.0f) * (y + 1.0f));
            d_arc = fabsf(r - 7.6f) - 1.05f;
        }
        float d_stem = sdf_seg(x, y, 0.0f, 6.8f, 0.0f, 11.5f) - 1.05f;
        float d_base = sdf_seg(x, y, -4.8f, 11.5f, 4.8f, 11.5f) - 1.05f;
        float d = d_cap;
        if (d_arc < d) d = d_arc;
        if (d_stem < d) d = d_stem;
        if (d_base < d) d = d_base;
        return d;
    } else if (kind == 1) { /* Loopback / System Audio */
        float r = sqrtf(x * x + y * y);
        float d = 1e9f;
        if (fabsf(y) > 1.8f) d = fabsf(r - 8.2f) - 1.15f;
        float a1 = sdf_seg(x, y, 8.2f, -2.0f, 5.2f, -5.2f) - 1.05f;
        float a2 = sdf_seg(x, y, 8.2f, -2.0f, 11.2f, -4.8f) - 1.05f;
        float b1 = sdf_seg(x, y, -8.2f, 2.0f, -5.2f, 5.2f) - 1.05f;
        float b2 = sdf_seg(x, y, -8.2f, 2.0f, -11.2f, 4.8f) - 1.05f;
        float c_dot = sqrtf(x * x + y * y) - 2.3f;
        if (a1 < d) d = a1;
        if (a2 < d) d = a2;
        if (b1 < d) d = b1;
        if (b2 < d) d = b2;
        if (c_dot < d) d = c_dot;
        return d;
    } else if (kind == 2 || kind == 3) { /* ASIO To App (down) / From App (up) */
        float box = fabsf(sdf_round_box(x, y, 10.5f, 9.0f, 3.5f)) - 0.95f;
        float sgn = (kind == 2) ? 1.0f : -1.0f;
        float stem = sdf_seg(x, y, 0.0f, -4.8f * sgn, 0.0f, 4.8f * sgn) - 1.10f;
        float w1   = sdf_seg(x, y, 0.0f, 4.8f * sgn, -4.0f, 0.8f * sgn) - 1.10f;
        float w2   = sdf_seg(x, y, 0.0f, 4.8f * sgn,  4.0f, 0.8f * sgn) - 1.10f;
        float d = box;
        if (stem < d) d = stem;
        if (w1 < d) d = w1;
        if (w2 < d) d = w2;
        return d;
    } else { /* Modern Speaker + Waves */
        float body = sdf_round_box(x + 6.5f, y, 3.2f, 4.0f, 1.2f);
        float cone1 = sdf_seg(x, y, -4.2f, -3.5f, 0.8f, -8.2f) - 1.05f;
        float cone2 = sdf_seg(x, y, -4.2f,  3.5f, 0.8f,  8.2f) - 1.05f;
        float cone3 = sdf_seg(x, y,  0.8f, -8.2f, 0.8f,  8.2f) - 1.05f;
        float w1 = 1e9f, w2 = 1e9f;
        if (x > 2.0f) {
            float r1 = sqrtf((x - 1.5f) * (x - 1.5f) + y * y);
            if (fabsf(y) < 5.5f) w1 = fabsf(r1 - 5.2f) - 1.0f;
            if (fabsf(y) < 8.5f) w2 = fabsf(r1 - 9.0f) - 1.0f;
        }
        float d = body;
        if (cone1 < d) d = cone1;
        if (cone2 < d) d = cone2;
        if (cone3 < d) d = cone3;
        if (w1 < d) d = w1;
        if (w2 < d) d = w2;
        return d;
    }
}

static void init_sdf_icons(LadGuiState* g) {
    if (g->icons_ready) return;
    for (int k = 0; k < 5; ++k) {
        for (int py = 0; py < 32; ++py) {
            for (int px = 0; px < 32; ++px) {
                float cov = 0.0f;
                for (int sy = 0; sy < 4; ++sy) {
                    for (int sx = 0; sx < 4; ++sx) {
                        float fx = ((float)px + ((float)sx + 0.5f) * 0.25f) - 16.0f;
                        float fy = ((float)py + ((float)sy + 0.5f) * 0.25f) - 16.0f;
                        float d = eval_icon_sdf(k, fx, fy);
                        if (d < 0.0f) cov += 1.0f;
                        else if (d < 0.85f) cov += (1.0f - d / 0.85f);
                    }
                }
                int a = (int)(cov * (255.0f / 16.0f) + 0.5f);
                if (a > 255) a = 255;
                g->icon_masks[k][py * 32 + px] = (uint8_t)a;
            }
        }
    }
    g->icons_ready = true;
}

static void draw_node_glyph_dib(LadGuiState* g, uint32_t* pixels, int bw, int bh, RECT clip, RECT b, LadNodeKind kind, COLORREF col) {
    init_sdf_icons(g);
    int k = (kind == LAD_NODE_INPUT) ? 0
          : (kind == LAD_NODE_LOOPBACK) ? 1
          : (kind == LAD_NODE_ASIO_TO_HOST) ? 2
          : (kind == LAD_NODE_ASIO_FROM_HOST) ? 3 : 4;
    int cx0 = clip.left < 0 ? 0 : clip.left;
    int cy0 = clip.top < 0 ? 0 : clip.top;
    int cx1 = clip.right > bw ? bw : clip.right;
    int cy1 = clip.bottom > bh ? bh : clip.bottom;
    uint32_t cr = GetRValue(col), cg = GetGValue(col), cb = GetBValue(col);
    int dx0 = (b.left + b.right) / 2 - 16;
    int dy0 = (b.top + b.bottom) / 2 - 16;
    for (int py = 0; py < 32; ++py) {
        int oy = dy0 + py;
        if (oy < cy0 || oy >= cy1) continue;
        for (int px = 0; px < 32; ++px) {
            int ox = dx0 + px;
            if (ox < cx0 || ox >= cx1) continue;
            uint32_t a = g->icon_masks[k][py * 32 + px];
            if (a == 0) continue;
            if (a >= 255) {
                pixels[oy * bw + ox] = (cr << 16) | (cg << 8) | cb;
            } else {
                uint32_t bg = pixels[oy * bw + ox];
                uint32_t br = (bg >> 16) & 0xFF, bg_c = (bg >> 8) & 0xFF, bb = bg & 0xFF;
                uint32_t inv = 255 - a;
                uint32_t rr = (cr * a + br * inv) / 255;
                uint32_t rg = (cg * a + bg_c * inv) / 255;
                uint32_t rb = (cb * a + bb * inv) / 255;
                pixels[oy * bw + ox] = (rr << 16) | (rg << 8) | rb;
            }
        }
    }
}

static void draw_info_icon(HDC hdc, int cx, int cy, bool hov) {
    RECT cr = { cx - 7, cy - 7, cx + 8, cy + 8 };
    fill_round(hdc, cr, hov ? COL_MAGENTA : COL_CONTROL, 8);
    HPEN pen = CreatePen(PS_SOLID, 1, hov ? COL_TEXT : COL_MUTED);
    HGDIOBJ op = SelectObject(hdc, pen);
    SetPixel(hdc, cx, cy - 3, hov ? COL_TEXT : COL_MUTED);
    SetPixel(hdc, cx, cy - 2, hov ? COL_TEXT : COL_MUTED);
    MoveToEx(hdc, cx, cy, NULL);
    LineTo(hdc, cx, cy + 5);
    SelectObject(hdc, op);
    DeleteObject(pen);
}

static void check_info_tip(LadGuiState* g, HDC hdc, int cx, int cy, POINT mpt, const char* tip) {
    RECT r = { cx - 9, cy - 9, cx + 10, cy + 10 };
    bool hov = PtInRect(&r, mpt);
    draw_info_icon(hdc, cx, cy, hov);
    if (hov) {
        g->tooltip_txt = tip;
        g->tooltip_x = cx;
        g->tooltip_y = cy;
    }
}

static void draw_slider_with_ticks(HDC hdc, RECT r, float val, float lo, float hi, bool bipolar, bool show_ticks) {
    int mid_y = (r.top + r.bottom) / 2;
    RECT tr = { r.left, mid_y - 3, r.right, mid_y + 3 };
    fill_round(hdc, tr, COL_STAGE, 4);

    float span = hi - lo;
    if (show_ticks && span >= 4.0f && r.right - r.left > 80) {
        int imin = (int)roundf(lo), imax = (int)roundf(hi);
        int ispan = imax - imin;
        if (ispan > 0) {
            int step = (ispan <= 12) ? 1 : (ispan <= 24 ? 3 : (ispan <= 48 ? 6 : 12));
            HPEN tp = CreatePen(PS_SOLID, 1, RGB(58, 58, 70));
            HGDIOBJ op = SelectObject(hdc, tp);
            for (int st = imin; st <= imax; ++st) {
                if (!(st == imin || st == imax || st == 0 || ((st - imin) % step == 0))) continue;
                float tn = (float)(st - imin) / (float)ispan;
                int tx = tr.left + (int)(tn * (float)(tr.right - tr.left) + 0.5f);
                bool maj = (st == imin || st == 0 || st == imax);
                MoveToEx(hdc, tx, mid_y - (maj ? 8 : 5), NULL);
                LineTo(hdc, tx, mid_y + (maj ? 8 : 5));
            }
            SelectObject(hdc, op);
            DeleteObject(tp);
        }
    }

    float norm = (span > 1e-6f) ? ((val - lo) / span) : 0.0f;
    if (norm < 0.0f) norm = 0.0f;
    if (norm > 1.0f) norm = 1.0f;
    int kx = tr.left + (int)(norm * (float)(tr.right - tr.left) + 0.5f);
    RECT fill = tr;
    if (bipolar && lo < 0.0f && hi > 0.0f) {
        int zx = tr.left + (int)(((0.0f - lo) / span) * (float)(tr.right - tr.left) + 0.5f);
        fill.left  = (kx < zx) ? kx : zx;
        fill.right = (kx < zx) ? zx : kx;
    } else {
        fill.right = kx;
    }
    if (fill.right > fill.left) fill_rect_solid(hdc, fill, COL_MAGENTA_HI);
    RECT knob = { kx - 3, r.top + 2, kx + 3, r.bottom - 2 };
    fill_round(hdc, knob, COL_TEXT, 3);
}

static bool node_has_in_pins(LadNodeKind k) {
    return (k == LAD_NODE_ASIO_TO_HOST || k == LAD_NODE_OUTPUT);
}

static bool node_has_out_pins(LadNodeKind k) {
    return (k == LAD_NODE_INPUT || k == LAD_NODE_LOOPBACK || k == LAD_NODE_ASIO_FROM_HOST);
}

static int count_sb_instances(const LadSharedState* st, const LadDeviceList* devs, LadNodeKind kind, int32_t dev_idx) {
    int cnt = 0;
    for (int n = 0; n < LAD_MAP_MAX_NODES; ++n) {
        const LadMapNode* nd = &st->nodes[n];
        if (!nd->used || nd->kind != kind) continue;
        if (kind == LAD_NODE_ASIO_TO_HOST || kind == LAD_NODE_ASIO_FROM_HOST) {
            if (nd->asio_pair == dev_idx) cnt++;
        } else if (kind == LAD_NODE_INPUT && dev_idx >= 0 && (uint32_t)dev_idx < devs->num_inputs) {
            if (wcscmp(nd->dev_id, devs->inputs[dev_idx].id) == 0) cnt++;
        } else if (kind == LAD_NODE_LOOPBACK) {
            if (dev_idx == 0 && wcscmp(nd->dev_id, L"SYSTEM_LOOPBACK") == 0) cnt++;
            else if (dev_idx > 0 && (uint32_t)(dev_idx - 1) < devs->num_outputs &&
                     wcscmp(nd->dev_id, devs->outputs[dev_idx - 1].id) == 0) cnt++;
        } else if (kind == LAD_NODE_OUTPUT && dev_idx >= 0 && (uint32_t)dev_idx < devs->num_outputs) {
            if (wcscmp(nd->dev_id, devs->outputs[dev_idx].id) == 0) cnt++;
        }
    }
    return cnt;
}

static float pt_seg_dist2(int px, int py, int x0, int y0, int x1, int y1) {
    float dx = (float)(x1 - x0), dy = (float)(y1 - y0);
    float l2 = dx * dx + dy * dy;
    if (l2 <= 0.0f) {
        float ex = (float)(px - x0), ey = (float)(py - y0);
        return ex * ex + ey * ey;
    }
    float t = ((float)(px - x0) * dx + (float)(py - y0) * dy) / l2;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    float cx = (float)x0 + t * dx - (float)px;
    float cy = (float)y0 + t * dy - (float)py;
    return cx * cx + cy * cy;
}

static int hit_wire_at(const LadGuiState* g, int px, int py) {
    float best = 49.0f; /* 7 px radius */
    int best_w = -1;
    for (int w = 0; w < LAD_MAP_MAX_WIRES; ++w) {
        const LadMapWire* wr = &g->shmem->wires[w];
        if (!wr->used) continue;
        RECT sr = g->r_out_pin[wr->src_node][wr->src_pin & 1];
        RECT dr = g->r_in_pin[wr->dst_node][wr->dst_pin & 1];
        if (sr.right == 0 || dr.right == 0) continue;
        int x0 = (sr.left + sr.right) / 2, y0 = (sr.top + sr.bottom) / 2;
        int x1 = (dr.left + dr.right) / 2, y1 = (dr.top + dr.bottom) / 2;
        int my = (y0 + y1) / 2;
        float d = pt_seg_dist2(px, py, x0, y0, x0, my);
        if (d < best) { best = d; best_w = w; }
        d = pt_seg_dist2(px, py, x0, my, x1, my);
        if (d < best) { best = d; best_w = w; }
        d = pt_seg_dist2(px, py, x1, my, x1, y1);
        if (d < best) { best = d; best_w = w; }
    }
    return best_w;
}

static void add_node_to_map(LadGuiState* g, LadNodeKind kind, int32_t dev_idx, float wx, float wy) {
    LadSharedState* st = g->shmem;
    int slot = -1;
    for (int i = 0; i < LAD_MAP_MAX_NODES; ++i) {
        if (!st->nodes[i].used) { slot = i; break; }
    }
    if (slot < 0) return;

    LadMapNode* nd = &st->nodes[slot];
    memset(nd, 0, sizeof(*nd));
    nd->used     = true;
    nd->kind     = kind;
    nd->x        = wx;
    nd->y        = wy;
    nd->volume   = 1.0f;
    nd->vol_lo   = 0.0f;
    nd->vol_hi   = 2.0f;
    nd->pitch_lo = -48.0f;
    nd->pitch_hi = 48.0f;
    nd->dry_wet  = 1.0f;

    if (kind == LAD_NODE_INPUT && dev_idx >= 0 && (uint32_t)dev_idx < g->devs.num_inputs) {
        snprintf(nd->name, sizeof(nd->name), "%s", g->devs.inputs[dev_idx].name);
        wcsncpy(nd->dev_id, g->devs.inputs[dev_idx].id, 255);
    } else if (kind == LAD_NODE_LOOPBACK) {
        if (dev_idx == 0) {
            snprintf(nd->name, sizeof(nd->name), "System Loopback");
            wcsncpy(nd->dev_id, L"SYSTEM_LOOPBACK", 255);
        } else if (dev_idx > 0 && (uint32_t)(dev_idx - 1) < g->devs.num_outputs) {
            snprintf(nd->name, sizeof(nd->name), "LB: %s", g->devs.outputs[dev_idx - 1].name);
            wcsncpy(nd->dev_id, g->devs.outputs[dev_idx - 1].id, 255);
        }
    } else if (kind == LAD_NODE_OUTPUT && dev_idx >= 0 && (uint32_t)dev_idx < g->devs.num_outputs) {
        snprintf(nd->name, sizeof(nd->name), "%s", g->devs.outputs[dev_idx].name);
        wcsncpy(nd->dev_id, g->devs.outputs[dev_idx].id, 255);
    } else if (kind == LAD_NODE_ASIO_TO_HOST) {
        nd->asio_pair = dev_idx;
        snprintf(nd->name, sizeof(nd->name), "To App (ASIO %d-%d)", dev_idx * 2 + 1, dev_idx * 2 + 2);
    } else if (kind == LAD_NODE_ASIO_FROM_HOST) {
        nd->asio_pair = dev_idx;
        snprintf(nd->name, sizeof(nd->name), "From App (ASIO %d-%d)", dev_idx * 2 + 1, dev_idx * 2 + 2);
    }

    g->sel_node = slot;
    st->io_restart_req = true;
    st->seq++;
    lad_config_save(st);
}

static void remove_node_from_map(LadGuiState* g, int idx) {
    if (idx < 0 || idx >= LAD_MAP_MAX_NODES) return;
    LadSharedState* st = g->shmem;
    st->nodes[idx].used = false;
    for (int w = 0; w < LAD_MAP_MAX_WIRES; ++w) {
        if (st->wires[w].used && (st->wires[w].src_node == idx || st->wires[w].dst_node == idx)) {
            st->wires[w].used = false;
        }
    }
    if (g->sel_node == idx) g->sel_node = -1;
    g->sel_nodes[idx] = false;
    st->io_restart_req = true;
    st->seq++;
    lad_config_save(st);
}

static void unplug_all_wires_on_node(LadGuiState* g, int idx) {
    LadSharedState* st = g->shmem;
    bool changed = false;
    for (int w = 0; w < LAD_MAP_MAX_WIRES; ++w) {
        if (st->wires[w].used && (st->wires[w].src_node == idx || st->wires[w].dst_node == idx)) {
            st->wires[w].used = false;
            changed = true;
        }
    }
    if (changed) { st->seq++; lad_config_save(st); }
}

static void add_wire(LadGuiState* g, int src_n, int src_p, int dst_n, int dst_p) {
    if (src_n == dst_n || src_n < 0 || dst_n < 0) return;
    LadSharedState* st = g->shmem;
    if (!node_has_out_pins(st->nodes[src_n].kind) || !node_has_in_pins(st->nodes[dst_n].kind)) return;
    for (int w = 0; w < LAD_MAP_MAX_WIRES; ++w) {
        if (st->wires[w].used && st->wires[w].src_node == src_n && st->wires[w].src_pin == src_p &&
            st->wires[w].dst_node == dst_n && st->wires[w].dst_pin == dst_p) {
            return;
        }
    }
    for (int w = 0; w < LAD_MAP_MAX_WIRES; ++w) {
        if (!st->wires[w].used) {
            st->wires[w] = (LadMapWire){ true, src_n, src_p, dst_n, dst_p, false };
            st->seq++;
            lad_config_save(st);
            return;
        }
    }
}

static void remove_wires_at_pin(LadGuiState* g, int node_idx, bool is_in, int pin) {
    LadSharedState* st = g->shmem;
    bool changed = false;
    for (int w = 0; w < LAD_MAP_MAX_WIRES; ++w) {
        if (!st->wires[w].used) continue;
        if (is_in && st->wires[w].dst_node == node_idx && st->wires[w].dst_pin == pin) {
            st->wires[w].used = false;
            changed = true;
        } else if (!is_in && st->wires[w].src_node == node_idx && st->wires[w].src_pin == pin) {
            st->wires[w].used = false;
            changed = true;
        }
    }
    if (changed) { st->seq++; lad_config_save(st); }
}

static int count_sel_nodes(const LadGuiState* g) {
    int c = 0;
    for (int i = 0; i < LAD_MAP_MAX_NODES; ++i) {
        if (g->shmem->nodes[i].used && g->sel_nodes[i]) c++;
    }
    return c;
}

static int count_sel_wires(const LadGuiState* g) {
    int c = 0;
    for (int w = 0; w < LAD_MAP_MAX_WIRES; ++w) {
        if (g->shmem->wires[w].used && g->sel_wires[w]) c++;
    }
    return c;
}

static bool rect_intersects(RECT a, RECT b) {
    return a.left < b.right && a.right > b.left && a.top < b.bottom && a.bottom > b.top;
}

static bool seg_hits_rect(int x0, int y0, int x1, int y1, RECT r) {
    int lx = (x0 < x1) ? x0 : x1, rx = (x0 > x1) ? x0 : x1;
    int ty = (y0 < y1) ? y0 : y1, by = (y0 > y1) ? y0 : y1;
    return lx <= r.right && rx >= r.left && ty <= r.bottom && by >= r.top;
}

static bool ortho_wire_hits_rect(int x0, int y0, int x1, int y1, RECT r) {
    int my = (y0 + y1) / 2;
    return seg_hits_rect(x0, y0, x0, my, r) ||
           seg_hits_rect(x0, my, x1, my, r) ||
           seg_hits_rect(x1, my, x1, y1, r);
}

static bool has_stale_lad_shmem(void) {
    static const wchar_t* kLegacyNames[] = {
        L"Local\\RigbyLadSharedMem_v2",
        L"Local\\RigbyLadSharedMem_v3",
        L"Local\\RigbyLadSharedMem_v4",
        L"Local\\RigbyLadSharedMem_beta_v4"
    };
    for (int i = 0; i < (int)(sizeof(kLegacyNames) / sizeof(kLegacyNames[0])); ++i) {
        if (wcscmp(kLegacyNames[i], LAD_SHMEM_NAME) == 0) continue;
        HANDLE h = OpenFileMappingW(FILE_MAP_READ, FALSE, kLegacyNames[i]);
        if (h) {
            CloseHandle(h);
            return true;
        }
    }
    return false;
}

static void sync_standalone_engine(LadGuiState* g, bool force_restart) {
    if (!g || !g->is_standalone) return;
    bool stale = has_stale_lad_shmem();
    if (g->shmem->asio_active > 0 || stale) {
        if (g->mon_eng) {
            lad_wasapi_stop(g->mon_eng);
            g->mon_eng = NULL;
        }
        g->shmem->mon_active = 0;
        if (stale && g->shmem->asio_active <= 0) {
            snprintf(g->toast, sizeof(g->toast), "Old LAD driver active in Guitar Rig/DAW - restart that app!");
            g->toast_until = GetTickCount() + 2500;
        }
        return;
    }
    if (force_restart && g->mon_eng) {
        lad_wasapi_stop(g->mon_eng);
        g->mon_eng = NULL;
        g->shmem->mon_active = 0;
    }
    if (!g->mon_eng) {
        g->mon_eng = lad_wasapi_start(g->shmem, NULL, NULL, 0, g->shmem->sample_rate);
        g->shmem->mon_active = g->mon_eng ? 1 : 0;
    }
}

static void draw_tb_icon_dib(uint32_t* dib, int W, int H, int dx, int dy) {
    for (int sy = 0; sy < LAD_TB_ICON_SIZE; ++sy) {
        int py = dy + sy;
        if (py < 0 || py >= H) continue;
        for (int sx = 0; sx < LAD_TB_ICON_SIZE; ++sx) {
            int px = dx + sx;
            if (px < 0 || px >= W) continue;
            uint32_t s = kLadTbIconBGRA[sy * LAD_TB_ICON_SIZE + sx];
            uint32_t sa = (s >> 24) & 0xFFu;
            if (sa == 0) continue;
            if (sa == 255) {
                dib[py * W + px] = s & 0x00FFFFFFu;
            } else {
                uint32_t d = dib[py * W + px];
                uint32_t ia = 255u - sa;
                uint32_t sr = (s >> 16) & 0xFFu, sg = (s >> 8) & 0xFFu, sb = s & 0xFFu;
                uint32_t dr = (d >> 16) & 0xFFu, dg = (d >> 8) & 0xFFu, db = d & 0xFFu;
                uint32_t rr = (sr * sa + dr * ia) / 255u;
                uint32_t rg = (sg * sa + dg * ia) / 255u;
                uint32_t rb = (sb * sa + db * ia) / 255u;
                dib[py * W + px] = (rr << 16) | (rg << 8) | rb;
            }
        }
    }
}

static void paint_gui(HWND hwnd, LadGuiState* g) {
    PAINTSTRUCT ps;
    HDC hdc_win = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    int W = rc.right, H = rc.bottom;

    HDC hdc = CreateCompatibleDC(hdc_win);
    BITMAPINFO bmi;
    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = W;
    bmi.bmiHeader.biHeight      = -H; /* Top-down DIB */
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    uint32_t* dib_pixels = NULL;
    HBITMAP bmp = CreateDIBSection(hdc_win, &bmi, DIB_RGB_COLORS, (void**)&dib_pixels, NULL, 0);
    if (!bmp || !dib_pixels) {
        DeleteDC(hdc);
        EndPaint(hwnd, &ps);
        return;
    }
    HGDIOBJ obmp = SelectObject(hdc, bmp);

    fill_rect_solid(hdc, rc, COL_STAGE);

    LadSharedState* st = g->shmem;
    POINT mpt = { g->mouse_x, g->mouse_y };
    g->tooltip_txt = NULL;

    /* 0) Compact Borderless Titlebar */
    RECT tb = { 0, 0, W, TITLEBAR_H };
    fill_rect_solid(hdc, tb, COL_CARD);

    GdiFlush();
    draw_tb_icon_dib(dib_pixels, W, H, 10, 4);
    draw_txt(hdc, (RECT){ 36, 0, 480, TITLEBAR_H }, "Light Audio Driver", COL_TEXT_SOFT, g->f_tb, DT_LEFT | DT_VCENTER);

    g->r_tb_min   = (RECT){ W - 108, 0, W - 72, TITLEBAR_H };
    g->r_tb_max   = (RECT){ W - 72,  0, W - 36, TITLEBAR_H };
    g->r_tb_close = (RECT){ W - 36,  0, W,      TITLEBAR_H };
    if (PtInRect(&g->r_tb_min, mpt))   fill_rect_solid(hdc, g->r_tb_min,   COL_HOVER);
    if (PtInRect(&g->r_tb_max, mpt))   fill_rect_solid(hdc, g->r_tb_max,   COL_HOVER);
    if (PtInRect(&g->r_tb_close, mpt)) fill_rect_solid(hdc, g->r_tb_close, COL_RED);
    draw_tb_glyph(hdc, g->r_tb_min,   0, COL_TEXT_SOFT);
    draw_tb_glyph(hdc, g->r_tb_max,   1, COL_TEXT_SOFT);
    draw_tb_glyph(hdc, g->r_tb_close, 2, COL_TEXT);

    /* 1) Borderless Transport / Status Strip */
    int ty = TITLEBAR_H;
    RECT hdr = { 0, ty, W, ty + TOP_H };
    fill_rect_solid(hdc, hdr, COL_TRANSPORT);

    static const uint32_t kBufs[4] = { 64, 128, 256, 512 };
    static const char* kBufLbl[4]  = { "64", "128", "256", "512" };
    draw_txt(hdc, (RECT){ 14, ty + 6, 94, ty + 36 }, "ASIO Buffer", COL_MUTED, g->f_xs, DT_LEFT | DT_VCENTER);
    for (int i = 0; i < 4; ++i) {
        g->r_hdr_bufs[i] = (RECT){ 98 + i * 46, ty + 8, 98 + i * 46 + 42, ty + 34 };
        bool act = (st->buffer_samples == kBufs[i]);
        bool hov = PtInRect(&g->r_hdr_bufs[i], mpt);
        fill_round(hdc, g->r_hdr_bufs[i], act ? COL_MAGENTA : (hov ? COL_HOVER : COL_CONTROL), 5);
        draw_txt(hdc, g->r_hdr_bufs[i], kBufLbl[i], act ? COL_TEXT : COL_TEXT_SOFT, g->f_xs, DT_CENTER | DT_VCENTER);
    }
    check_info_tip(g, hdc, 292, ty + 21, mpt, "Buffer size in samples: lower = less latency, higher = more stability.");

    uint32_t sr = (st->actual_sr > 0) ? st->actual_sr : st->sample_rate;
    uint32_t bs = (st->actual_buf > 0) ? st->actual_buf : st->buffer_samples;
    char sinfo[96];
    snprintf(sinfo, sizeof(sinfo), "%u Hz   |   %.2f ms   |   Pitch Latency: 0.00 ms",
             sr, sr > 0 ? ((float)bs * 1000.0f / (float)sr) : 2.67f);
    draw_txt(hdc, (RECT){ 308, ty + 6, W - 340, ty + 36 }, sinfo, COL_MUTED, g->f_xs, DT_LEFT | DT_VCENTER);

    bool asio_on = (st->asio_active > 0);
    if (asio_on) {
        RECT badge = { W - 310, ty + 8, W - 204, ty + 34 };
        fill_round(hdc, badge, RGB(20, 56, 38), 5);
        draw_txt(hdc, badge, "ASIO ACTIVE", COL_GREEN, g->f_xs, DT_CENTER | DT_VCENTER);
    }

    bool reg = g->is_reg;
    bool reg_hov = PtInRect(&g->r_hdr_reg, mpt);
    g->r_hdr_reg = (RECT){ W - 190, ty + 8, W - 38, ty + 34 };
    fill_round(hdc, g->r_hdr_reg,
               reg ? (reg_hov ? COL_RED : RGB(22, 50, 36)) : (reg_hov ? COL_MAGENTA_HI : COL_MAGENTA), 5);
    draw_txt(hdc, g->r_hdr_reg,
             reg ? (reg_hov ? "Unregister ASIO" : "ASIO Registered") : "Register ASIO",
             reg && !reg_hov ? COL_GREEN : COL_TEXT, g->f_xs, DT_CENTER | DT_VCENTER);
    check_info_tip(g, hdc, W - 24, ty + 21, mpt, "Registers or unregisters Light Audio Driver for 32-bit & 64-bit ASIO apps (Admin).");

    /* 2) Left I/O Sidebar with Click-Toggle Categories */
    int body_y = ty + TOP_H;
    RECT sb = { 0, body_y, SB_W, H };
    fill_rect_solid(hdc, sb, COL_CARD);
    draw_txt(hdc, (RECT){ 14, body_y + 10, SB_W - 102, body_y + 30 }, "I/O & ASIO BUS", COL_TEXT_SOFT, g->f_bold, DT_LEFT | DT_VCENTER);
    g->r_sb_refresh = (RECT){ SB_W - 96, body_y + 9, SB_W - 32, body_y + 31 };
    fill_round(hdc, g->r_sb_refresh, PtInRect(&g->r_sb_refresh, mpt) ? COL_HOVER : COL_CONTROL, 4);
    draw_txt(hdc, g->r_sb_refresh, "Refresh", COL_TEXT_SOFT, g->f_xs, DT_CENTER | DT_VCENTER);
    check_info_tip(g, hdc, SB_W - 18, body_y + 20, mpt, "Click a category to expand/collapse; drag devices to the Map. Refresh rescans Windows I/O.");

    g->sb_cnt = 0;
    int sy = body_y + 38 - g->sb_scroll;
    HRGN sb_rgn = CreateRectRgn(sb.left, body_y + 34, sb.right, sb.bottom);
    SelectClipRgn(hdc, sb_rgn);

    struct { const char* hdr; uint32_t cnt; } secs[4] = {
        { "INPUTS",         g->devs.num_inputs },
        { "LOOPBACKS",      1u + g->devs.num_outputs },
        { "ASIO APP BUS",   4u },
        { "OUTPUTS",        g->devs.num_outputs }
    };

    for (int s = 0; s < 4; ++s) {
        bool open = g->sb_sec_open[s];
        RECT hrect = { 10, sy, SB_W - 10, sy + 28 };
        g->r_sb_sec_hdr[s] = hrect;
        bool hhov = PtInRect(&hrect, mpt);
        fill_round(hdc, hrect, hhov ? COL_HOVER : COL_CONTROL, 5);
        char hbuf[48];
        snprintf(hbuf, sizeof(hbuf), "%s  %s (%u)", open ? "v" : ">", secs[s].hdr, (unsigned)secs[s].cnt);
        draw_txt(hdc, (RECT){ 18, sy, SB_W - 16, sy + 28 }, hbuf, open ? COL_TEXT : COL_TEXT_SOFT, g->f_xs, DT_LEFT | DT_VCENTER);
        sy += 32;

        if (open) {
            for (uint32_t i = 0; i < secs[s].cnt && g->sb_cnt < 96; ++i) {
                SbEntry* e = &g->sb_items[g->sb_cnt];
                if (s == 0) {
                    e->kind = LAD_NODE_INPUT; e->dev_idx = (int32_t)i;
                    snprintf(e->label, sizeof(e->label), "%s", g->devs.inputs[i].name);
                } else if (s == 1) {
                    e->kind = LAD_NODE_LOOPBACK; e->dev_idx = (int32_t)i;
                    if (i == 0) {
                        snprintf(e->label, sizeof(e->label), "System Loopback (Exclude App)");
                    } else {
                        char tmp[sizeof(e->label)];
                        snprintf(tmp, sizeof(tmp), "LB: %s", g->devs.outputs[i - 1].name);
                        memcpy(e->label, tmp, sizeof(e->label));
                    }
                } else if (s == 2) {
                    if (i < 2) {
                        e->kind = LAD_NODE_ASIO_TO_HOST; e->dev_idx = (int32_t)i;
                        snprintf(e->label, sizeof(e->label), "To App (ASIO %d-%d)", (int)i * 2 + 1, (int)i * 2 + 2);
                    } else {
                        e->kind = LAD_NODE_ASIO_FROM_HOST; e->dev_idx = (int32_t)(i - 2);
                        snprintf(e->label, sizeof(e->label), "From App (ASIO %d-%d)", (int)(i - 2) * 2 + 1, (int)(i - 2) * 2 + 2);
                    }
                } else {
                    e->kind = LAD_NODE_OUTPUT; e->dev_idx = (int32_t)i;
                    snprintf(e->label, sizeof(e->label), "%s", g->devs.outputs[i].name);
                }
                e->rect = (RECT){ 14, sy, SB_W - 10, sy + 26 };
                bool hov = PtInRect(&e->rect, mpt);
                int inst_cnt = count_sb_instances(st, &g->devs, e->kind, e->dev_idx);
                fill_round(hdc, e->rect, hov ? COL_HOVER : COL_TRANSPORT, 4);
                draw_txt(hdc, (RECT){ 22, sy, SB_W - (inst_cnt > 0 ? 38 : 16), sy + 26 }, e->label,
                         inst_cnt > 0 ? COL_TEXT : COL_MUTED, g->f_reg, DT_LEFT | DT_VCENTER);
                if (inst_cnt > 0) {
                    char cbuf[12];
                    snprintf(cbuf, sizeof(cbuf), "%d", inst_cnt);
                    RECT cr = { SB_W - 34, sy + 4, SB_W - 14, sy + 22 };
                    fill_round(hdc, cr, COL_MAGENTA, 4);
                    draw_txt(hdc, cr, cbuf, COL_TEXT, g->f_xs, DT_CENTER | DT_VCENTER);
                }
                g->sb_cnt++;
                sy += 28;
            }
            sy += 6;
        }
    }
    SelectClipRgn(hdc, NULL);
    DeleteObject(sb_rgn);

    /* 3) Central Free-Wiring Map with Dot Grid */
    int map_x = SB_W;
    int map_w = W - map_x;
    int map_h = H - body_y - INSP_H;
    g->r_map_vp = (RECT){ map_x, body_y, map_x + map_w, body_y + map_h };
    fill_rect_solid(hdc, g->r_map_vp, COL_STAGE);

    HRGN map_rgn = CreateRectRgn(g->r_map_vp.left, g->r_map_vp.top, g->r_map_vp.right, g->r_map_vp.bottom);
    SelectClipRgn(hdc, map_rgn);

    float z = (g->zoom > 0.2f) ? g->zoom : 1.0f;

    /* Dot Grid */
    int step = (int)(26.0f * z);
    if (step < 10) step = 10;
    int ox = g->r_map_vp.left + ((int)(g->pan_x * z) % step);
    int oy = g->r_map_vp.top  + ((int)(g->pan_y * z) % step);
    if (ox < g->r_map_vp.left) ox += step;
    if (oy < g->r_map_vp.top)  oy += step;
    for (int gy = oy; gy < g->r_map_vp.bottom; gy += step) {
        for (int gx = ox; gx < g->r_map_vp.right; gx += step) {
            SetPixel(hdc, gx, gy, RGB(48, 48, 58));
        }
    }

    /* Compute node screen rects */
    for (int n = 0; n < LAD_MAP_MAX_NODES; ++n) {
        const LadMapNode* nd = &st->nodes[n];
        if (!nd->used) { g->r_node_box[n] = (RECT){0,0,0,0}; continue; }
        int nw = (int)(68.0f * z + 0.5f);
        int nh = (int)(68.0f * z + 0.5f);
        int sx = g->r_map_vp.left + (int)((nd->x + g->pan_x) * z + 0.5f);
        int sy_n = g->r_map_vp.top + (int)((nd->y + g->pan_y) * z + 0.5f);
        g->r_node_box[n] = (RECT){ sx, sy_n, sx + nw, sy_n + nh };

        for (int p = 0; p < 2; ++p) {
            int px = sx + (p == 0 ? nw / 3 : (nw * 2) / 3);
            g->r_in_pin[n][p]  = node_has_in_pins(nd->kind)  ? (RECT){ px - 6, sy_n - 6, px + 6, sy_n + 6 } : (RECT){0,0,0,0};
            g->r_out_pin[n][p] = node_has_out_pins(nd->kind) ? (RECT){ px - 6, sy_n + nh - 6, px + 6, sy_n + nh + 6 } : (RECT){0,0,0,0};
        }
    }

    /* Draw orthogonal wires (subtle dim by default, bright on hover) */
    SetBkMode(hdc, TRANSPARENT);
    for (int w = 0; w < LAD_MAP_MAX_WIRES; ++w) {
        const LadMapWire* wr = &st->wires[w];
        if (!wr->used) continue;
        RECT sr = g->r_out_pin[wr->src_node][wr->src_pin & 1];
        RECT dr = g->r_in_pin[wr->dst_node][wr->dst_pin & 1];
        if (sr.right == 0 || dr.right == 0) continue;
        bool hov = (w == g->hov_wire) || g->sel_wires[w];
        COLORREF wcol = wr->muted ? (hov ? COL_RED : RGB(126, 52, 62)) : (hov ? COL_MAGENTA_HI : COL_WIRE_DIM);
        int wsty = wr->muted ? PS_DOT : (hov ? PS_SOLID : PS_DASH);
        HPEN wp = CreatePen(wsty, hov ? 2 : 1, wcol);
        HGDIOBJ op = SelectObject(hdc, wp);
        int x0 = (sr.left + sr.right) / 2, y0 = (sr.top + sr.bottom) / 2;
        int x1 = (dr.left + dr.right) / 2, y1 = (dr.top + dr.bottom) / 2;
        int my = (y0 + y1) / 2;
        MoveToEx(hdc, x0, y0, NULL);
        LineTo(hdc, x0, my);
        LineTo(hdc, x1, my);
        LineTo(hdc, x1, y1);
        SelectObject(hdc, op);
        DeleteObject(wp);
        if (wr->muted) {
            int mx_w = (x0 + x1) / 2;
            RECT mr = { mx_w - 18, my - 8, mx_w + 18, my + 8 };
            fill_round(hdc, mr, hov ? COL_RED : RGB(88, 28, 36), 4);
            draw_txt(hdc, mr, "MUTE", COL_TEXT, g->f_xs, DT_CENTER | DT_VCENTER);
        }
    }
    if (g->wiring) {
        HPEN wp = CreatePen(PS_SOLID, 2, COL_MAGENTA_HI);
        HGDIOBJ op = SelectObject(hdc, wp);
        RECT sr = g->wire_from_in ? g->r_in_pin[g->wire_src_node][g->wire_src_pin] : g->r_out_pin[g->wire_src_node][g->wire_src_pin];
        MoveToEx(hdc, (sr.left + sr.right) / 2, (sr.top + sr.bottom) / 2, NULL);
        LineTo(hdc, g->mouse_x, g->mouse_y);
        SelectObject(hdc, op);
        DeleteObject(wp);
    }

    /* Draw nodes (pure chromatic contrast, clean centered vector icons, no text inside card) */
    for (int n = 0; n < LAD_MAP_MAX_NODES; ++n) {
        const LadMapNode* nd = &st->nodes[n];
        if (!nd->used) continue;
        RECT b = g->r_node_box[n];
        bool sel = (g->sel_node == n) || g->sel_nodes[n];
        COLORREF tag_col = nd->muted ? COL_MUTED
                         : (nd->kind == LAD_NODE_INPUT) ? COL_GREEN
                         : (nd->kind == LAD_NODE_LOOPBACK) ? COL_CYAN
                         : (nd->kind == LAD_NODE_OUTPUT) ? COL_AMBER : COL_MAGENTA_HI;
        fill_round(hdc, b, sel ? COL_NODE_SEL : COL_NODE, 12);
        GdiFlush();
        draw_node_glyph_dib(g, dib_pixels, W, H, g->r_map_vp, b, nd->kind, tag_col);
        if (nd->muted) {
            RECT mr = { b.left + 10, b.bottom - 18, b.right - 10, b.bottom - 4 };
            fill_round(hdc, mr, COL_RED, 4);
            draw_txt(hdc, mr, "MUTE", COL_TEXT, g->f_xs, DT_CENTER | DT_VCENTER);
        } else if ((nd->kind == LAD_NODE_INPUT || nd->kind == LAD_NODE_LOOPBACK) && nd->normalize_on) {
            RECT nr = { b.left + 10, b.bottom - 18, b.right - 10, b.bottom - 4 };
            fill_round(hdc, nr, COL_MAGENTA, 4);
            draw_txt(hdc, nr, "NORM", COL_TEXT, g->f_xs, DT_CENTER | DT_VCENTER);
        }

        draw_txt(hdc, (RECT){ b.left - 34, b.bottom + 4, b.right + 34, b.bottom + 22 }, nd->name,
                 sel ? COL_TEXT : COL_MUTED, g->f_xs, DT_CENTER | DT_VCENTER);

        for (int p = 0; p < 2; ++p) {
            if (g->r_in_pin[n][p].right > 0) {
                RECT pr = { g->r_in_pin[n][p].left + 2, g->r_in_pin[n][p].top + 2, g->r_in_pin[n][p].right - 2, g->r_in_pin[n][p].bottom - 2 };
                fill_round(hdc, pr, COL_MAGENTA_HI, 6);
            }
            if (g->r_out_pin[n][p].right > 0) {
                RECT pr = { g->r_out_pin[n][p].left + 2, g->r_out_pin[n][p].top + 2, g->r_out_pin[n][p].right - 2, g->r_out_pin[n][p].bottom - 2 };
                fill_round(hdc, pr, COL_MAGENTA_HI, 6);
            }
        }
    }

    /* Marquee box selection overlay */
    if (g->marquee) {
        int mx0 = (g->marq_x0 < g->marq_x1) ? g->marq_x0 : g->marq_x1;
        int my0 = (g->marq_y0 < g->marq_y1) ? g->marq_y0 : g->marq_y1;
        int mx1 = (g->marq_x0 > g->marq_x1) ? g->marq_x0 : g->marq_x1;
        int my1 = (g->marq_y0 > g->marq_y1) ? g->marq_y0 : g->marq_y1;
        HPEN mp = CreatePen(PS_SOLID, 1, COL_MAGENTA_HI);
        HGDIOBJ op = SelectObject(hdc, mp);
        HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Rectangle(hdc, mx0, my0, mx1, my1);
        SelectObject(hdc, ob);
        SelectObject(hdc, op);
        DeleteObject(mp);
    }

    /* Ghost preview while dragging from left sidebar onto the Map */
    if (g->sb_drag_idx >= 0 && g->sb_drag_idx < g->sb_cnt) {
        RECT gb = { g->mouse_x - 34, g->mouse_y - 34, g->mouse_x + 34, g->mouse_y + 34 };
        fill_round(hdc, gb, COL_NODE_SEL, 12);
        GdiFlush();
        draw_node_glyph_dib(g, dib_pixels, W, H, rc, gb, g->sb_items[g->sb_drag_idx].kind, COL_MAGENTA_HI);
        draw_txt(hdc, (RECT){ gb.left - 34, gb.bottom + 4, gb.right + 34, gb.bottom + 22 },
                 g->sb_items[g->sb_drag_idx].label, COL_TEXT, g->f_xs, DT_CENTER | DT_VCENTER);
    }

    /* Node / Wire Context Menu */
    if (g->ctx_mode > 0) {
        int nsel = count_sel_nodes(g);
        int wsel = count_sel_wires(g);
        int cnt = (g->ctx_mode == 1) ? 3 : 2;
        int cw = 198, ch = cnt * 28 + 8;
        int cx = g->ctx_x, cy = g->ctx_y;
        if (cx + cw > g->r_map_vp.right - 6)  cx = g->r_map_vp.right - cw - 6;
        if (cy + ch > g->r_map_vp.bottom - 6) cy = g->r_map_vp.bottom - ch - 6;
        g->r_ctx_rect = (RECT){ cx, cy, cx + cw, cy + ch };
        fill_round(hdc, g->r_ctx_rect, COL_CONTROL, 6);
        bool ctx_muted = (g->ctx_mode == 1 && g->ctx_idx >= 0 && g->ctx_idx < LAD_MAP_MAX_NODES && st->nodes[g->ctx_idx].muted);
        bool w_muted   = (g->ctx_mode == 2 && g->ctx_idx >= 0 && g->ctx_idx < LAD_MAP_MAX_WIRES && st->wires[g->ctx_idx].muted);
        char lbl0[48], lbl1[48], lbl2[48];
        if (g->ctx_mode == 1) {
            if (nsel > 1) {
                snprintf(lbl0, sizeof(lbl0), "Mute / Unmute (%d)", nsel);
                snprintf(lbl1, sizeof(lbl1), "Unplug Nodes (%d)", nsel);
                snprintf(lbl2, sizeof(lbl2), "Remove Nodes (%d)", nsel);
            } else {
                snprintf(lbl0, sizeof(lbl0), "%s", ctx_muted ? "Unmute" : "Mute");
                snprintf(lbl1, sizeof(lbl1), "Unplug Wires");
                snprintf(lbl2, sizeof(lbl2), "Remove Node");
            }
        } else {
            if (wsel > 1) {
                snprintf(lbl0, sizeof(lbl0), "Mute / Unmute (%d)", wsel);
                snprintf(lbl1, sizeof(lbl1), "Unplug Wires (%d)", wsel);
            } else {
                snprintf(lbl0, sizeof(lbl0), "%s", w_muted ? "Unmute Wire" : "Mute Wire");
                snprintf(lbl1, sizeof(lbl1), "Unplug Wire");
            }
            lbl2[0] = '\0';
        }
        const char* items[3] = { lbl0, lbl1, lbl2 };
        for (int i = 0; i < cnt; ++i) {
            RECT ir = { cx + 4, cy + 4 + i * 28, cx + cw - 4, cy + 4 + (i + 1) * 28 };
            bool ihov = PtInRect(&ir, mpt);
            bool is_danger = (g->ctx_mode == 1 && i == 2) || (g->ctx_mode == 2 && i == 1);
            if (ihov) fill_round(hdc, ir, is_danger ? COL_RED : COL_MAGENTA, 4);
            draw_txt(hdc, (RECT){ ir.left + 10, ir.top, ir.right - 10, ir.bottom }, items[i], COL_TEXT, g->f_reg, DT_LEFT | DT_VCENTER);
        }
    } else {
        g->r_ctx_rect = (RECT){0,0,0,0};
    }

    draw_txt(hdc, (RECT){ g->r_map_vp.left + 12, g->r_map_vp.bottom - 22, g->r_map_vp.right - 12, g->r_map_vp.bottom - 4 },
             "Wheel: Zoom  |  Mid-Drag: Pan  |  Right-Click Node/Wire: Menu (Mute/Unplug)  |  M: Mute Selected",
             COL_MUTED, g->f_xs, DT_RIGHT | DT_VCENTER);

    SelectClipRgn(hdc, NULL);
    DeleteObject(map_rgn);

    /* 4) Bottom Node Inspector */
    RECT insp = { map_x, g->r_map_vp.bottom, W, H };
    fill_rect_solid(hdc, insp, COL_CARD);

    memset(&g->r_insp_del, 0, (size_t)((const char*)(&g->r_insp_mix_sl + 1) - (const char*)&g->r_insp_del));
    if (g->sel_node >= 0 && g->sel_node < LAD_MAP_MAX_NODES && st->nodes[g->sel_node].used) {
        LadMapNode* nd = &st->nodes[g->sel_node];
        int ix = insp.left + 16, iy = insp.top + 12;
        bool is_in_node = (nd->kind == LAD_NODE_INPUT || nd->kind == LAD_NODE_LOOPBACK);
        int title_r = is_in_node ? (insp.right - 610) : (ix + 340);
        if (title_r > ix + 340) title_r = ix + 340;
        if (title_r < ix + 90)  title_r = ix + 90;
        draw_txt(hdc, (RECT){ ix, iy, title_r, iy + 24 }, nd->name, COL_TEXT, g->f_bold, DT_LEFT | DT_VCENTER);

        g->r_insp_del = (RECT){ insp.right - 98, iy, insp.right - 16, iy + 24 };
        fill_round(hdc, g->r_insp_del, PtInRect(&g->r_insp_del, mpt) ? COL_RED : RGB(68, 22, 28), 5);
        draw_txt(hdc, g->r_insp_del, "Remove", COL_TEXT, g->f_xs, DT_CENTER | DT_VCENTER);

        g->r_insp_mute = (RECT){ insp.right - 178, iy, insp.right - 106, iy + 24 };
        fill_round(hdc, g->r_insp_mute, nd->muted ? COL_RED : (PtInRect(&g->r_insp_mute, mpt) ? COL_HOVER : COL_CONTROL), 5);
        draw_txt(hdc, g->r_insp_mute, nd->muted ? "Muted" : "Mute", COL_TEXT, g->f_xs, DT_CENTER | DT_VCENTER);

        if (nd->kind == LAD_NODE_INPUT || nd->kind == LAD_NODE_LOOPBACK || nd->kind == LAD_NODE_OUTPUT) {
            g->r_insp_excl = (RECT){ insp.right - 350, iy, insp.right - 204, iy + 24 };
            fill_round(hdc, g->r_insp_excl, nd->exclusive ? COL_MAGENTA : (PtInRect(&g->r_insp_excl, mpt) ? COL_HOVER : COL_CONTROL), 5);
            draw_txt(hdc, g->r_insp_excl, nd->exclusive ? "WASAPI: Exclusive" : "WASAPI: Shared", COL_TEXT, g->f_xs, DT_CENTER | DT_VCENTER);
            check_info_tip(g, hdc, insp.right - 190, iy + 12, mpt, "Shared lets other Windows apps play audio; Exclusive gives lowest hardware latency.");
        }

        if (nd->kind == LAD_NODE_INPUT || nd->kind == LAD_NODE_LOOPBACK) {
            g->r_insp_norm = (RECT){ insp.right - 600, iy, insp.right - 484, iy + 24 };
            fill_round(hdc, g->r_insp_norm, nd->normalize_on ? COL_MAGENTA : (PtInRect(&g->r_insp_norm, mpt) ? COL_HOVER : COL_CONTROL), 5);
            draw_txt(hdc, g->r_insp_norm, nd->normalize_on ? "Normalize: ON" : "Normalize: OFF", COL_TEXT, g->f_xs, DT_CENTER | DT_VCENTER);
            check_info_tip(g, hdc, insp.right - 470, iy + 12, mpt, "Zero-latency input level normalization (~ -3 dBFS nominal) with noise-floor guard.");

            g->r_insp_tuner = (RECT){ insp.right - 456, iy, insp.right - 360, iy + 24 };
            fill_round(hdc, g->r_insp_tuner, nd->tuner_on ? COL_MAGENTA : (PtInRect(&g->r_insp_tuner, mpt) ? COL_HOVER : COL_CONTROL), 5);
            draw_txt(hdc, g->r_insp_tuner, nd->tuner_on ? "Tuner: ON" : "Tuner: OFF", COL_TEXT, g->f_xs, DT_CENTER | DT_VCENTER);
        }

        /* Row 1: Volume slider with editable Lo/Hi/Value */
        int ry1 = iy + 34;
        draw_txt(hdc, (RECT){ ix, ry1, ix + 64, ry1 + 24 }, "Volume", COL_MUTED, g->f_xs, DT_LEFT | DT_VCENTER);
        char vlo[40], vhi[40], vval[40];
        if (g->edit_mode == 5) snprintf(vlo, sizeof(vlo), "%s_", g->edit_buf); else snprintf(vlo, sizeof(vlo), "%g", nd->vol_lo);
        if (g->edit_mode == 6) snprintf(vhi, sizeof(vhi), "%s_", g->edit_buf); else snprintf(vhi, sizeof(vhi), "%g", nd->vol_hi);
        if (g->edit_mode == 4) snprintf(vval, sizeof(vval), "%s_", g->edit_buf); else snprintf(vval, sizeof(vval), "%.2f x", nd->volume);

        g->r_insp_vol_lo = (RECT){ ix + 66, ry1 + 2, ix + 110, ry1 + 22 };
        g->r_insp_vol_sl = (RECT){ ix + 118, ry1, ix + 294, ry1 + 24 };
        g->r_insp_vol_hi = (RECT){ ix + 302, ry1 + 2, ix + 346, ry1 + 22 };
        g->r_insp_vol_val= (RECT){ ix + 354, ry1 + 1, ix + 422, ry1 + 23 };

        fill_round(hdc, g->r_insp_vol_lo,  g->edit_mode == 5 ? COL_NODE_SEL : COL_CONTROL, 4);
        draw_txt(hdc, g->r_insp_vol_lo, vlo, COL_TEXT_SOFT, g->f_xs, DT_CENTER | DT_VCENTER);
        draw_slider_with_ticks(hdc, g->r_insp_vol_sl, nd->volume, nd->vol_lo, nd->vol_hi, false, false);
        fill_round(hdc, g->r_insp_vol_hi,  g->edit_mode == 6 ? COL_NODE_SEL : COL_CONTROL, 4);
        draw_txt(hdc, g->r_insp_vol_hi, vhi, COL_TEXT_SOFT, g->f_xs, DT_CENTER | DT_VCENTER);
        fill_round(hdc, g->r_insp_vol_val, g->edit_mode == 4 ? COL_NODE_SEL : COL_CONTROL, 4);
        draw_txt(hdc, g->r_insp_vol_val, vval, COL_TEXT, g->f_xs, DT_CENTER | DT_VCENTER);

        if (nd->kind == LAD_NODE_INPUT || nd->kind == LAD_NODE_LOOPBACK) {
            RECT tr = { ix + 434, ry1, insp.right - 16, ry1 + 24 };
            fill_round(hdc, tr, COL_STAGE, 5);
            if (nd->tuner_on && st->tuner_midi >= 0) {
                static const char* kNotes[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
                int note = ((st->tuner_midi % 12) + 12) % 12;
                int oct  = (st->tuner_midi / 12) - 1;
                char tstr[48];
                snprintf(tstr, sizeof(tstr), "%s%d  %+d c  (%.1f Hz)", kNotes[note], oct, (int)roundf(st->tuner_cents), st->tuner_hz);
                draw_txt(hdc, tr, tstr, fabsf(st->tuner_cents) <= 5.0f ? COL_GREEN : COL_TEXT, g->f_bold, DT_CENTER | DT_VCENTER);
            } else {
                draw_txt(hdc, tr, nd->tuner_on ? "Tuner: Listening..." : "Tuner: OFF", COL_MUTED, g->f_xs, DT_CENTER | DT_VCENTER);
            }

            /* Row 2: Pitch Toggle + Pitch Slider with Editable Limits, Ticks, Snap (S) & Manual Value */
            int ry2 = ry1 + 38;
            g->r_insp_pitch_on = (RECT){ ix, ry2, ix + 104, ry2 + 24 };
            fill_round(hdc, g->r_insp_pitch_on, nd->pitch_enabled ? COL_MAGENTA : COL_CONTROL, 5);
            draw_txt(hdc, g->r_insp_pitch_on, nd->pitch_enabled ? "PITCH: ON" : "PITCH: OFF", COL_TEXT, g->f_xs, DT_CENTER | DT_VCENTER);
            check_info_tip(g, hdc, ix + 115, ry2 + 12, mpt, "Zero-latency polyphonic pitch shifter (0 samples algorithmic delay).");

            char plo[40], phi[40], pval[40];
            if (g->edit_mode == 2) snprintf(plo, sizeof(plo), "%s_", g->edit_buf); else snprintf(plo, sizeof(plo), "%g", nd->pitch_lo);
            if (g->edit_mode == 3) snprintf(phi, sizeof(phi), "%s_", g->edit_buf); else snprintf(phi, sizeof(phi), "%g", nd->pitch_hi);
            if (g->edit_mode == 1) snprintf(pval, sizeof(pval), "%s_", g->edit_buf); else snprintf(pval, sizeof(pval), "%+.2f st", nd->pitch_st);

            g->r_insp_pitch_lo  = (RECT){ ix + 128, ry2 + 2, ix + 174, ry2 + 22 };
            g->r_insp_pitch_sl  = (RECT){ ix + 182, ry2,     insp.right - 234, ry2 + 24 };
            g->r_insp_pitch_hi  = (RECT){ insp.right - 226, ry2 + 2, insp.right - 180, ry2 + 22 };
            g->r_insp_snap      = (RECT){ insp.right - 172, ry2 + 2, insp.right - 144, ry2 + 22 };
            g->r_insp_pitch_val = (RECT){ insp.right - 116, ry2 + 1, insp.right - 16,  ry2 + 23 };

            fill_round(hdc, g->r_insp_pitch_lo,  g->edit_mode == 2 ? COL_NODE_SEL : COL_CONTROL, 4);
            draw_txt(hdc, g->r_insp_pitch_lo, plo, COL_TEXT_SOFT, g->f_xs, DT_CENTER | DT_VCENTER);
            draw_slider_with_ticks(hdc, g->r_insp_pitch_sl, nd->pitch_st, nd->pitch_lo, nd->pitch_hi, true, true);
            fill_round(hdc, g->r_insp_pitch_hi,  g->edit_mode == 3 ? COL_NODE_SEL : COL_CONTROL, 4);
            draw_txt(hdc, g->r_insp_pitch_hi, phi, COL_TEXT_SOFT, g->f_xs, DT_CENTER | DT_VCENTER);
            fill_round(hdc, g->r_insp_snap, nd->pitch_snap ? COL_MAGENTA : COL_CONTROL, 4);
            draw_txt(hdc, g->r_insp_snap, "S", COL_TEXT, g->f_xs, DT_CENTER | DT_VCENTER);
            check_info_tip(g, hdc, insp.right - 130, ry2 + 12, mpt, "Snap slider to integer semitones (turn OFF for fine tuning like -0.40 st).");
            fill_round(hdc, g->r_insp_pitch_val, g->edit_mode == 1 ? COL_NODE_SEL : COL_CONTROL, 4);
            draw_txt(hdc, g->r_insp_pitch_val, pval, COL_TEXT, g->f_xs, DT_CENTER | DT_VCENTER);

            /* Row 3: Pitch Dry/Wet Mix + Hint */
            int ry3 = ry2 + 36;
            char mbuf[36];
            snprintf(mbuf, sizeof(mbuf), "Pitch Dry/Wet: %d%%", (int)(nd->dry_wet * 100.0f + 0.5f));
            draw_txt(hdc, (RECT){ ix, ry3, ix + 132, ry3 + 22 }, mbuf, COL_MUTED, g->f_xs, DT_LEFT | DT_VCENTER);
            g->r_insp_mix_sl = (RECT){ ix + 136, ry3, ix + 360, ry3 + 22 };
            draw_slider_with_ticks(hdc, g->r_insp_mix_sl, nd->dry_wet, 0.0f, 1.0f, false, false);
            draw_txt(hdc, (RECT){ ix + 374, ry3, insp.right - 16, ry3 + 22 },
                     "Click value or Min/Max box to type exact values (e.g. -0.40)",
                     COL_MUTED, g->f_xs, DT_LEFT | DT_VCENTER);
        }
    } else {
        draw_txt(hdc, insp, "Select any Input, Loopback, ASIO Bus, or Output node on the Map to configure Volume, WASAPI, and Pitch.",
                 COL_MUTED, g->f_reg, DT_CENTER | DT_VCENTER);
    }

    /* Footer Telemetry Strip */
    char fstr[160];
    if (g->toast[0] && GetTickCount() < g->toast_until) {
        snprintf(fstr, sizeof(fstr), "%s", g->toast);
    } else {
        snprintf(fstr, sizeof(fstr), "In Peak: %.0f%%   |   Out Peak: %.0f%%",
                 st->in_peak * 100.0f, st->out_peak * 100.0f);
    }
    draw_txt(hdc, (RECT){ map_x + 16, H - 26, W - 16, H - 8 }, fstr, COL_MUTED, g->f_xs, DT_LEFT | DT_VCENTER);

    /* Floating Info Tooltip */
    if (g->tooltip_txt) {
        int tw = (int)strlen(g->tooltip_txt) * 7 + 22;
        if (tw > 460) tw = 460;
        int th = 28;
        int tx = g->tooltip_x - tw / 2;
        int ty_t = g->tooltip_y + 16;
        if (tx < 8) tx = 8;
        if (tx + tw > W - 8) tx = W - tw - 8;
        if (ty_t + th > H - 8) ty_t = g->tooltip_y - th - 12;
        RECT tip_r = { tx, ty_t, tx + tw, ty_t + th };
        fill_round(hdc, tip_r, COL_HOVER, 6);
        draw_txt(hdc, (RECT){ tx + 10, ty_t, tx + tw - 10, ty_t + th }, g->tooltip_txt, COL_TEXT, g->f_xs, DT_CENTER | DT_VCENTER);
    }

    BitBlt(hdc_win, 0, 0, W, H, hdc, 0, 0, SRCCOPY);
    SelectObject(hdc, obmp);
    DeleteObject(bmp);
    DeleteDC(hdc);
    EndPaint(hwnd, &ps);
}

static void apply_insp_slider(LadGuiState* g, int x) {
    if (g->sel_node < 0 || g->sel_node >= LAD_MAP_MAX_NODES) return;
    LadMapNode* nd = &g->shmem->nodes[g->sel_node];
    if (!nd->used) return;
    RECT r = {0};
    float lo = 0.0f, hi = 1.0f;
    if (g->drag_sl == 1)      { r = g->r_insp_pitch_sl; lo = nd->pitch_lo; hi = nd->pitch_hi; }
    else if (g->drag_sl == 2) { r = g->r_insp_mix_sl;   lo = 0.0f;         hi = 1.0f; }
    else if (g->drag_sl == 3) { r = g->r_insp_vol_sl;   lo = nd->vol_lo;   hi = nd->vol_hi; }
    else return;
    if (r.right <= r.left) return;
    float norm = (float)(x - r.left) / (float)(r.right - r.left);
    if (norm < 0.0f) norm = 0.0f;
    if (norm > 1.0f) norm = 1.0f;
    float val = lo + norm * (hi - lo);
    if (g->drag_sl == 1) {
        if (nd->pitch_snap) {
            float nr = roundf(val);
            if (fabsf(val - nr) < 0.40f) val = nr;
        }
        nd->pitch_st = val;
    } else if (g->drag_sl == 2) {
        nd->dry_wet = val;
    } else if (g->drag_sl == 3) {
        nd->volume = val;
    }
    g->shmem->seq++;
}

static void commit_text_edit(LadGuiState* g) {
    if (g->edit_mode == 0 || g->sel_node < 0 || g->sel_node >= LAD_MAP_MAX_NODES) {
        g->edit_mode = 0;
        return;
    }
    /* If user left the box empty or didn't type a valid number, preserve existing value */
    if (g->edit_buf[0] == '\0') {
        g->edit_mode = 0;
        return;
    }
    char* endp = NULL;
    float v = strtof(g->edit_buf, &endp);
    if (endp == g->edit_buf || !isfinite(v)) {
        g->edit_mode = 0;
        return;
    }

    LadMapNode* nd = &g->shmem->nodes[g->sel_node];
    if (g->edit_mode == 1) {
        nd->pitch_st = v;
        if (v < nd->pitch_lo) nd->pitch_lo = v;
        if (v > nd->pitch_hi) nd->pitch_hi = v;
    } else if (g->edit_mode == 2) {
        if (v < nd->pitch_hi - 0.01f) nd->pitch_lo = v;
    } else if (g->edit_mode == 3) {
        if (v > nd->pitch_lo + 0.01f) nd->pitch_hi = v;
    } else if (g->edit_mode == 4) {
        nd->volume = v;
        if (v < nd->vol_lo) nd->vol_lo = v;
        if (v > nd->vol_hi) nd->vol_hi = v;
    } else if (g->edit_mode == 5) {
        if (v < nd->vol_hi - 0.01f) nd->vol_lo = v;
    } else if (g->edit_mode == 6) {
        if (v > nd->vol_lo + 0.01f) nd->vol_hi = v;
    }
    g->shmem->seq++;
    lad_config_save(g->shmem);
    g->edit_mode = 0;
}

static LRESULT CALLBACK lad_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    LadGuiState* g = (LadGuiState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCTW* cs = (CREATESTRUCTW*)lp;
            g = (LadGuiState*)cs->lpCreateParams;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)g);
            g->zoom = 1.0f;
            g->sel_node = 0;
            g->hov_wire = -1;
            g->sb_sec_open[0] = true;
            g->sb_sec_open[2] = true;
            g->drag_node = -1;
            g->sb_drag_idx = -1;
            g->f_tb   = CreateFontW(14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            g->f_bold = CreateFontW(15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            g->f_reg  = CreateFontW(14, 0, 0, 0, FW_NORMAL,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            g->f_xs   = CreateFontW(13, 0, 0, 0, FW_NORMAL,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            lad_wasapi_enum_devices(&g->devs);
            g->is_reg = lad_asio_is_registered();
            sync_standalone_engine(g, false);
            SetTimer(hwnd, 1, 33, NULL);
            return 0;
        }
        case WM_NCHITTEST: {
            if (!IsZoomed(hwnd)) {
                RECT wr;
                GetWindowRect(hwnd, &wr);
                int px = (int)(short)LOWORD(lp), py = (int)(short)HIWORD(lp);
                const int bw = 6;
                bool L = px < wr.left + bw, R = px >= wr.right - bw;
                bool T = py < wr.top + bw,  B = py >= wr.bottom - bw;
                if (T && L) return HTTOPLEFT;
                if (T && R) return HTTOPRIGHT;
                if (B && L) return HTBOTTOMLEFT;
                if (B && R) return HTBOTTOMRIGHT;
                if (L) return HTLEFT;
                if (R) return HTRIGHT;
                if (T) return HTTOP;
                if (B) return HTBOTTOM;
            }
            return HTCLIENT;
        }
        case WM_GETMINMAXINFO: {
            MINMAXINFO* mmi = (MINMAXINFO*)lp;
            HMONITOR hmon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi;
            memset(&mi, 0, sizeof(mi));
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(hmon, &mi)) {
                mmi->ptMaxPosition.x = mi.rcWork.left - mi.rcMonitor.left;
                mmi->ptMaxPosition.y = mi.rcWork.top  - mi.rcMonitor.top;
                mmi->ptMaxSize.x     = mi.rcWork.right  - mi.rcWork.left;
                mmi->ptMaxSize.y     = mi.rcWork.bottom - mi.rcWork.top;
            }
            return 0;
        }
        case WM_DEVICECHANGE: {
            if (g) {
                lad_wasapi_enum_devices(&g->devs);
                g->shmem->io_restart_req = true;
                g->shmem->seq++;
                sync_standalone_engine(g, true);
                snprintf(g->toast, sizeof(g->toast), "Audio I/O auto-updated (%u In, %u Out)",
                         g->devs.num_inputs, g->devs.num_outputs);
                g->toast_until = GetTickCount() + 3000;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return TRUE;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            if (g) paint_gui(hwnd, g);
            return 0;
        case WM_TIMER:
            if (g) {
                if ((++g->reg_tick % 15u) == 0u) g->is_reg = lad_asio_is_registered();
                sync_standalone_engine(g, false);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        case WM_APP + 1:
            if (g) {
                sync_standalone_engine(g, false);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        case WM_CHAR:
            if (g && g->edit_mode > 0) {
                wchar_t ch = (wchar_t)wp;
                if (ch == '\r') {
                    commit_text_edit(g);
                } else if (ch == 27) {
                    g->edit_mode = 0;
                } else if (ch == '\b') {
                    size_t n = strlen(g->edit_buf);
                    if (n > 0) g->edit_buf[n - 1] = '\0';
                } else if ((ch >= '0' && ch <= '9') || ch == '.' || ch == '-' || ch == '+') {
                    size_t n = strlen(g->edit_buf);
                    if (n + 1 < sizeof(g->edit_buf)) {
                        g->edit_buf[n] = (char)ch;
                        g->edit_buf[n + 1] = '\0';
                    }
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            break;
        case WM_KEYDOWN:
            if (g && g->edit_mode == 0 && (wp == 'M' || wp == 'm')) {
                bool changed = false;
                for (int w = 0; w < LAD_MAP_MAX_WIRES; ++w) {
                    if (g->shmem->wires[w].used && g->sel_wires[w]) {
                        g->shmem->wires[w].muted = !g->shmem->wires[w].muted;
                        changed = true;
                    }
                }
                if (!changed && g->sel_node >= 0 && g->sel_node < LAD_MAP_MAX_NODES && g->shmem->nodes[g->sel_node].used) {
                    g->shmem->nodes[g->sel_node].muted = !g->shmem->nodes[g->sel_node].muted;
                    changed = true;
                }
                if (changed) {
                    g->shmem->seq++;
                    lad_config_save(g->shmem);
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            } else if (g && g->edit_mode == 0 && wp == VK_DELETE) {
                bool any_node = false, any_wire = false;
                for (int i = 0; i < LAD_MAP_MAX_NODES; ++i) {
                    if (g->shmem->nodes[i].used && (g->sel_nodes[i] || i == g->sel_node)) {
                        remove_node_from_map(g, i);
                        g->sel_nodes[i] = false;
                        any_node = true;
                    }
                }
                for (int w = 0; w < LAD_MAP_MAX_WIRES; ++w) {
                    if (g->shmem->wires[w].used && g->sel_wires[w]) {
                        g->shmem->wires[w].used = false;
                        g->sel_wires[w] = false;
                        any_wire = true;
                    }
                }
                if (any_wire) { g->shmem->seq++; lad_config_save(g->shmem); }
                if (any_node) sync_standalone_engine(g, true);
                if (any_node || any_wire) InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        case WM_MOUSEWHEEL: {
            if (!g) break;
            POINT pt = { (int)(short)LOWORD(lp), (int)(short)HIWORD(lp) };
            ScreenToClient(hwnd, &pt);
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            if (pt.x < SB_W) {
                g->sb_scroll -= (delta > 0) ? 28 : -28;
                if (g->sb_scroll < 0) g->sb_scroll = 0;
                if (g->sb_scroll > 900) g->sb_scroll = 900;
            } else if (PtInRect(&g->r_map_vp, pt)) {
                float oz = g->zoom > 0.1f ? g->zoom : 1.0f;
                float nz = oz * (delta > 0 ? 1.12f : 1.0f / 1.12f);
                if (nz < 0.45f) nz = 0.45f;
                if (nz > 2.00f) nz = 2.00f;
                float vx = (float)(pt.x - g->r_map_vp.left);
                float vy = (float)(pt.y - g->r_map_vp.top);
                float wx = vx / oz - g->pan_x;
                float wy = vy / oz - g->pan_y;
                g->zoom = nz;
                g->pan_x = vx / nz - wx;
                g->pan_y = vy / nz - wy;
            }
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        case WM_MBUTTONDOWN:
            if (g) {
                POINT pt = { (int)(short)LOWORD(lp), (int)(short)HIWORD(lp) };
                if (PtInRect(&g->r_map_vp, pt)) {
                    g->panning = true; g->pan_lx = pt.x; g->pan_ly = pt.y;
                    SetCapture(hwnd);
                }
            }
            return 0;
        case WM_MBUTTONUP:
            if (g && g->panning) { g->panning = false; ReleaseCapture(); }
            return 0;
        case WM_RBUTTONDOWN: {
            if (!g) break;
            POINT pt = { (int)(short)LOWORD(lp), (int)(short)HIWORD(lp) };
            g->ctx_mode = 0;
            for (int n = 0; n < LAD_MAP_MAX_NODES; ++n) {
                if (!g->shmem->nodes[n].used) continue;
                for (int p = 0; p < 2; ++p) {
                    if (PtInRect(&g->r_in_pin[n][p], pt))  { remove_wires_at_pin(g, n, true, p);  InvalidateRect(hwnd, NULL, FALSE); return 0; }
                    if (PtInRect(&g->r_out_pin[n][p], pt)) { remove_wires_at_pin(g, n, false, p); InvalidateRect(hwnd, NULL, FALSE); return 0; }
                }
            }
            for (int n = LAD_MAP_MAX_NODES - 1; n >= 0; --n) {
                if (g->shmem->nodes[n].used && PtInRect(&g->r_node_box[n], pt)) {
                    if (!g->sel_nodes[n]) {
                        memset(g->sel_nodes, 0, sizeof(g->sel_nodes));
                        memset(g->sel_wires, 0, sizeof(g->sel_wires));
                        g->sel_nodes[n] = true;
                    }
                    g->sel_node = n;
                    g->ctx_mode = 1;
                    g->ctx_idx  = n;
                    g->ctx_x    = pt.x;
                    g->ctx_y    = pt.y;
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            }
            int hw = hit_wire_at(g, pt.x, pt.y);
            if (hw >= 0) {
                if (!g->sel_wires[hw]) {
                    memset(g->sel_nodes, 0, sizeof(g->sel_nodes));
                    memset(g->sel_wires, 0, sizeof(g->sel_wires));
                    g->sel_node = -1;
                    g->sel_wires[hw] = true;
                }
                g->ctx_mode = 2;
                g->ctx_idx  = hw;
                g->ctx_x    = pt.x;
                g->ctx_y    = pt.y;
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            if (!g) break;
            POINT pt = { (int)(short)LOWORD(lp), (int)(short)HIWORD(lp) };
            LadSharedState* st = g->shmem;
            if (pt.y < TITLEBAR_H && !PtInRect(&g->r_tb_min, pt) && !PtInRect(&g->r_tb_max, pt) && !PtInRect(&g->r_tb_close, pt)) {
                ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
                return 0;
            }
            if (g->sel_node >= 0 && g->sel_node < LAD_MAP_MAX_NODES && st->nodes[g->sel_node].used) {
                LadMapNode* nd = &st->nodes[g->sel_node];
                if (PtInRect(&g->r_insp_vol_sl, pt)) {
                    nd->volume = 1.0f;
                    if (1.0f < nd->vol_lo) nd->vol_lo = 1.0f;
                    if (1.0f > nd->vol_hi) nd->vol_hi = 1.0f;
                    st->seq++; lad_config_save(st);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&g->r_insp_pitch_sl, pt)) {
                    nd->pitch_st = 0.0f;
                    if (0.0f < nd->pitch_lo) nd->pitch_lo = 0.0f;
                    if (0.0f > nd->pitch_hi) nd->pitch_hi = 0.0f;
                    st->seq++; lad_config_save(st);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&g->r_insp_mix_sl, pt)) {
                    nd->dry_wet = 1.0f;
                    st->seq++; lad_config_save(st);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            }
            for (int i = 0; i < g->sb_cnt; ++i) {
                if (PtInRect(&g->sb_items[i].rect, pt)) {
                    add_node_to_map(g, g->sb_items[i].kind, g->sb_items[i].dev_idx, 180.0f, 120.0f);
                    sync_standalone_engine(g, true);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            if (!g) break;
            POINT pt = { (int)(short)LOWORD(lp), (int)(short)HIWORD(lp) };
            LadSharedState* st = g->shmem;
            if (g->edit_mode > 0) commit_text_edit(g);

            if (g->ctx_mode > 0) {
                if (PtInRect(&g->r_ctx_rect, pt)) {
                    int row = (pt.y - (g->r_ctx_rect.top + 4)) / 28;
                    if (g->ctx_mode == 1) {
                        int nsel = count_sel_nodes(g);
                        if (row == 0 && g->ctx_idx >= 0 && g->ctx_idx < LAD_MAP_MAX_NODES && st->nodes[g->ctx_idx].used) {
                            bool new_m = !st->nodes[g->ctx_idx].muted;
                            if (nsel > 1) {
                                for (int i = 0; i < LAD_MAP_MAX_NODES; ++i) {
                                    if (st->nodes[i].used && g->sel_nodes[i]) st->nodes[i].muted = new_m;
                                }
                            } else {
                                st->nodes[g->ctx_idx].muted = new_m;
                            }
                            st->seq++;
                            lad_config_save(st);
                        } else if (row == 1) {
                            if (nsel > 1) {
                                for (int i = 0; i < LAD_MAP_MAX_NODES; ++i) {
                                    if (st->nodes[i].used && g->sel_nodes[i]) unplug_all_wires_on_node(g, i);
                                }
                            } else {
                                unplug_all_wires_on_node(g, g->ctx_idx);
                            }
                        } else if (row == 2) {
                            if (nsel > 1) {
                                for (int i = 0; i < LAD_MAP_MAX_NODES; ++i) {
                                    if (st->nodes[i].used && g->sel_nodes[i]) remove_node_from_map(g, i);
                                }
                            } else {
                                remove_node_from_map(g, g->ctx_idx);
                            }
                            sync_standalone_engine(g, true);
                        }
                    } else if (g->ctx_mode == 2) {
                        int wsel = count_sel_wires(g);
                        if (row == 0 && g->ctx_idx >= 0 && g->ctx_idx < LAD_MAP_MAX_WIRES && st->wires[g->ctx_idx].used) {
                            bool new_m = !st->wires[g->ctx_idx].muted;
                            if (wsel > 1) {
                                for (int w = 0; w < LAD_MAP_MAX_WIRES; ++w) {
                                    if (st->wires[w].used && g->sel_wires[w]) st->wires[w].muted = new_m;
                                }
                            } else {
                                st->wires[g->ctx_idx].muted = new_m;
                            }
                            st->seq++;
                            lad_config_save(st);
                        } else if (row == 1) {
                            if (wsel > 1) {
                                for (int w = 0; w < LAD_MAP_MAX_WIRES; ++w) {
                                    if (st->wires[w].used && g->sel_wires[w]) {
                                        st->wires[w].used = false;
                                        g->sel_wires[w] = false;
                                    }
                                }
                                st->seq++;
                                lad_config_save(st);
                            } else if (g->ctx_idx >= 0 && g->ctx_idx < LAD_MAP_MAX_WIRES) {
                                st->wires[g->ctx_idx].used = false;
                                g->sel_wires[g->ctx_idx] = false;
                                st->seq++;
                                lad_config_save(st);
                            }
                        }
                    }
                }
                g->ctx_mode = 0;
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (PtInRect(&g->r_tb_min, pt))   { ShowWindow(hwnd, SW_MINIMIZE); return 0; }
            if (PtInRect(&g->r_tb_max, pt))   { ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE); return 0; }
            if (PtInRect(&g->r_tb_close, pt)) { DestroyWindow(hwnd); return 0; }
            if (pt.y < TITLEBAR_H) {
                ReleaseCapture();
                SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                return 0;
            }

            if (PtInRect(&g->r_hdr_reg, pt)) {
                bool want_unreg = g->is_reg;
                wchar_t exe[MAX_PATH] = L"";
                GetModuleFileNameW(NULL, exe, MAX_PATH);
                if (g->is_standalone) {
                    ShellExecuteW(hwnd, L"runas", exe, want_unreg ? L"--unregister" : L"--register", NULL, SW_HIDE);
                    snprintf(g->toast, sizeof(g->toast),
                             want_unreg ? "Requested Administrator privileges to unregister ASIO driver..."
                                        : "Requested Administrator privileges to register ASIO driver...");
                } else {
                    wchar_t dll[MAX_PATH] = L"";
                    HMODULE hm = NULL;
                    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                       (LPCWSTR)lad_wnd_proc, &hm);
                    GetModuleFileNameW(hm, dll, MAX_PATH);
                    if (want_unreg) {
                        if (lad_asio_unregister_dll()) {
                            g->is_reg = false;
                            snprintf(g->toast, sizeof(g->toast), "ASIO Driver unregistered.");
                        } else {
                            ShellExecuteW(hwnd, L"runas", L"regsvr32.exe", L"/u", NULL, SW_HIDE);
                        }
                    } else {
                        if (!lad_asio_register_dll(dll)) ShellExecuteW(hwnd, L"runas", L"regsvr32.exe", dll, NULL, SW_HIDE);
                        else { g->is_reg = true; snprintf(g->toast, sizeof(g->toast), "ASIO Driver registered successfully!"); }
                    }
                }
                g->toast_until = GetTickCount() + 3500;
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            static const uint32_t kBufs[4] = { 64, 128, 256, 512 };
            for (int i = 0; i < 4; ++i) {
                if (PtInRect(&g->r_hdr_bufs[i], pt)) {
                    st->buffer_samples = kBufs[i];
                    st->io_restart_req = true;
                    st->seq++;
                    lad_config_save(st);
                    sync_standalone_engine(g, true);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            }
            if (PtInRect(&g->r_sb_refresh, pt)) {
                lad_wasapi_enum_devices(&g->devs);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            for (int s = 0; s < 4; ++s) {
                if (PtInRect(&g->r_sb_sec_hdr[s], pt)) {
                    g->sb_sec_open[s] = !g->sb_sec_open[s];
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            }
            for (int i = 0; i < g->sb_cnt; ++i) {
                if (PtInRect(&g->sb_items[i].rect, pt)) {
                    g->sb_drag_idx = i;
                    g->mouse_x = pt.x; g->mouse_y = pt.y;
                    SetCapture(hwnd);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            }

            /* Inspector clicks */
            if (g->sel_node >= 0 && g->sel_node < LAD_MAP_MAX_NODES && st->nodes[g->sel_node].used) {
                LadMapNode* nd = &st->nodes[g->sel_node];
                if (PtInRect(&g->r_insp_del, pt))    { remove_node_from_map(g, g->sel_node); sync_standalone_engine(g, true); InvalidateRect(hwnd, NULL, FALSE); return 0; }
                if (PtInRect(&g->r_insp_mute, pt))   { nd->muted = !nd->muted; st->seq++; lad_config_save(st); InvalidateRect(hwnd, NULL, FALSE); return 0; }
                if (PtInRect(&g->r_insp_excl, pt))   { nd->exclusive = !nd->exclusive; st->io_restart_req = true; st->seq++; lad_config_save(st); sync_standalone_engine(g, true); InvalidateRect(hwnd, NULL, FALSE); return 0; }
                if (PtInRect(&g->r_insp_tuner, pt))  { nd->tuner_on = !nd->tuner_on; st->seq++; lad_config_save(st); InvalidateRect(hwnd, NULL, FALSE); return 0; }
                if (PtInRect(&g->r_insp_norm, pt))   { nd->normalize_on = !nd->normalize_on; st->seq++; lad_config_save(st); InvalidateRect(hwnd, NULL, FALSE); return 0; }
                if (PtInRect(&g->r_insp_pitch_on, pt)) { nd->pitch_enabled = !nd->pitch_enabled; st->seq++; lad_config_save(st); InvalidateRect(hwnd, NULL, FALSE); return 0; }
                if (PtInRect(&g->r_insp_snap, pt))     { nd->pitch_snap = !nd->pitch_snap; st->seq++; lad_config_save(st); InvalidateRect(hwnd, NULL, FALSE); return 0; }
                if (PtInRect(&g->r_insp_pitch_val, pt)) { g->edit_mode = 1; g->edit_buf[0] = '\0'; InvalidateRect(hwnd, NULL, FALSE); return 0; }
                if (PtInRect(&g->r_insp_pitch_lo, pt))  { g->edit_mode = 2; g->edit_buf[0] = '\0'; InvalidateRect(hwnd, NULL, FALSE); return 0; }
                if (PtInRect(&g->r_insp_pitch_hi, pt))  { g->edit_mode = 3; g->edit_buf[0] = '\0'; InvalidateRect(hwnd, NULL, FALSE); return 0; }
                if (PtInRect(&g->r_insp_vol_val, pt))   { g->edit_mode = 4; g->edit_buf[0] = '\0'; InvalidateRect(hwnd, NULL, FALSE); return 0; }
                if (PtInRect(&g->r_insp_vol_lo, pt))    { g->edit_mode = 5; g->edit_buf[0] = '\0'; InvalidateRect(hwnd, NULL, FALSE); return 0; }
                if (PtInRect(&g->r_insp_vol_hi, pt))    { g->edit_mode = 6; g->edit_buf[0] = '\0'; InvalidateRect(hwnd, NULL, FALSE); return 0; }
                if (PtInRect(&g->r_insp_pitch_sl, pt))  { g->drag_sl = 1; SetCapture(hwnd); apply_insp_slider(g, pt.x); InvalidateRect(hwnd, NULL, FALSE); return 0; }
                if (PtInRect(&g->r_insp_mix_sl, pt))    { g->drag_sl = 2; SetCapture(hwnd); apply_insp_slider(g, pt.x); InvalidateRect(hwnd, NULL, FALSE); return 0; }
                if (PtInRect(&g->r_insp_vol_sl, pt))    { g->drag_sl = 3; SetCapture(hwnd); apply_insp_slider(g, pt.x); InvalidateRect(hwnd, NULL, FALSE); return 0; }
            }

            /* Map pins & nodes */
            for (int n = 0; n < LAD_MAP_MAX_NODES; ++n) {
                if (!st->nodes[n].used) continue;
                for (int p = 0; p < 2; ++p) {
                    if (PtInRect(&g->r_out_pin[n][p], pt)) {
                        g->wiring = true; g->wire_src_node = n; g->wire_src_pin = p; g->wire_from_in = false;
                        g->mouse_x = pt.x; g->mouse_y = pt.y; SetCapture(hwnd); return 0;
                    }
                    if (PtInRect(&g->r_in_pin[n][p], pt)) {
                        g->wiring = true; g->wire_src_node = n; g->wire_src_pin = p; g->wire_from_in = true;
                        g->mouse_x = pt.x; g->mouse_y = pt.y; SetCapture(hwnd); return 0;
                    }
                }
            }
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            for (int n = LAD_MAP_MAX_NODES - 1; n >= 0; --n) {
                if (st->nodes[n].used && PtInRect(&g->r_node_box[n], pt)) {
                    if (shift) {
                        g->sel_nodes[n] = !g->sel_nodes[n];
                        g->sel_node = g->sel_nodes[n] ? n : -1;
                    } else if (!g->sel_nodes[n]) {
                        memset(g->sel_nodes, 0, sizeof(g->sel_nodes));
                        memset(g->sel_wires, 0, sizeof(g->sel_wires));
                        g->sel_nodes[n] = true;
                        g->sel_node = n;
                    } else {
                        g->sel_node = n;
                    }
                    g->drag_node = n;
                    g->drag_ox = pt.x; g->drag_oy = pt.y;
                    for (int i = 0; i < LAD_MAP_MAX_NODES; ++i) {
                        g->drag_start_x[i] = st->nodes[i].x;
                        g->drag_start_y[i] = st->nodes[i].y;
                    }
                    SetCapture(hwnd);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            }
            int hw = PtInRect(&g->r_map_vp, pt) ? hit_wire_at(g, pt.x, pt.y) : -1;
            if (hw >= 0) {
                if (shift) {
                    g->sel_wires[hw] = !g->sel_wires[hw];
                } else {
                    memset(g->sel_nodes, 0, sizeof(g->sel_nodes));
                    memset(g->sel_wires, 0, sizeof(g->sel_wires));
                    g->sel_node = -1;
                    g->sel_wires[hw] = true;
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (PtInRect(&g->r_map_vp, pt)) {
                if (!shift) {
                    memset(g->sel_nodes, 0, sizeof(g->sel_nodes));
                    memset(g->sel_wires, 0, sizeof(g->sel_wires));
                    g->sel_node = -1;
                }
                g->marquee = true;
                g->marq_x0 = g->marq_x1 = pt.x;
                g->marq_y0 = g->marq_y1 = pt.y;
                SetCapture(hwnd);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (!g) break;
            POINT pt = { (int)(short)LOWORD(lp), (int)(short)HIWORD(lp) };
            g->mouse_x = pt.x; g->mouse_y = pt.y;
            g->hov_wire = PtInRect(&g->r_map_vp, pt) ? hit_wire_at(g, pt.x, pt.y) : -1;
            if (g->sb_drag_idx >= 0) {
                InvalidateRect(hwnd, NULL, FALSE);
            } else if (g->drag_sl > 0) {
                apply_insp_slider(g, pt.x);
                InvalidateRect(hwnd, NULL, FALSE);
            } else if (g->drag_node >= 0) {
                float z = g->zoom > 0.1f ? g->zoom : 1.0f;
                float dx = (float)(pt.x - g->drag_ox) / z;
                float dy = (float)(pt.y - g->drag_oy) / z;
                for (int i = 0; i < LAD_MAP_MAX_NODES; ++i) {
                    if (g->shmem->nodes[i].used && (g->sel_nodes[i] || i == g->drag_node)) {
                        g->shmem->nodes[i].x = g->drag_start_x[i] + dx;
                        g->shmem->nodes[i].y = g->drag_start_y[i] + dy;
                    }
                }
                InvalidateRect(hwnd, NULL, FALSE);
            } else if (g->marquee) {
                g->marq_x1 = pt.x;
                g->marq_y1 = pt.y;
                RECT mr = {
                    (g->marq_x0 < g->marq_x1) ? g->marq_x0 : g->marq_x1,
                    (g->marq_y0 < g->marq_y1) ? g->marq_y0 : g->marq_y1,
                    (g->marq_x0 > g->marq_x1) ? g->marq_x0 : g->marq_x1,
                    (g->marq_y0 > g->marq_y1) ? g->marq_y0 : g->marq_y1
                };
                int last_n = -1;
                for (int n = 0; n < LAD_MAP_MAX_NODES; ++n) {
                    if (!g->shmem->nodes[n].used) { g->sel_nodes[n] = false; continue; }
                    g->sel_nodes[n] = rect_intersects(g->r_node_box[n], mr);
                    if (g->sel_nodes[n]) last_n = n;
                }
                g->sel_node = last_n;
                for (int w = 0; w < LAD_MAP_MAX_WIRES; ++w) {
                    const LadMapWire* wr = &g->shmem->wires[w];
                    if (!wr->used) { g->sel_wires[w] = false; continue; }
                    RECT sr = g->r_out_pin[wr->src_node][wr->src_pin & 1];
                    RECT dr = g->r_in_pin[wr->dst_node][wr->dst_pin & 1];
                    if (sr.right == 0 || dr.right == 0) { g->sel_wires[w] = false; continue; }
                    int x0 = (sr.left + sr.right) / 2, y0 = (sr.top + sr.bottom) / 2;
                    int x1 = (dr.left + dr.right) / 2, y1 = (dr.top + dr.bottom) / 2;
                    g->sel_wires[w] = ortho_wire_hits_rect(x0, y0, x1, y1, mr);
                }
                InvalidateRect(hwnd, NULL, FALSE);
            } else if (g->panning) {
                float z = g->zoom > 0.1f ? g->zoom : 1.0f;
                g->pan_x += (float)(pt.x - g->pan_lx) / z;
                g->pan_y += (float)(pt.y - g->pan_ly) / z;
                g->pan_lx = pt.x; g->pan_ly = pt.y;
                InvalidateRect(hwnd, NULL, FALSE);
            } else if (g->wiring) {
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            if (!g) break;
            POINT pt = { (int)(short)LOWORD(lp), (int)(short)HIWORD(lp) };
            if (g->sb_drag_idx >= 0) {
                int idx = g->sb_drag_idx;
                g->sb_drag_idx = -1;
                ReleaseCapture();
                if (PtInRect(&g->r_map_vp, pt)) {
                    float z = g->zoom > 0.1f ? g->zoom : 1.0f;
                    float wx = (float)(pt.x - g->r_map_vp.left) / z - g->pan_x - 34.0f;
                    float wy = (float)(pt.y - g->r_map_vp.top) / z - g->pan_y - 34.0f;
                    add_node_to_map(g, g->sb_items[idx].kind, g->sb_items[idx].dev_idx, wx, wy);
                    sync_standalone_engine(g, true);
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (g->wiring) {
                g->wiring = false;
                ReleaseCapture();
                for (int n = 0; n < LAD_MAP_MAX_NODES; ++n) {
                    if (!g->shmem->nodes[n].used) continue;
                    for (int p = 0; p < 2; ++p) {
                        if (!g->wire_from_in && PtInRect(&g->r_in_pin[n][p], pt)) {
                            add_wire(g, g->wire_src_node, g->wire_src_pin, n, p);
                        } else if (g->wire_from_in && PtInRect(&g->r_out_pin[n][p], pt)) {
                            add_wire(g, n, p, g->wire_src_node, g->wire_src_pin);
                        }
                    }
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (g->marquee) {
                g->marquee = false; ReleaseCapture(); InvalidateRect(hwnd, NULL, FALSE);
            }
            if (g->drag_sl > 0) {
                g->drag_sl = 0; ReleaseCapture(); lad_config_save(g->shmem);
            }
            if (g->drag_node >= 0) {
                g->drag_node = -1; ReleaseCapture(); lad_config_save(g->shmem);
            }
            return 0;
        }
        case WM_DESTROY:
            if (g) {
                KillTimer(hwnd, 1);
                if (g->mon_eng) lad_wasapi_stop(g->mon_eng);
                if (g->shmem)   g->shmem->mon_active = 0;
                DeleteObject(g->f_tb);
                DeleteObject(g->f_bold);
                DeleteObject(g->f_reg);
                DeleteObject(g->f_xs);
                free(g);
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            }
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

HWND lad_gui_create_window(LadSharedState* shmem, bool is_standalone, HWND parent) {
    static bool reg = false;
    if (!reg) {
        WNDCLASSW wc = {0};
        wc.style         = CS_DBLCLKS;
        wc.lpfnWndProc   = lad_wnd_proc;
        wc.hInstance     = GetModuleHandleW(NULL);
        wc.hIcon         = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(101));
        wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
        wc.lpszClassName = L"RigbyLadGuiClass";
        RegisterClassW(&wc);
        reg = true;
    }
    LadGuiState* g = (LadGuiState*)calloc(1, sizeof(LadGuiState));
    g->shmem = shmem;
    g->is_standalone = is_standalone;
    int sx = (GetSystemMetrics(SM_CXSCREEN) - LAD_W) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - LAD_H) / 2;
    HWND hwnd = CreateWindowExW(0, L"RigbyLadGuiClass", L"Light Audio Driver",
                                WS_POPUP | WS_VISIBLE,
                                sx, sy, LAD_W, LAD_H,
                                parent, NULL, GetModuleHandleW(NULL), g);
    if (hwnd) ShowWindow(hwnd, SW_SHOW);
    return hwnd;
}

typedef struct GuiThreadArgs {
    LadSharedState* shmem;
    HWND            parent;
} GuiThreadArgs;

static DWORD WINAPI gui_thread_proc(LPVOID p) {
    GuiThreadArgs* args = (GuiThreadArgs*)p;
    HWND hw = lad_gui_create_window(args->shmem, false, args->parent);
    free(args);
    if (!hw) return 0;
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}

void lad_gui_open_thread(LadSharedState* shmem, HWND parent) {
    HWND existing = FindWindowW(L"RigbyLadGuiClass", NULL);
    if (existing) {
        ShowWindow(existing, SW_RESTORE);
        SetForegroundWindow(existing);
        return;
    }
    GuiThreadArgs* args = (GuiThreadArgs*)malloc(sizeof(GuiThreadArgs));
    if (!args) return;
    args->shmem = shmem;
    args->parent = parent;
    HANDLE th = CreateThread(NULL, 0, gui_thread_proc, args, 0, NULL);
    if (th) CloseHandle(th);
}
