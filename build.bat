@echo off
setlocal enabledelayedexpansion

cd /d "%~dp0"

set "GCC=gcc"
set "WINDRES=windres"
if exist "..\Rigby\toolchain\w64devkit\bin\gcc.exe" (
    set "GCC=..\Rigby\toolchain\w64devkit\bin\gcc.exe"
    set "WINDRES=..\Rigby\toolchain\w64devkit\bin\windres.exe"
) else if exist "toolchain\w64devkit\bin\gcc.exe" (
    set "GCC=toolchain\w64devkit\bin\gcc.exe"
    set "WINDRES=toolchain\w64devkit\bin\windres.exe"
)

echo [LAD] Using compiler: %GCC%
if not exist "bin" mkdir "bin"

set "STAGE=%TEMP%\lad_build_stage"
if not exist "%STAGE%" mkdir "%STAGE%"

echo [LAD] Building 64-bit ASIO Driver (LadAsio64.dll)...
"%GCC%" -std=c99 -O2 -Wall -Wextra -shared -DUNICODE -D_UNICODE -I src ^
    src\asio\lad_asio_dll.c ^
    src\asio\lad_asio.def ^
    src\dsp\lad_pitch.c ^
    src\audio\lad_wasapi.c ^
    src\common\lad_config.c ^
    src\ui\lad_gui.c ^
    -o "%STAGE%\LadAsio64.dll" ^
    -lm -luser32 -lgdi32 -lole32 -lavrt -lwinmm -luuid -ladvapi32 -lshell32
if errorlevel 1 (
    echo [ERROR] Failed to build LadAsio64.dll
    exit /b 1
)

echo [LAD] Building 32-bit ASIO Driver (LadAsio32.dll)...
"%GCC%" -m32 -std=c99 -O2 -Wall -Wextra -shared -DUNICODE -D_UNICODE -I src ^
    src\asio\lad_asio_dll.c ^
    src\asio\lad_asio.def ^
    src\dsp\lad_pitch.c ^
    src\audio\lad_wasapi.c ^
    src\common\lad_config.c ^
    src\ui\lad_gui.c ^
    -o "%STAGE%\LadAsio32.dll" ^
    -lm -luser32 -lgdi32 -lole32 -lavrt -lwinmm -luuid -ladvapi32 -lshell32
if errorlevel 1 (
    echo [ERROR] Failed to build LadAsio32.dll
    exit /b 1
)

echo [LAD] Compiling app icon resource...
"%WINDRES%" src\ui\lad.rc -O coff -o "%STAGE%\lad_res.o"
if errorlevel 1 (
    echo [ERROR] Failed to compile lad.rc
    exit /b 1
)

echo [LAD] Building lad.exe...
"%GCC%" -std=c99 -O2 -Wall -Wextra -DUNICODE -D_UNICODE -I src ^
    src\app\lad_main.c ^
    src\dsp\lad_pitch.c ^
    src\audio\lad_wasapi.c ^
    src\common\lad_config.c ^
    src\ui\lad_gui.c ^
    "%STAGE%\lad_res.o" ^
    -o "%STAGE%\lad.exe" ^
    -lm -luser32 -lgdi32 -lole32 -lavrt -lwinmm -luuid -ladvapi32 -lshell32 -municode -mwindows
if errorlevel 1 (
    echo [ERROR] Failed to build lad.exe
    exit /b 1
)

echo [LAD] Building bin\lad-setup.exe (All-in-one Installer ^& Uninstaller)...
set "STG_FWD=%STAGE:\=/%"
"%WINDRES%" -DLAD_EXE_PATH=\"%STG_FWD%/lad.exe\" -DLAD_DLL64_PATH=\"%STG_FWD%/LadAsio64.dll\" -DLAD_DLL32_PATH=\"%STG_FWD%/LadAsio32.dll\" src\installer\lad_setup.rc -O coff -o "%STAGE%\lad_setup_res.o"
if errorlevel 1 (
    echo [ERROR] Failed to compile lad_setup.rc
    exit /b 1
)

"%GCC%" -std=c99 -O2 -Wall -Wextra -DUNICODE -D_UNICODE -I src ^
    src\installer\lad_setup.c ^
    "%STAGE%\lad_setup_res.o" ^
    -o bin\lad-setup.exe ^
    -luser32 -lgdi32 -lshell32 -lole32 -luuid -ladvapi32 -municode -mwindows
set "SETUP_ERR=%ERRORLEVEL%"

rmdir /s /q "%STAGE%" 2>nul
if exist "bin\lad_new.exe" del /f /q "bin\lad_new.exe" 2>nul
if exist "bin\LadAsio64.dll" del /f /q "bin\LadAsio64.dll" 2>nul
if exist "bin\LadAsio32.dll" del /f /q "bin\LadAsio32.dll" 2>nul
if exist "bin\lad_res.o" del /f /q "bin\lad_res.o" 2>nul

if not "%SETUP_ERR%"=="0" (
    echo [ERROR] Failed to build bin\lad-setup.exe
    exit /b 1
)

echo [LAD] Build succeeded!
echo   - bin\lad-setup.exe
endlocal
