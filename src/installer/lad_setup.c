#define COBJMACROS
#define CINTERFACE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>
#include <objbase.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "ui/lad_icon_data.h"

#define SETUP_W 540
#define SETUP_H 360
#define TB_H    30

#define COL_BG      RGB(18, 18, 22)
#define COL_CARD    RGB(24, 24, 29)
#define COL_CTRL    RGB(35, 35, 42)
#define COL_HOVER   RGB(48, 48, 58)
#define COL_TEXT    RGB(244, 244, 246)
#define COL_SOFT    RGB(190, 190, 205)
#define COL_MUTED   RGB(130, 130, 145)
#define COL_MAG     RGB(157, 23, 77)
#define COL_MAG_HI  RGB(219, 39, 119)
#define COL_GREEN   RGB(74, 222, 128)
#define COL_RED     RGB(220, 58, 68)

static const GUID kCLSID_ShellLink_Sys = {0x00021401,0x0000,0x0000,{0xC0,0x00,0x00,0x00,0x00,0x00,0x00,0x46}};
static const GUID kIID_IShellLinkW_Sys = {0x000214F9,0x0000,0x0000,{0xC0,0x00,0x00,0x00,0x00,0x00,0x00,0x46}};
static const GUID kIID_IPersistFile_Sys= {0x0000010b,0x0000,0x0000,{0xC0,0x00,0x00,0x00,0x00,0x00,0x00,0x46}};

typedef struct SetupState {
    wchar_t dir[MAX_PATH];
    bool    uninstall_mode;
    bool    is_update;
    bool    mk_desktop;
    bool    reg_asio;
    bool    installed;
    bool    failed;
    wchar_t status[192];

    HFONT   f_title, f_bold, f_reg, f_sm;
    HWND    h_edit;
    int     mx, my;
    RECT    r_close, r_min, r_browse, r_chk_desk, r_chk_asio, r_btn_main, r_btn_sec;
} SetupState;

static void fill_rect_solid(HDC hdc, RECT r, COLORREF c) {
    HBRUSH br = CreateSolidBrush(c);
    FillRect(hdc, &r, br);
    DeleteObject(br);
}

static void fill_round(HDC hdc, RECT r, COLORREF c, int rad) {
    HBRUSH br = CreateSolidBrush(c);
    HPEN   pn = CreatePen(PS_SOLID, 1, c);
    HGDIOBJ ob = SelectObject(hdc, br);
    HGDIOBJ op = SelectObject(hdc, pn);
    RoundRect(hdc, r.left, r.top, r.right, r.bottom, rad, rad);
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
    DeleteObject(br);
    DeleteObject(pn);
}

