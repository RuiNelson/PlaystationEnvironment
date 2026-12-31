#!/usr/bin/env python3
"""Writes the MDEC scripts tests/vectors/mdec_*.regs: random compressed blocks,
always the same ones. Run record.py on them afterwards to fill in the results.

    generate_mdec.py tests/vectors [SEED]

A SEED gives other blocks, for a wider check than the tests keep: write them to a
temporary folder, record them, and pass them to the registers test.

No entry of a quantisation table is 0, which Beetle and psx-spx take differently.
"""

from __future__ import annotations

import math
import random
import struct
import sys
from pathlib import Path

SEED = sys.argv[2] if len(sys.argv) > 2 else ""
HEADER = "# Written by tools/beetle/generate_mdec.py; the results are Beetle's.\n"
END = 0xFE00
#: Words that a block of each output depth takes: 4, 8, 24 and 15 bits.
BLOCK_WORDS = (8, 16, 48, 32)


def cosines() -> list[int]:
    """The table every known game loads: a cosine transform, 14 bits of fraction."""
    return [math.floor(0x4000 * (1 if row == 0 else math.sqrt(2)) * math.sqrt(2) * math.cos((2 * column + 1) * row * math.pi / 16))
            for row in range(8) for column in range(8)]


class Script:
    def __init__(self, name: str) -> None:
        self.name = name
        self.random = random.Random(name + SEED)
        self.lines = ["w32 1F801824 80000000"]

    def command(self, command: int, data: bytes, wanted: int = 0) -> None:
        self.lines.append(f"mdec {command:08X} {wanted:X} {data.hex().upper()}")

    def tables(self, luminance: list[int], colour: list[int], scale: list[int]) -> None:
        self.command(0x40000001, bytes(luminance + colour))
        self.command(0x60000000, struct.pack("<64h", *scale))

    def picture(self, depth: int, flags: int, halves: list[int]) -> None:
        """Pads the data, and works out how much comes out of it."""
        halves = halves + [END] * (-len(halves) % 32)
        blocks = count_blocks(halves)
        if depth >= 2:
            blocks -= 2 * (blocks // 6) + min(blocks % 6, 2)
        words = blocks * BLOCK_WORDS[depth]
        assert words and words % 32 == 0, words
        self.command(0x20000000 | depth << 27 | flags << 25 | len(halves) // 2, struct.pack(f"<{len(halves)}H", *halves), words)

    def write(self, folder: Path) -> None:
        (folder / f"{self.name}.regs").write_text(HEADER + "\n".join(self.lines) + "\n")


def count_blocks(halves: list[int]) -> int:
    blocks = at = 0
    for half in halves:
        if at == 0:
            at = 0 if half == END else 1
        else:
            at += (half >> 10) + 1
            if at >= 64:
                at, blocks = 0, blocks + 1
    return blocks


def plausible(r: random.Random) -> list[int]:
    """A block as an encoder makes them: smaller and rarer towards the end."""
    halves = [r.randint(1, 20) << 10 | r.randint(-300, 300) & 0x3FF]
    at = 0
    for _ in range(r.randint(0, 20)):
        run = min(int(r.expovariate(0.5)), 62)
        at += run + 1
        if at > 63:
            break
        size = max(1, 60 // (at + 1))
        halves.append(run << 10 | (r.randint(1, size) * r.choice((-1, 1))) & 0x3FF)
    return halves + [END]


def wild(r: random.Random) -> list[int]:
    """Any values: big ones, runs past the end, full blocks without an end code,
    no quantisation, and padding before the block."""
    halves = [END] * r.choice((0, 0, 0, 1, 2))
    first = r.choice((0, 1, 2, r.randint(0, 63))) << 10 | r.getrandbits(10)
    halves.append(first if first != END else 0)
    at = 1
    kind = r.randrange(4)
    while at < 64:
        if kind == 0:  # every coefficient
            run = 0
        elif kind == 1:
            run = min(int(r.expovariate(0.2)), 63)
        else:
            run = r.choice((0, 0, 1, 2, r.randint(0, 63)))
        value = r.getrandbits(10) if r.random() < 0.4 else r.randint(-20, 20) & 0x3FF
        if r.random() < 0.05 and kind != 0:
            halves.append(END)
            break
        halves.append(run << 10 | value)
        at += run + 1
    return halves


def script(name: str, depths: tuple[int, ...], block, any_table: bool) -> Script:
    s = Script(name)
    r = s.random
    for turn in range(4):
        scale = cosines()
        if any_table and turn % 2:
            scale = [r.randint(-0x8000, 0x7FFF) for _ in range(64)]
        limit = 255 if any_table else 60
        s.tables([r.randint(1, limit) for _ in range(64)], [r.randint(1, limit) for _ in range(64)], scale)
        for depth in depths:
            for flags in ((0, 1, 2, 3) if depth == 3 else (0, 2)):
                count = 2 * 6 if depth >= 2 else 8
                s.picture(depth, flags, [half for _ in range(count) for half in block(r)])
    return s


def main() -> None:
    folder = Path(sys.argv[1])
    script("mdec_colour", (2, 3), plausible, False).write(folder)
    script("mdec_colour_wild", (2, 3), wild, True).write(folder)
    script("mdec_mono", (0, 1), plausible, False).write(folder)
    script("mdec_mono_wild", (0, 1), wild, True).write(folder)


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    main()
