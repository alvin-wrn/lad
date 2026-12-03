#ifndef LAD_GUI_H
#define LAD_GUI_H

#include "common/lad_types.h"
#include <windows.h>

/* Check or register HKLM\SOFTWARE\ASIO\Light Audio Driver + HKCR\CLSID */
bool lad_asio_is_registered(void);
bool lad_asio_register_dll(const wchar_t* dll_path);
bool lad_asio_unregister_dll(void);

/* Open integrated LAD Control Panel window (blocks in message loop if modal_loop=true) */
HWND lad_gui_create_window(LadSharedState* shmem, bool is_standalone, HWND parent);
void lad_gui_open_thread(LadSharedState* shmem, HWND parent);

#endif /* LAD_GUI_H */
