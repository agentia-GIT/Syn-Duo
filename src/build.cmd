@echo off
rem Compilation locale de SyncDuo -> ..\release\SyncDuo.exe (Windows)
rem Prerequis : Python et zig (pip install ziglang)
cd /d "%~dp0"
if not exist ..\release mkdir ..\release
python -m ziglang cc -target x86_64-windows-gnu -O2 -s -DWINVER=0x0A00 -D_WIN32_IE=0x0A00 -finput-charset=UTF-8 -Wall -Wno-unused-parameter -Wno-unused-function -Wno-macro-redefined -Wl,--subsystem,windows -o ..\release\SyncDuo.exe main.c app.rc -lcomctl32 -lcomdlg32 -lshell32 -lshlwapi -lole32 -luuid -luxtheme -luser32 -lgdi32 -lurlmon -ladvapi32
if errorlevel 1 ( echo Echec de la compilation. & exit /b 1 )
echo OK : ..\release\SyncDuo.exe