static void draw_txt_w(HDC hdc, RECT r, const wchar_t* s, COLORREF c, HFONT f, UINT fmt) {
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, c);
    HGDIOBJ of = SelectObject(hdc, f);
    DrawTextW(hdc, s, -1, &r, fmt | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(hdc, of);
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

static bool extract_res_to_file(int res_id, const wchar_t* out_path, bool* out_used_fallback) {
    if (out_used_fallback) *out_used_fallback = false;
    HMODULE hm = GetModuleHandleW(NULL);
    HRSRC hr = FindResourceW(hm, MAKEINTRESOURCEW(res_id), RT_RCDATA);
    if (!hr) return false;
    HGLOBAL hg = LoadResource(hm, hr);
    if (!hg) return false;
    DWORD sz = SizeofResource(hm, hr);
    const void* data = LockResource(hg);
    if (!data || sz == 0) return false;

    HANDLE hf = CreateFileW(out_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) {
        /* If a loaded DLL (e.g. LadAsio64.dll) is held open by a DAW during update,
         * Windows allows renaming the mapped file out of the way and writing the new copy. */
        wchar_t old_path[MAX_PATH];
        swprintf(old_path, MAX_PATH, L"%ls.old", out_path);
        MoveFileExW(old_path, NULL, MOVEFILE_DELAY_UNTIL_REBOOT);
        if (MoveFileExW(out_path, old_path, MOVEFILE_REPLACE_EXISTING)) {
            MoveFileExW(old_path, NULL, MOVEFILE_DELAY_UNTIL_REBOOT);
            hf = CreateFileW(out_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            if (hf != INVALID_HANDLE_VALUE && out_used_fallback) *out_used_fallback = true;
        }
    }
    if (hf == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    BOOL ok = WriteFile(hf, data, sz, &written, NULL);
    CloseHandle(hf);
    return ok && written == sz;
}

static bool reg_asio_arch(const wchar_t* dll_path, REGSAM wow_flag) {
    static const wchar_t* kClsid = L"{7A4E9C21-5B38-4D92-A6F0-81C3E5094B12}";
    wchar_t key_clsid[160], key_inproc[192];
    swprintf(key_clsid, 160, L"SOFTWARE\\Classes\\CLSID\\%ls", kClsid);
    swprintf(key_inproc, 192, L"SOFTWARE\\Classes\\CLSID\\%ls\\InprocServer32", kClsid);

    HKEY hk = NULL;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, key_clsid, 0, NULL, 0, KEY_WRITE | wow_flag, NULL, &hk, NULL) != ERROR_SUCCESS) return false;
    RegSetValueExW(hk, NULL, 0, REG_SZ, (const BYTE*)L"Light Audio Driver", sizeof(L"Light Audio Driver"));
    RegCloseKey(hk);

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, key_inproc, 0, NULL, 0, KEY_WRITE | wow_flag, NULL, &hk, NULL) != ERROR_SUCCESS) return false;
    RegSetValueExW(hk, NULL, 0, REG_SZ, (const BYTE*)dll_path, (DWORD)((wcslen(dll_path) + 1) * sizeof(wchar_t)));
    RegSetValueExW(hk, L"ThreadingModel", 0, REG_SZ, (const BYTE*)L"Apartment", sizeof(L"Apartment"));
    RegCloseKey(hk);

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\ASIO\\Light Audio Driver", 0, NULL, 0, KEY_WRITE | wow_flag, NULL, &hk, NULL) != ERROR_SUCCESS) return false;
    RegSetValueExW(hk, L"CLSID", 0, REG_SZ, (const BYTE*)kClsid, (DWORD)((wcslen(kClsid) + 1) * sizeof(wchar_t)));
    RegSetValueExW(hk, L"Description", 0, REG_SZ, (const BYTE*)L"Light Audio Driver", sizeof(L"Light Audio Driver"));
    RegCloseKey(hk);
    return true;
}

static void unreg_asio_arch(REGSAM wow_flag) {
    static const wchar_t* kClsid = L"{7A4E9C21-5B38-4D92-A6F0-81C3E5094B12}";
    wchar_t key_clsid[160], key_inproc[192];
    swprintf(key_clsid, 160, L"SOFTWARE\\Classes\\CLSID\\%ls", kClsid);
    swprintf(key_inproc, 192, L"SOFTWARE\\Classes\\CLSID\\%ls\\InprocServer32", kClsid);
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\ASIO\\Light Audio Driver", wow_flag, 0);
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, key_inproc, wow_flag, 0);
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, key_clsid, wow_flag, 0);
}

static void register_arp(const wchar_t* dir, const wchar_t* uninst_exe, const wchar_t* lad_exe) {
    HKEY hk = NULL;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\LightAudioDriver",
                        0, NULL, 0, KEY_WRITE | KEY_WOW64_64KEY, NULL, &hk, NULL) != ERROR_SUCCESS) return;
    wchar_t cmd[MAX_PATH + 20];
    swprintf(cmd, MAX_PATH + 20, L"\"%ls\" --uninstall", uninst_exe);
    RegSetValueExW(hk, L"DisplayName",     0, REG_SZ, (const BYTE*)L"Light Audio Driver (LAD)", sizeof(L"Light Audio Driver (LAD)"));
    RegSetValueExW(hk, L"DisplayVersion",  0, REG_SZ, (const BYTE*)L"2.0", sizeof(L"2.0"));
    RegSetValueExW(hk, L"Publisher",       0, REG_SZ, (const BYTE*)L"Light Audio Driver", sizeof(L"Light Audio Driver"));
    RegSetValueExW(hk, L"InstallLocation", 0, REG_SZ, (const BYTE*)dir, (DWORD)((wcslen(dir) + 1) * sizeof(wchar_t)));
    RegSetValueExW(hk, L"DisplayIcon",     0, REG_SZ, (const BYTE*)lad_exe, (DWORD)((wcslen(lad_exe) + 1) * sizeof(wchar_t)));
    RegSetValueExW(hk, L"UninstallString", 0, REG_SZ, (const BYTE*)cmd, (DWORD)((wcslen(cmd) + 1) * sizeof(wchar_t)));
    DWORD one = 1;
    RegSetValueExW(hk, L"NoModify", 0, REG_DWORD, (const BYTE*)&one, sizeof(one));
    RegSetValueExW(hk, L"NoRepair", 0, REG_DWORD, (const BYTE*)&one, sizeof(one));
    RegCloseKey(hk);
}

