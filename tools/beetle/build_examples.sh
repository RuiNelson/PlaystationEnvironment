#!/bin/sh
# Builds the PSn00bSDK examples that this library can run so far, and the programs in
# programs/, for compare.py and the program tests.
#
#   build_examples.sh OUTPUT [SDK [TEST_DISC]]     SDK defaults to ~/.local/psn00bsdk
#
# With TEST_DISC, the playstation_environment_test_disc executable, it also makes a
# disc of the CD-XA example, which needs a sound file that the SDK does not have.
# Needs mipsel-none-elf-gcc on PATH or in ~/.local/mipsel-none-elf/bin.
set -eu
[ $# -ge 1 ] || { sed -n '2,11p' "$0"; exit 2; }
output=$1
sdk=${2:-$HOME/.local/psn00bsdk}
PATH=$HOME/.local/mipsel-none-elf/bin:$sdk/bin:$PATH
export PATH
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$output"
for example in cards beginner/hello graphics/gte graphics/balls demos/n00bdemo sound/vagsample io/pads mdec/mdecimage; do
    name=$(basename "$example")
    from=$sdk/share/psn00bsdk/examples/$example
    [ -d "$from" ] || from=$(dirname "$0")/programs/$example # one of our own
    cp -R "$from" "$work/$name-source"
    # It waits for the SPU's busy flag between two uploads, which Beetle never sets:
    # there the second would start inside the first. So also wait for the DMA.
    [ "$name" != vagsample ] || sed -i.orig \
        's/^\(.*\)SpuIsTransferCompleted(SPU_TRANSFER_WAIT);/&\1while (DMA_CHCR(4) \& (1 << 24)) {}/' \
        "$work/$name-source/main.c"
    cmake -S "$work/$name-source" -B "$work/$name" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE="$sdk/lib/libpsn00b/cmake/sdk.cmake" > "$work/$name.log" 2>&1 &&
        cmake --build "$work/$name" >> "$work/$name.log" 2>&1 || { cat "$work/$name.log"; exit 1; }
    cp "$work/$name/$name.exe" "$output/"
    echo "$output/$name.exe"
done

[ $# -ge 3 ] || exit 0
source=$sdk/share/psn00bsdk/examples/cdrom/cdxa
cmake -S "$source" -B "$work/cdxa" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$sdk/lib/libpsn00b/cmake/sdk.cmake" > "$work/cdxa.log" 2>&1 &&
    cmake --build "$work/cdxa" >> "$work/cdxa.log" 2>&1 || { cat "$work/cdxa.log"; exit 1; }
"$3" --xa "$work/cdxa/xasample.xa"
cp "$source/system.cnf" "$work/cdxa/"
# Beetle's BIOS starts only discs with a licence text, which the tests' disc has.
"$3" "$work/disc" > /dev/null
(cd "$work/disc" && dumpsxiso -x . test.bin > /dev/null)
sed 's|${PROJECT_SOURCE_DIR}/||; s|${PSN00BSDK_VERSION}||
    s|<directory_tree>|<license file="../disc/license_data.dat"/><directory_tree>|' "$source/iso.xml" > "$work/cdxa/disc.xml"
output=$(cd "$output" && pwd)
(cd "$work/cdxa" && mkpsxiso -y -q -o "$output/cdxa.bin" -c "$output/cdxa.cue" disc.xml)
echo "$output/cdxa.cue"
