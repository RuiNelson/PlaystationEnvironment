#!/bin/sh
# Builds the PSn00bSDK examples that this library can run so far, for compare.py
# and the program tests.
#
#   build_examples.sh OUTPUT [SDK]     SDK defaults to ~/.local/psn00bsdk
#
# Needs mipsel-none-elf-gcc on PATH or in ~/.local/mipsel-none-elf/bin.
set -eu
[ $# -ge 1 ] || { sed -n '2,8p' "$0"; exit 2; }
output=$1
sdk=${2:-$HOME/.local/psn00bsdk}
PATH=$HOME/.local/mipsel-none-elf/bin:$sdk/bin:$PATH
export PATH
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$output"
for example in beginner/hello graphics/gte graphics/balls demos/n00bdemo sound/vagsample io/pads; do
    name=$(basename "$example")
    cmake -S "$sdk/share/psn00bsdk/examples/$example" -B "$work/$name" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE="$sdk/lib/libpsn00b/cmake/sdk.cmake" > "$work/$name.log" 2>&1 &&
        cmake --build "$work/$name" >> "$work/$name.log" 2>&1 || { cat "$work/$name.log"; exit 1; }
    cp "$work/$name/$name.exe" "$output/"
    echo "$output/$name.exe"
done
