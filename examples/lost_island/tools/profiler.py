"""Where the console's program spends its time. Build it with -DLOST_ISLAND_PROFILE=ON, run its disc on Beetle
with one of the settings in game/src/main.cpp, and give the memory that is left to this:

    python3 tools/profiler.py out/ram.bin build/lost-island-ps1.elf [mipsel-none-elf-nm]

Waiting for the GPU or for the next picture shows as gpu::open and gpu::submit.
"""

from __future__ import annotations

import bisect
import collections
import struct
import subprocess
import sys


def main() -> None:
    ram = open(sys.argv[1], "rb").read()
    nm = sys.argv[3] if len(sys.argv) > 3 else "mipsel-none-elf-nm"
    symbols = []
    for line in subprocess.run([nm, "-C", "-n", sys.argv[2]], capture_output=True, text=True, check=True).stdout.splitlines():
        where, kind, name = line.split(" ", 2)
        if kind in "tTwW":
            symbols.append((int(where, 16) & 0x1FFFFF, name.replace("(anonymous namespace)::", "").split("(")[0]))
    places = [where for where, _ in symbols]
    at, = struct.unpack_from("<I", ram, 0x1FFF9C)
    counts = struct.unpack_from("<4096I", ram, at)
    total, found = sum(counts), collections.Counter()
    for i, count in enumerate(counts):
        if count:
            here = bisect.bisect_right(places, 0x10000 + i * 32 + 16) - 1
            found[symbols[here][1] if i < 4095 else "elsewhere"] += count
    for name, count in found.most_common(26):
        print(f"{count * 100 / total:5.1f}%  {name}")


if __name__ == "__main__":
    main()
