#!/bin/bash
# Compilation locale de SyncDuo -> ../release/SyncDuo.exe (sans changer le numero de version).
# Pour publier une version : tools/release.sh <x.y.z> "<notes>"
# Prerequis : python3 et zig (pip install ziglang)
cd "$(dirname "$0")"
mkdir -p ../release
python3 -m ziglang cc -target x86_64-windows-gnu -O2 -s -DWINVER=0x0A00 -D_WIN32_IE=0x0A00 -finput-charset=UTF-8 -Wall -Wno-unused-parameter -Wno-unused-function -Wno-macro-redefined -Wl,--subsystem,windows -o ../release/SyncDuo.exe main.c app.rc -lcomctl32 -lcomdlg32 -lshell32 -lshlwapi -lole32 -luuid -luxtheme -luser32 -lgdi32 -lurlmon -ladvapi32
