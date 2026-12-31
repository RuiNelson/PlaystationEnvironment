#!/bin/sh
# Builds the PSn00bSDK examples that this library can run so far, and the programs in
# programs/, for compare.py and the program tests.
#
#   build_examples.sh OUTPUT [SDK [TEST_DISC]]     SDK defaults to ~/.local/psn00bsdk
#
# With TEST_DISC, the playstation_environment_test_disc executable, it also makes a
# disc of the CD-XA example and one of the video example, which need files that the SDK
# does not have.
# Needs mipsel-none-elf-gcc on PATH or in ~/.local/mipsel-none-elf/bin.
set -eu
[ $# -ge 1 ] || { sed -n '2,12p' "$0"; exit 2; }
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
output=$(cd "$output" && pwd)
# Beetle's BIOS starts only discs with a licence text, which the tests' disc has.
"$3" "$work/disc" > /dev/null
(cd "$work/disc" && dumpsxiso -x . test.bin > /dev/null)
make_disc() { # NAME, whose source is in $work/NAME-source
    cmake -S "$work/$1-source" -B "$work/$1" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE="$sdk/lib/libpsn00b/cmake/sdk.cmake" > "$work/$1.log" 2>&1 &&
        cmake --build "$work/$1" >> "$work/$1.log" 2>&1 || { cat "$work/$1.log"; exit 1; }
    cp "$work/$1-source/system.cnf" "$work/$1/"
    sed 's|${PROJECT_SOURCE_DIR}/||; s|${PSN00BSDK_VERSION}||
        s|<directory_tree>|<license file="../disc/license_data.dat"/><directory_tree>|' \
        "$work/$1-source/iso.xml" > "$work/$1/disc.xml"
    (cd "$work/$1" && mkpsxiso -y -q -o "$output/$1.bin" -c "$output/$1.cue" disc.xml)
    echo "$output/$1.cue"
}
cp -R "$sdk/share/psn00bsdk/examples/cdrom/cdxa" "$work/cdxa-source"
mkdir "$work/cdxa" "$work/strvideo"
"$3" --xa "$work/cdxa/xasample.xa"
make_disc cdxa
# The numbers it writes over the video depend on the speed of the processor, and without
# waiting for VBlank the picture can change in the middle.
cp -R "$sdk/share/psn00bsdk/examples/mdec/strvideo" "$work/strvideo-source"
sed -i.orig 's|^#define DRAW_OVERLAY||; s|^//#define ENABLE_VSYNC|#define ENABLE_VSYNC|' "$work/strvideo-source/main.c"
"$3" --str "$work/strvideo/video.str"
make_disc strvideo