static void unregister_arp(void) {
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\LightAudioDriver",
                    KEY_WOW64_64KEY, 0);
}

static void create_shortcut(const wchar_t* lnk_path, const wchar_t* target_exe, const wchar_t* work_dir) {
    IShellLinkW* psl = NULL;
    if (SUCCEEDED(CoCreateInstance(&kCLSID_ShellLink_Sys, NULL, CLSCTX_INPROC_SERVER, &kIID_IShellLinkW_Sys, (void**)&psl)) && psl) {
        IShellLinkW_SetPath(psl, target_exe);
        IShellLinkW_SetWorkingDirectory(psl, work_dir);
        IShellLinkW_SetDescription(psl, L"Light Audio Driver");
        IShellLinkW_SetIconLocation(psl, target_exe, 0);
        IPersistFile* ppf = NULL;
        if (SUCCEEDED(IShellLinkW_QueryInterface(psl, &kIID_IPersistFile_Sys, (void**)&ppf)) && ppf) {
            IPersistFile_Save(ppf, lnk_path, TRUE);
            IPersistFile_Release(ppf);
        }
        IShellLinkW_Release(psl);
    }
}

static bool file_exists_w(const wchar_t* p) {
    DWORD a = GetFileAttributesW(p);
    return (a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY));
}

static bool detect_existing_install(wchar_t* out_dir, size_t cap) {
    HKEY hk = NULL;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                      L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\LightAudioDriver",
                      0, KEY_READ | KEY_WOW64_64KEY, &hk) == ERROR_SUCCESS) {
        wchar_t buf[MAX_PATH] = L"";
        DWORD sz = sizeof(buf), tp = 0;
        if (RegQueryValueExW(hk, L"InstallLocation", NULL, &tp, (BYTE*)buf, &sz) == ERROR_SUCCESS &&
            (tp == REG_SZ || tp == REG_EXPAND_SZ) && buf[0]) {
            wchar_t probe[MAX_PATH];
            swprintf(probe, MAX_PATH, L"%ls\\lad.exe", buf);
            if (file_exists_w(probe)) {
                wcsncpy(out_dir, buf, cap - 1);
                out_dir[cap - 1] = L'\0';
                RegCloseKey(hk);
                return true;
            }
        }
        RegCloseKey(hk);
    }
    wchar_t probe[MAX_PATH];
    swprintf(probe, MAX_PATH, L"%ls\\lad.exe", out_dir);
    return file_exists_w(probe);
}

