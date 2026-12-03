#include "common/lad_config.h"
#include "ui/lad_gui.h"
#include <windows.h>
#include <wchar.h>

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR cmdLine, int nShow) {
    (void)hInst; (void)hPrev; (void)nShow;
    SetProcessDPIAware();

    if (cmdLine && wcsstr(cmdLine, L"--register")) {
        wchar_t dll[MAX_PATH] = L"";
        GetModuleFileNameW(NULL, dll, MAX_PATH);
        wchar_t* slash = wcsrchr(dll, L'\\');
        if (slash) wcscpy(slash + 1, L"LadAsio64.dll");
        return lad_asio_register_dll(dll) ? 0 : 1;
    }
    if (cmdLine && wcsstr(cmdLine, L"--unregister")) {
        return lad_asio_unregister_dll() ? 0 : 1;
    }

    void* shmem_h = NULL;
    LadSharedState* shmem = lad_shmem_open(&shmem_h);
    if (!shmem) {
        MessageBoxW(NULL, L"Failed to initialize LAD shared memory.", L"Light Audio Driver", MB_ICONERROR);
        return 1;
    }

    HWND hwnd = lad_gui_create_window(shmem, true, NULL);
    if (!hwnd) {
        lad_shmem_close(shmem, shmem_h);
        return 1;
    }

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    lad_config_save(shmem);
    lad_shmem_close(shmem, shmem_h);
    return 0;
}
