#!/bin/sh
# Needs the mingw-w64 cross compiler:  brew install mingw-w64
set -e
cd "$(dirname "$0")"
mkdir -p bin
x86_64-w64-mingw32-gcc -O2 -s -shared -o bin/drshim.dll src/drshim.c
x86_64-w64-mingw32-gcc -O2 -s -shared -o bin/drgate.dll src/drgate.c
x86_64-w64-mingw32-gcc -O2 -s -mwindows -o bin/drwatch.exe src/drwatch.c
x86_64-w64-mingw32-gcc -O2 -s -municode -o bin/robocopy.exe src/robocopy.c
# tests
x86_64-w64-mingw32-gcc -O2 -s -o bin/drtest2.exe src/drtest2.c
x86_64-w64-mingw32-gcc -O2 -s -o bin/drtest3.exe src/drtest3.c
x86_64-w64-mingw32-gcc -O2 -s -o bin/tstress.exe src/tstress.c
x86_64-w64-mingw32-gcc -O2 -s -o bin/nxtest.exe src/nxtest.c
ls -l bin