static void do_install(SetupState* s) {
    HWND running = FindWindowW(L"RigbyLadGuiClass", NULL);
    if (running) {
        PostMessageW(running, WM_CLOSE, 0, 0);
        Sleep(300);
    }
    if (s->h_edit) GetWindowTextW(s->h_edit, s->dir, MAX_PATH);
    size_t len = wcslen(s->dir);
    while (len > 3 && (s->dir[len - 1] == L'\\' || s->dir[len - 1] == L'/')) {
        s->dir[--len] = L'\0';
    }
    if (len == 0) {
        s->failed = true;
        swprintf(s->status, 192, L"Please choose a valid installation folder.");
        return;
    }

    int dir_res = SHCreateDirectoryExW(NULL, s->dir, NULL);
    if (dir_res != ERROR_SUCCESS && dir_res != ERROR_ALREADY_EXISTS && dir_res != ERROR_FILE_EXISTS) {
        s->failed = true;
        swprintf(s->status, 192, L"Failed to create folder (error %d).", dir_res);
        return;
    }

    wchar_t exe_p[MAX_PATH], d64_p[MAX_PATH], d32_p[MAX_PATH];
    swprintf(exe_p, MAX_PATH, L"%ls\\lad.exe", s->dir);
    swprintf(d64_p, MAX_PATH, L"%ls\\LadAsio64.dll", s->dir);
    swprintf(d32_p, MAX_PATH, L"%ls\\LadAsio32.dll", s->dir);

    bool d64_locked = false, d32_locked = false;
    if (!extract_res_to_file(201, exe_p, NULL) ||
        !extract_res_to_file(202, d64_p, &d64_locked) ||
        !extract_res_to_file(203, d32_p, &d32_locked)) {
        s->failed = true;
        swprintf(s->status, 192, L"Failed to extract files. Close lad.exe if it is running.");
        return;
    }

    if (s->reg_asio) {
        bool ok64 = reg_asio_arch(d64_p, KEY_WOW64_64KEY);
        bool ok32 = reg_asio_arch(d32_p, KEY_WOW64_32KEY);
        if (!ok64 || !ok32) {
            s->failed = true;
            swprintf(s->status, 192, L"Files copied, but ASIO registration failed.");
            return;
        }
    }

    wchar_t sm_dir[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_COMMON_PROGRAMS, NULL, 0, sm_dir))) {
        wchar_t lnk[MAX_PATH];
        swprintf(lnk, MAX_PATH, L"%ls\\Light Audio Driver.lnk", sm_dir);
        create_shortcut(lnk, exe_p, s->dir);
    }
    if (s->mk_desktop) {
        wchar_t desk[MAX_PATH];
        if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, 0, desk))) {
            wchar_t lnk[MAX_PATH];
            swprintf(lnk, MAX_PATH, L"%ls\\Light Audio Driver.lnk", desk);
            create_shortcut(lnk, exe_p, s->dir);
        }
    }

    wchar_t self_p[MAX_PATH], uninst_p[MAX_PATH];
    GetModuleFileNameW(NULL, self_p, MAX_PATH);
    swprintf(uninst_p, MAX_PATH, L"%ls\\uninstall.exe", s->dir);
    CopyFileW(self_p, uninst_p, FALSE);
    register_arp(s->dir, uninst_p, exe_p);

    s->failed = false;
    s->installed = true;
    if (s->h_edit) EnableWindow(s->h_edit, FALSE);
    if (d64_locked || d32_locked) {
        swprintf(s->status, 192, L"Updated! Restart Guitar Rig / your DAW to load the new driver.");
        MessageBoxW(GetActiveWindow(),
                    L"Light Audio Driver was updated, but an audio application (e.g. Guitar Rig / DAW) still has the previous ASIO driver loaded in memory.\n\nPlease close and reopen that audio application before playing so it loads the new driver cleanly.",
                    L"Light Audio Driver - Restart Audio App",
                    MB_OK | MB_ICONWARNING);
    } else {
        swprintf(s->status, 192, L"Light Audio Driver installed successfully!");
    }
}

static void do_uninstall(SetupState* s) {
    HWND running = FindWindowW(L"RigbyLadGuiClass", NULL);
    if (running) {
        PostMessageW(running, WM_CLOSE, 0, 0);
        Sleep(300);
    }

    unreg_asio_arch(KEY_WOW64_64KEY);
    unreg_asio_arch(KEY_WOW64_32KEY);
    unregister_arp();

    wchar_t sm_dir[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_COMMON_PROGRAMS, NULL, 0, sm_dir))) {
        wchar_t lnk[MAX_PATH];
        swprintf(lnk, MAX_PATH, L"%ls\\Light Audio Driver.lnk", sm_dir);
        DeleteFileW(lnk);
    }
    wchar_t desk[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, 0, desk))) {
        wchar_t lnk[MAX_PATH];
        swprintf(lnk, MAX_PATH, L"%ls\\Light Audio Driver.lnk", desk);
        DeleteFileW(lnk);
    }

    wchar_t exe_p[MAX_PATH], d64_p[MAX_PATH], d32_p[MAX_PATH];
    swprintf(exe_p, MAX_PATH, L"%ls\\lad.exe", s->dir);
    swprintf(d64_p, MAX_PATH, L"%ls\\LadAsio64.dll", s->dir);
    swprintf(d32_p, MAX_PATH, L"%ls\\LadAsio32.dll", s->dir);
    DeleteFileW(exe_p);
    DeleteFileW(d64_p);
    DeleteFileW(d32_p);

    s->failed = false;
    s->installed = true;
    swprintf(s->status, 192, L"Light Audio Driver uninstalled and ASIO unregistered.");
}

