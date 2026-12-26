#!/bin/sh
# Needs the mingw-w64 cross compiler:  brew install mingw-w64
set -e
cd "$(dirname "$0")/.."
mkdir -p bin tests
x86_64-w64-mingw32-gcc -O2 -s -shared -o bin/drshim.dll src/drshim.c
x86_64-w64-mingw32-gcc -O2 -s -shared -o bin/drgate.dll src/drgate.c
x86_64-w64-mingw32-gcc -O2 -s -mwindows -o bin/drwatch.exe src/drwatch.c
x86_64-w64-mingw32-gcc -O2 -s -municode -o bin/robocopy.exe src/robocopy.c
x86_64-w64-mingw32-gcc -O2 -s -mwindows -municode -o bin/PlayEvolve.exe src/playevolve.c
# optional test version with fewer stutters: src/drshim.c plus a patch
T="$(mktemp -d)"
patch -s -o "$T/drshim.c" src/drshim.c experimental/fewer-stutters.patch
x86_64-w64-mingw32-gcc -O2 -s -shared -o experimental/drshim.dll "$T/drshim.c"
rm -r "$T"
# the freeze fix for every setup but CrossOver and GameHub; needs Apple's clang
mkdir -p metalsharp
clang -arch x86_64 -mmacosx-version-min=15.0 -O2 -fno-stack-protector -dynamiclib -install_name winefix.dylib -o metalsharp/winefix.dylib src/winefix.c
codesign -f -s - metalsharp/winefix.dylib
# tests (not installed)
x86_64-w64-mingw32-gcc -O2 -s -o tests/drtest2.exe src/drtest2.c
x86_64-w64-mingw32-gcc -O2 -s -o tests/drtest3.exe src/drtest3.c
x86_64-w64-mingw32-gcc -O2 -s -o tests/tstress.exe src/tstress.c
x86_64-w64-mingw32-gcc -O2 -s -o tests/nxtest.exe src/nxtest.c
ls -l bin tests experimental
