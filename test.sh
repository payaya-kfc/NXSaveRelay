#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p build/host
"${CC:-cc}" -c src/cJSON.c -o build/host/cJSON.o
for t in stream resumable scratch e2e fixed_path versions slot manager metadata empty_restore batch export content_fingerprint layout history_retention upload_proof; do
    "${CXX:-c++}" -std=c++17 -O2 -I src "tests/$t.cpp" build/host/cJSON.o -lmbedcrypto -o "build/host/$t"
    "build/host/$t"
done
for t in utf8 auto_policy diagnostics list_navigation environment_policy; do
    "${CXX:-c++}" -std=c++17 -O2 -I src "tests/$t.cpp" -o "build/host/$t"
    "build/host/$t"
done
