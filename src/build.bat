@echo off
rem Build on Windows with MinGW-w64 g++ in PATH
g++ -std=c++17 -O2 -mwindows -static -static-libgcc -static-libstdc++ ^
  -o ProjectorLaser.exe main.cpp ^
  -ld3d11 -ldxgi -lole32 -luuid -lwinmm -lcomctl32 -lgdi32 -lshell32
echo built ProjectorLaser.exe
pause
