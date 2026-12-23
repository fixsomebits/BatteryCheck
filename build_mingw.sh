#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Cross-compile BatteryCheck with MinGW-w64 (Linux or MSYS2).
# Output: out/x64/BatteryCheck.exe (releases are 64-bit only;
# "./build_mingw.sh x86" additionally builds out/x86/BatteryCheck.exe)
set -e
cd "$(dirname "$0")"
ARCHS=x86_64
[ "$1" = "x86" ] && ARCHS="x86_64 i686"
for arch in $ARCHS; do
  [ "$arch" = x86_64 ] && dir=x64 || dir=x86
  mkdir -p out/$dir
  $arch-w64-mingw32-windres -I src -i res/app.rc -O coff -o out/$dir/app.res.o
  $arch-w64-mingw32-g++ -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers \
    -municode -mwindows -DUNICODE -D_UNICODE -DNOMINMAX \
    src/*.cpp out/$dir/app.res.o -o out/$dir/BatteryCheck.exe \
    -static -static-libgcc -static-libstdc++ \
    -lsetupapi -lgdiplus -lcomctl32 -lcomdlg32 -lshell32 -lole32 -luuid -luxtheme -ldwmapi -ladvapi32 -s
  rm -f out/$dir/app.res.o
  echo "built out/$dir/BatteryCheck.exe"
done