static void paint_setup(HWND hwnd, SetupState* s) {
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
    bmi.bmiHeader.biHeight      = -H;
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    uint32_t* dib = NULL;
    HBITMAP bmp = CreateDIBSection(hdc_win, &bmi, DIB_RGB_COLORS, (void**)&dib, NULL, 0);
    if (!bmp || !dib) { DeleteDC(hdc); EndPaint(hwnd, &ps); return; }
    HGDIOBJ ob = SelectObject(hdc, bmp);

    fill_rect_solid(hdc, rc, COL_BG);
    fill_rect_solid(hdc, (RECT){ 0, 0, W, TB_H }, COL_CARD);
    GdiFlush();
    draw_tb_icon_dib(dib, W, H, 10, 5);
    draw_txt_w(hdc, (RECT){ 36, 0, W - 80, TB_H }, s->uninstall_mode ? L"Light Audio Driver Uninstall" : L"Light Audio Driver Setup", COL_SOFT, s->f_sm, DT_LEFT | DT_VCENTER);

    POINT mpt = { s->mx, s->my };
    s->r_min   = (RECT){ W - 72, 0, W - 36, TB_H };
    s->r_close = (RECT){ W - 36, 0, W,      TB_H };
    if (PtInRect(&s->r_min, mpt))   fill_rect_solid(hdc, s->r_min, COL_HOVER);
    if (PtInRect(&s->r_close, mpt)) fill_rect_solid(hdc, s->r_close, COL_RED);
    draw_txt_w(hdc, s->r_min,   L"\x2014", COL_SOFT, s->f_sm, DT_CENTER | DT_VCENTER);
    draw_txt_w(hdc, s->r_close, L"\x2715", COL_TEXT, s->f_sm, DT_CENTER | DT_VCENTER);

    if (s->uninstall_mode) {
        draw_txt_w(hdc, (RECT){ 28, 54, W - 28, 84 }, L"Uninstall Light Audio Driver (LAD)", COL_TEXT, s->f_title, DT_LEFT | DT_VCENTER);
        draw_txt_w(hdc, (RECT){ 28, 86, W - 28, 110 }, L"Unregisters 32-bit & 64-bit ASIO drivers and removes installed files.", COL_MUTED, s->f_sm, DT_LEFT | DT_VCENTER);
        draw_txt_w(hdc, (RECT){ 28, 128, W - 28, 148 }, L"Installed Folder", COL_SOFT, s->f_bold, DT_LEFT | DT_VCENTER);
        fill_round(hdc, (RECT){ 28, 154, W - 28, 184 }, COL_CARD, 6);
        draw_txt_w(hdc, (RECT){ 38, 154, W - 38, 184 }, s->dir, COL_SOFT, s->f_sm, DT_LEFT | DT_VCENTER);
        s->r_browse = s->r_chk_desk = s->r_chk_asio = (RECT){0,0,0,0};
        if (s->status[0]) {
            draw_txt_w(hdc, (RECT){ 28, 220, W - 28, 246 }, s->status,
                       s->failed ? COL_RED : (s->installed ? COL_GREEN : COL_SOFT), s->f_sm, DT_LEFT | DT_VCENTER);
        }
        if (!s->installed) {
            s->r_btn_main = (RECT){ W - 158, H - 56, W - 28, H - 20 };
            s->r_btn_sec  = (RECT){ W - 244, H - 56, W - 166, H - 20 };
            fill_round(hdc, s->r_btn_main, PtInRect(&s->r_btn_main, mpt) ? COL_RED : RGB(155, 32, 44), 6);
            draw_txt_w(hdc, s->r_btn_main, L"Uninstall", COL_TEXT, s->f_bold, DT_CENTER | DT_VCENTER);
            fill_round(hdc, s->r_btn_sec, PtInRect(&s->r_btn_sec, mpt) ? COL_HOVER : COL_CTRL, 6);
            draw_txt_w(hdc, s->r_btn_sec, L"Cancel", COL_TEXT, s->f_reg, DT_CENTER | DT_VCENTER);
        } else {
            s->r_btn_main = (RECT){ W - 138, H - 56, W - 28, H - 20 };
            s->r_btn_sec  = (RECT){0,0,0,0};
            fill_round(hdc, s->r_btn_main, PtInRect(&s->r_btn_main, mpt) ? COL_HOVER : COL_CTRL, 6);
            draw_txt_w(hdc, s->r_btn_main, L"Close", COL_TEXT, s->f_bold, DT_CENTER | DT_VCENTER);
        }
    } else {
        draw_txt_w(hdc, (RECT){ 28, 48, W - 28, 76 }, s->is_update ? L"Update Light Audio Driver (LAD)" : L"Install Light Audio Driver (LAD)", COL_TEXT, s->f_title, DT_LEFT | DT_VCENTER);
        draw_txt_w(hdc, (RECT){ 28, 76, W - 28, 96 }, s->is_update ? L"Existing installation detected. Update to the latest version?" : L"Includes lad.exe + 32-bit & 64-bit ASIO drivers.", s->is_update ? COL_GREEN : COL_MUTED, s->f_sm, DT_LEFT | DT_VCENTER);

        draw_txt_w(hdc, (RECT){ 28, 114, W - 28, 134 }, L"Destination Folder", COL_SOFT, s->f_bold, DT_LEFT | DT_VCENTER);
        fill_round(hdc, (RECT){ 28, 138, W - 122, 168 }, COL_CARD, 6);
        s->r_browse = (RECT){ W - 114, 138, W - 28, 168 };
        fill_round(hdc, s->r_browse, (!s->installed && PtInRect(&s->r_browse, mpt)) ? COL_HOVER : COL_CTRL, 6);
        draw_txt_w(hdc, s->r_browse, L"Browse...", s->installed ? COL_MUTED : COL_TEXT, s->f_sm, DT_CENTER | DT_VCENTER);

        s->r_chk_desk = (RECT){ 28, 186, 290, 212 };
        s->r_chk_asio = (RECT){ 28, 218, 340, 244 };
        RECT b1 = { 28, 190, 46, 208 }, b2 = { 28, 222, 46, 240 };
        fill_round(hdc, b1, s->mk_desktop ? COL_MAG : COL_CTRL, 4);
        if (s->mk_desktop) draw_txt_w(hdc, b1, L"\x2713", COL_TEXT, s->f_sm, DT_CENTER | DT_VCENTER);
        draw_txt_w(hdc, (RECT){ 56, 186, 320, 212 }, L"Create Desktop shortcut", COL_TEXT, s->f_reg, DT_LEFT | DT_VCENTER);

        fill_round(hdc, b2, s->reg_asio ? COL_MAG : COL_CTRL, 4);
        if (s->reg_asio) draw_txt_w(hdc, b2, L"\x2713", COL_TEXT, s->f_sm, DT_CENTER | DT_VCENTER);
        draw_txt_w(hdc, (RECT){ 56, 218, 360, 244 }, L"Register ASIO driver (32-bit & 64-bit)", COL_TEXT, s->f_reg, DT_LEFT | DT_VCENTER);

        if (s->status[0]) {
            draw_txt_w(hdc, (RECT){ 28, 260, W - 28, 284 }, s->status,
                       s->failed ? COL_RED : (s->installed ? COL_GREEN : COL_SOFT), s->f_sm, DT_LEFT | DT_VCENTER);
        }

        if (!s->installed) {
            s->r_btn_main = (RECT){ W - 158, H - 56, W - 28, H - 20 };
            s->r_btn_sec  = (RECT){0,0,0,0};
            fill_round(hdc, s->r_btn_main, PtInRect(&s->r_btn_main, mpt) ? COL_MAG_HI : COL_MAG, 6);
            draw_txt_w(hdc, s->r_btn_main, s->is_update ? L"Update" : L"Install", COL_TEXT, s->f_bold, DT_CENTER | DT_VCENTER);
        } else {
            s->r_btn_main = (RECT){ W - 278, H - 56, W - 114, H - 20 };
            s->r_btn_sec  = (RECT){ W - 106, H - 56, W - 28,  H - 20 };
            fill_round(hdc, s->r_btn_main, PtInRect(&s->r_btn_main, mpt) ? COL_MAG_HI : COL_MAG, 6);
            draw_txt_w(hdc, s->r_btn_main, L"Launch LAD", COL_TEXT, s->f_bold, DT_CENTER | DT_VCENTER);
            fill_round(hdc, s->r_btn_sec, PtInRect(&s->r_btn_sec, mpt) ? COL_HOVER : COL_CTRL, 6);
            draw_txt_w(hdc, s->r_btn_sec, L"Close", COL_TEXT, s->f_reg, DT_CENTER | DT_VCENTER);
        }
    }

    BitBlt(hdc_win, 0, 0, W, H, hdc, 0, 0, SRCCOPY);
    SelectObject(hdc, ob);
    DeleteObject(bmp);
    DeleteDC(hdc);
    EndPaint(hwnd, &ps);
}

