#!/bin/sh
# Cross-compile from Linux with MinGW-w64:  apt install g++-mingw-w64-x86-64
set -e
cd "$(dirname "$0")"
x86_64-w64-mingw32-g++ -std=c++17 -O2 -mwindows -static -static-libgcc -static-libstdc++ \
  -o ProjectorLaser.exe main.cpp \
  -ld3d11 -ldxgi -lole32 -luuid -lwinmm -lcomctl32 -lgdi32 -lshell32
echo "built ProjectorLaser.exe"
