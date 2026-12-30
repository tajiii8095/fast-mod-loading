#!/bin/sh
# builds fast_mod_loading.dll with MinGW-w64
set -e
cd "$(dirname "$0")"
x86_64-w64-mingw32-g++-posix -std=c++17 -O2 -Wall -Wextra -D_WIN32_WINNT=0x0A00 -Iscs_sdk/include -shared -s -static -o fast_mod_loading.dll src/main.cpp
