#!/bin/sh
set -eu
cd "$(dirname "$0")"
: "${DEVKITPRO:?Set DEVKITPRO}"
export PATH="$DEVKITPRO/devkitA64/bin:$DEVKITPRO/tools/bin:$PATH"
lib="$DEVKITPRO/libnx"
ports="$DEVKITPRO/portlibs/switch"
mkdir -p build/worker-exefs sd/atmosphere/contents/420000004E584357
flags="-Os -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE -ffunction-sections -fdata-sections -D__SWITCH__"
aarch64-none-elf-gcc $flags -std=gnu17 -c src/cJSON.c -o build/cJSON-worker.o
aarch64-none-elf-g++ $flags -DCURL_STATICLIB -std=gnu++17 -fno-exceptions -fno-rtti -Wall -Wextra -Werror \
 -isystem "$lib/include" -isystem "$ports/include" -L"$lib/lib" -L"$ports/lib" -specs="$lib/switch.specs" \
 src/worker.cpp build/cJSON-worker.o -lcurl -lz -lmbedcrypto -lnx -lm -o build/worker.elf
elf2nso build/worker.elf build/worker-exefs/main
npdmtool worker.json build/worker-exefs/main.npdm
build_pfs0 build/worker-exefs sd/atmosphere/contents/420000004E584357/exefs.nsp