static LRESULT CALLBACK setup_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    SetupState* s = (SetupState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCTW* cs = (CREATESTRUCTW*)lp;
            s = (SetupState*)cs->lpCreateParams;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)s);
            s->f_title = CreateFontW(21, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            s->f_bold  = CreateFontW(15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            s->f_reg   = CreateFontW(15, 0, 0, 0, FW_NORMAL,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            s->f_sm    = CreateFontW(13, 0, 0, 0, FW_NORMAL,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            if (!s->uninstall_mode) {
                s->h_edit = CreateWindowExW(0, L"EDIT", s->dir,
                                            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                            36, 144, SETUP_W - 166, 20, hwnd, NULL, GetModuleHandleW(NULL), NULL);
                SendMessageW(s->h_edit, WM_SETFONT, (WPARAM)s->f_sm, TRUE);
            }
            return 0;
        }
        case WM_CTLCOLOREDIT: {
            HDC hdc_e = (HDC)wp;
            SetTextColor(hdc_e, COL_TEXT);
            SetBkColor(hdc_e, COL_CARD);
            static HBRUSH br_e = NULL;
            if (!br_e) br_e = CreateSolidBrush(COL_CARD);
            return (LRESULT)br_e;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            if (s) paint_setup(hwnd, s);
            return 0;
        case WM_MOUSEMOVE:
            if (s) {
                s->mx = (int)(short)LOWORD(lp);
                s->my = (int)(short)HIWORD(lp);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN: {
            if (!s) break;
            POINT pt = { (int)(short)LOWORD(lp), (int)(short)HIWORD(lp) };
            if (PtInRect(&s->r_min, pt))   { ShowWindow(hwnd, SW_MINIMIZE); return 0; }
            if (PtInRect(&s->r_close, pt)) { DestroyWindow(hwnd); return 0; }
            if (pt.y < TB_H) {
                ReleaseCapture();
                SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                return 0;
            }
            if (s->uninstall_mode) {
                if (!s->installed) {
                    if (PtInRect(&s->r_btn_main, pt)) {
                        do_uninstall(s);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&s->r_btn_sec, pt)) {
                        DestroyWindow(hwnd);
                        return 0;
                    }
                } else if (PtInRect(&s->r_btn_main, pt)) {
                    DestroyWindow(hwnd);
                    return 0;
                }
            } else if (!s->installed) {
                if (PtInRect(&s->r_browse, pt)) {
                    BROWSEINFOW bi;
                    ZeroMemory(&bi, sizeof(bi));
                    bi.hwndOwner = hwnd;
                    bi.lpszTitle = L"Select installation folder for Light Audio Driver";
                    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
                    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
                    if (pidl) {
                        wchar_t picked[MAX_PATH];
                        if (SHGetPathFromIDListW(pidl, picked)) {
                            swprintf(s->dir, MAX_PATH, L"%ls\\Light Audio Driver", picked);
                            if (wcsstr(picked, L"Light Audio Driver") != NULL) {
                                wcsncpy(s->dir, picked, MAX_PATH - 1);
                            }
                            SetWindowTextW(s->h_edit, s->dir);
                        }
                        CoTaskMemFree(pidl);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&s->r_chk_desk, pt)) { s->mk_desktop = !s->mk_desktop; InvalidateRect(hwnd, NULL, FALSE); return 0; }
                if (PtInRect(&s->r_chk_asio, pt)) { s->reg_asio   = !s->reg_asio;   InvalidateRect(hwnd, NULL, FALSE); return 0; }
                if (PtInRect(&s->r_btn_main, pt)) {
                    do_install(s);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            } else {
                if (PtInRect(&s->r_btn_main, pt)) {
                    wchar_t exe_p[MAX_PATH];
                    swprintf(exe_p, MAX_PATH, L"%ls\\lad.exe", s->dir);
                    ShellExecuteW(NULL, L"open", exe_p, NULL, s->dir, SW_SHOWNORMAL);
                    DestroyWindow(hwnd);
                    return 0;
                }
                if (PtInRect(&s->r_btn_sec, pt)) {
                    DestroyWindow(hwnd);
                    return 0;
                }
            }
            return 0;
        }
        case WM_DESTROY:
            if (s) {
                DeleteObject(s->f_title);
                DeleteObject(s->f_bold);
                DeleteObject(s->f_reg);
                DeleteObject(s->f_sm);
            }
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR lpCmdLine, int nShow) {
    (void)hPrev; (void)lpCmdLine; (void)nShow;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    wchar_t self_p[MAX_PATH] = L"";
    GetModuleFileNameW(NULL, self_p, MAX_PATH);
    bool is_uninst = (lpCmdLine && wcsstr(lpCmdLine, L"--uninstall") != NULL);
    const wchar_t* slash = wcsrchr(self_p, L'\\');
    if (slash && _wcsicmp(slash + 1, L"uninstall.exe") == 0) is_uninst = true;

    SetupState s;
    ZeroMemory(&s, sizeof(s));
    s.uninstall_mode = is_uninst;
    if (is_uninst && slash) {
        size_t dlen = (size_t)(slash - self_p);
        if (dlen >= MAX_PATH) dlen = MAX_PATH - 1;
        wcsncpy(s.dir, self_p, dlen);
        s.dir[dlen] = L'\0';
    } else {
        wchar_t pf[MAX_PATH] = L"C:\\Program Files";
        SHGetFolderPathW(NULL, CSIDL_PROGRAM_FILES, NULL, 0, pf);
        swprintf(s.dir, MAX_PATH, L"%ls\\Light Audio Driver", pf);
        s.is_update = detect_existing_install(s.dir, MAX_PATH);
    }
    s.mk_desktop = true;
    s.reg_asio   = true;

    WNDCLASSW wc = {0};
    wc.lpfnWndProc   = setup_wnd_proc;
    wc.hInstance     = hInst;
    wc.hIcon         = LoadIconW(hInst, MAKEINTRESOURCEW(101));
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = L"LadSetupClass";
    RegisterClassW(&wc);

    int sx = (GetSystemMetrics(SM_CXSCREEN) - SETUP_W) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - SETUP_H) / 2;
    HWND hwnd = CreateWindowExW(0, L"LadSetupClass", L"Light Audio Driver Setup",
                                WS_POPUP | WS_VISIBLE, sx, sy, SETUP_W, SETUP_H,
                                NULL, NULL, hInst, &s);
    if (hwnd) {
        MSG msg;
        while (GetMessageW(&msg, NULL, 0, 0)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (s.uninstall_mode && s.installed) {
        wchar_t cmd[MAX_PATH * 2];
        swprintf(cmd, MAX_PATH * 2, L"/c ping 127.0.0.1 -n 2 > nul & del /f /q \"%ls\" & rmdir \"%ls\"", self_p, s.dir);
        ShellExecuteW(NULL, L"open", L"cmd.exe", cmd, NULL, SW_HIDE);
    }
    CoUninitialize();
    return 0;
}
