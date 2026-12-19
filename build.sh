#!/bin/sh
# Needs the mingw-w64 cross compiler:  brew install mingw-w64
set -e
cd "$(dirname "$0")"
mkdir -p bin
x86_64-w64-mingw32-gcc -O2 -s -shared -o bin/drshim.dll src/drshim.c
x86_64-w64-mingw32-gcc -O2 -s -mwindows -o bin/drwatch.exe src/drwatch.c
x86_64-w64-mingw32-gcc -O2 -s -o bin/drtest2.exe src/drtest2.c
x86_64-w64-mingw32-gcc -O2 -s -o bin/nxtest.exe src/nxtest.c
# diagnostic build: step histogram, per-second main-thread stack samples, thread-exit logging
x86_64-w64-mingw32-gcc -O2 -s -DDIAG -shared -o bin/drshim-diag.dll src/drshim.c
ls -l bin
