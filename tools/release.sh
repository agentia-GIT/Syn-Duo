#!/bin/bash
# Compile SyncDuo, archive la version precedente et met a jour version.json.
#
# Usage :   tools/release.sh <version x.y.z> "<notes de version>"
# Exemple : tools/release.sh 1.3.0 "Exclusions de fichiers ; correction du tri"
#
# Prerequis : python3 + zig  (pip install ziglang), sha256sum.
# Ensuite   : git add -A && git commit -m "v1.3.0 : ..." && git push origin main
set -e

VER="$1"; NOTES="$2"
if ! [[ "$VER" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || [ -z "$NOTES" ]; then
  echo "Usage : tools/release.sh <x.y.z> \"<notes>\""; exit 1
fi
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

# 1. archiver la version precedente (jamais supprimee du depot)
if [ -f version.json ] && [ -f release/SyncDuo.exe ]; then
  OLD="$(sed -n 's/.*"version": *"\([^"]*\)".*/\1/p' version.json | head -1)"
  if [ -n "$OLD" ] && [ "$OLD" != "$VER" ]; then
    mkdir -p archive/release
    cp release/SyncDuo.exe "archive/release/SyncDuo_v${OLD}.exe"
    echo "Archive : archive/release/SyncDuo_v${OLD}.exe"
  fi
fi

# 2. numero de version dans le code et dans les ressources
IFS=. read -r MA MI PA <<< "$VER"
sed -i "s/^#define APP_VERSION L\"[0-9.]*\"/#define APP_VERSION L\"${VER}\"/" src/main.c
sed -i "s/^FILEVERSION .*/FILEVERSION ${MA},${MI},${PA},0/; s/^PRODUCTVERSION .*/PRODUCTVERSION ${MA},${MI},${PA},0/" src/app.rc
sed -i "s/\"FileVersion\", \"[0-9.]*\"/\"FileVersion\", \"${VER}.0\"/; s/\"ProductVersion\", \"[0-9.]*\"/\"ProductVersion\", \"${VER}.0\"/" src/app.rc

# 3. compilation (memes options que src/build.sh)
mkdir -p release
python3 -I -m ziglang cc -target x86_64-windows-gnu -O2 -s -DWINVER=0x0A00 -D_WIN32_IE=0x0A00 \
  -finput-charset=UTF-8 -Wall -Wno-unused-parameter -Wno-unused-function -Wno-macro-redefined \
  -Wl,--subsystem,windows -o release/SyncDuo.exe src/main.c src/app.rc \
  -lcomctl32 -lcomdlg32 -lshell32 -lshlwapi -lole32 -luuid -luxtheme -luser32 -lgdi32 -lurlmon -ladvapi32

# 4. version.json (lu par la mise a jour en ligne : le SHA-256 doit correspondre a l'exe publie)
SHA="$(sha256sum release/SyncDuo.exe | cut -d' ' -f1)"
NOTES_ESC="$(printf '%s' "$NOTES" | sed 's/\\/\\\\/g; s/"/\\"/g')"
cat > version.json <<EOF
{
  "version": "${VER}",
  "released": "$(date +%Y-%m-%d)",
  "exe": "release/SyncDuo.exe",
  "sha256_exe": "${SHA}",
  "notes": "${NOTES_ESC}"
}
EOF
echo "OK : SyncDuo ${VER}  (${SHA})"
echo "Suite : git add -A && git commit -m \"v${VER} : ...\" && git push origin main"
