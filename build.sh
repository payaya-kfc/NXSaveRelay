#!/bin/sh
set -eu
cd "$(dirname "$0")"
: "${DEVKITPRO:?Set DEVKITPRO}"
test -f vendor/borealis/library/CMakeLists.txt
mkdir -p sd/switch/NXSaveRelay
cmake -S . -B build/borealis -G Ninja -DPLATFORM_SWITCH=ON -DUSE_DEKO3D=ON -DCMAKE_BUILD_TYPE=Release -DSIMPLE_HIGHLIGHT=ON
cmake --build build/borealis --target NXSaveRelay.nro -j "${BUILD_JOBS:-4}"
