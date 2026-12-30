#!/bin/sh
# Builds the test and runs it in Wine. Usage: test/run.sh path/to/eurotrucks2.exe
set -e
exe=$(realpath "$1"); cd "$(dirname "$0")"; mkdir -p out; cp "$exe" out/g.exe
CXX=x86_64-w64-mingw32-g++-posix
$CXX -std=c++17 -O2 -static -o out/host.exe host.cpp
$CXX -DFASTLOAD_TEST -std=c++17 -O2 -D_WIN32_WINNT=0x0A00 -I../scs_sdk/include -shared -static -o out/fl_test.dll ../src/main.cpp
cd out; w=workshop/content/227300
mkdir -p $w/1/universal/def $w/2/universal $w/3/universal home
echo a > $w/1/universal/def/City.sii; echo a > "$w/2/universal/é.sii"; echo a > $w/3/universal/other.sii
WINEDEBUG=-all "$(command -v wine64 || command -v wine || echo /usr/lib/wine/wine64)" host.exe
