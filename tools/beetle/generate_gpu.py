#!/usr/bin/env python3
"""Writes the drawing scripts tests/vectors/gpu_*.regs: random primitives, always
the same ones. Run record.py on them afterwards to fill in the results.

    generate_gpu.py tests/vectors [SEED]

A SEED gives other primitives, for a wider check than the tests keep: write them
to a temporary folder, record them, and pass them to the registers test.
"""

from __future__ import annotations

import itertools
import random
import sys
from pathlib import Path

SEED = sys.argv[2] if len(sys.argv) > 2 else ""
SIDE = 128  # each picture is SIDE x SIDE pixels at 0,0
HEADER = "# Written by tools/beetle/generate_gpu.py; the results are Beetle's.\n"


class Script:
    def __init__(self, name: str) -> None:
        self.name = name
        self.random = random.Random(name + SEED)
        self.lines: list[str] = []
        self.write("w32 1F801814 00000000")  # reset
        self.area(0, 0, SIDE - 1, SIDE - 1)
        self.offset(0, 0)

    def write(self, line: str) -> None:
        self.lines.append(line)

    def note(self, text: str) -> None:
        self.write(f"\n# {text}")

    def gp0(self, *words: int) -> None:
        self.write("gp0 " + " ".join(f"{word & 0xFFFFFFFF:08X}" for word in words))

    def area(self, left: int, top: int, right: int, bottom: int) -> None:
        self.gp0(0xE3000000 | top << 10 | left)
        self.gp0(0xE4000000 | bottom << 10 | right)

    def offset(self, x: int, y: int) -> None:
        self.gp0(0xE5000000 | (y & 0x7FF) << 11 | x & 0x7FF)

    def mode(self, page: int = 0, blend: int = 0, depth: int = 0, dither: bool = False, flip: int = 0) -> None:
        self.gp0(0xE1000400 | page | blend << 5 | depth << 7 | dither << 9 | flip << 12)

    def clear(self, colour: int = 0) -> None:
        self.gp0(0x02000000 | colour, 0, SIDE << 16 | SIDE)

    def image(self) -> None:
        self.write(f"image 0 0 {SIDE:X} {SIDE:X}")

    def colour(self) -> int:
        return self.random.getrandbits(24)

    def point(self, margin: int = 24) -> int:
        x = self.random.randint(-margin, SIDE + margin)
        y = self.random.randint(-margin, SIDE + margin)
        return (y & 0xFFFF) << 16 | x & 0xFFFF

    def upload(self, x: int, y: int, width: int, height: int, halves: list[int]) -> None:
        halves = halves + [0] * (len(halves) % 2)
        words = [low | high << 16 for low, high in zip(halves[::2], halves[1::2])]
        self.gp0(0xA0000000, y << 16 | x, height << 16 | width, *words)

    def textures(self) -> None:
        """Noise at 512,0 (page 8): 32 x 64 halfwords. Palettes at 512,256 and 512,257."""
        texel = lambda: self.random.choice((0, self.random.getrandbits(16), self.random.getrandbits(15)))
        self.upload(512, 0, 32, 64, [self.random.getrandbits(16) for _ in range(32 * 64)])
        self.upload(512, 256, 256, 1, [texel() for _ in range(256)])
        self.upload(512, 257, 16, 1, [texel() for _ in range(16)])
        self.gp0(0x01000000)

    def background(self) -> None:
        """Something to blend with: shaded, and with the mask bit set here and there."""
        self.clear()
        self.gp0(0x38000000 | self.colour(), 0, self.colour(), SIDE, self.colour(), SIDE << 16, self.colour(),
                 SIDE << 16 | SIDE)
        self.gp0(0xE6000001)
        for _ in range(4):
            self.gp0(0x60000000 | self.colour(), self.point(0), 0x00180030)
        self.gp0(0xE6000000)

    def save(self, folder: Path) -> None:
        (folder / f"{self.name}.regs").write_text(HEADER + "\n".join(self.lines) + "\n")


PALETTE8 = 256 << 6 | 512 >> 4
PALETTE4 = 257 << 6 | 512 >> 4


def polygon(script: Script, code: int, page: int = 8, depth: int = 0, blend: int = 0, small: bool = False) -> None:
    """One polygon; `code` holds the command's flag bits."""
    corners = 4 if code & 8 else 3
    palette = PALETTE4 if depth == 0 else PALETTE8
    widest = (127, 63, 31)[min(depth, 2)]
    if small:
        x, y = script.random.randint(0, SIDE), script.random.randint(0, SIDE)
        points = [((y + script.random.randint(-9, 9)) & 0xFFFF) << 16 | (x + script.random.randint(-9, 9)) & 0xFFFF
                  for _ in range(corners)]
    else:
        points = [script.point() for _ in range(corners)]
    words: list[int] = []
    for corner in range(corners):
        if corner == 0:
            words.append((0x20 | code) << 24 | script.colour())
        elif code & 0x10:
            words.append(script.colour())
        words.append(points[corner])
        if code & 4:
            high = {0: palette, 1: page | blend << 5 | depth << 7}.get(corner, 0)
            words.append(high << 16 | script.random.randint(0, 63) << 8 | script.random.randint(0, widest))
    script.gp0(*words)


def flat() -> Script:
    script = Script("gpu_flat")
    for small in (False, True):
        for quad in (0, 8):
            script.note(f"{'Small' if small else 'Large'} flat {'quads' if quad else 'triangles'}")
            for _ in range(5):
                script.clear()
                for _ in range(24 if small else 4):
                    polygon(script, quad, small=small)
                script.image()
    script.note("Edges on the axes and the diagonals, sharing corners")
    script.clear()
    for index, (a, b, c) in enumerate((((8, 8), (40, 8), (8, 40)), ((40, 8), (8, 40), (40, 40)),
                                       ((60, 8), (76, 40), (92, 8)), ((60, 40), (76, 8), (92, 40)),
                                       ((8, 60), (8, 92), (40, 76)), ((40, 60), (40, 92), (8, 76)),
                                       ((60, 60), (61, 60), (60, 61)), ((70, 60), (70, 60), (70, 90)),
                                       ((80, 60), (120, 61), (80, 62)), ((80, 70), (81, 120), (82, 70)))):
        script.gp0(0x20000000 | 0x112233 * (index + 1) & 0xFFFFFF, *(y << 16 | x for x, y in (a, b, c)))
    script.image()
    script.note("Too large to be drawn: 1023 across and 511 down are the most")
    for width, height in ((1023, 100), (1024, 100), (100, 511), (100, 512)):
        script.clear()
        script.gp0(0x20FFFFFF, 0, width, height << 16)
        script.image()
    script.note("The drawing offset and area")
    script.area(17, 9, 100, 77)
    script.offset(-20, 13)
    script.clear()
    for _ in range(6):
        polygon(script, 0)
    script.image()
    return script


def shaded() -> Script:
    script = Script("gpu_shaded")
    for dither in (False, True):
        script.mode(dither=dither)
        for small in (False, True):
            for quad in (0, 8):
                script.note(f"{'Small' if small else 'Large'} shaded {'quads' if quad else 'triangles'}"
                            f"{', dithered' if dither else ''}")
                for _ in range(3):
                    script.clear()
                    for _ in range(24 if small else 3):
                        polygon(script, 0x10 | quad, small=small)
                    script.image()
    script.mode(dither=True)
    script.note("Dithering leaves flat polygons and rectangles alone")
    script.clear()
    for _ in range(3):
        polygon(script, 0)
    script.gp0(0x60000000 | script.colour(), 0x00100010, 0x00300030)
    script.image()
    return script


def upright() -> Script:
    script = Script("gpu_upright")
    script.note("Two corners in one column, in every order: the slopes start from one of them")
    script.mode()
    for side in (0, 1):
        for order in itertools.permutations(range(3)):
            script.clear()
            for _ in range(6):
                x, y = script.random.randint(0, 70), script.random.randint(0, 60)
                corners = [(x, y), (x, y + script.random.randint(1, 60)),
                           (x + (1, -1)[side] * script.random.randint(3, 60), script.random.randint(0, SIDE))]
                words = [word for corner in order for word in
                         (script.colour(), (corners[corner][1] & 0xFFFF) << 16 | corners[corner][0] & 0xFFFF)]
                script.gp0(0x30000000 | words[0], *words[1:])
            script.image()
    return script


def textured() -> Script:
    script = Script("gpu_textured")
    script.textures()
    for depth in (0, 1, 2):
        for code, name in ((0x05, "raw"), (0x04, "modulated"), (0x14, "modulated and shaded")):
            for dither in (False, True) if code != 0x05 else (False,):
                script.note(f"{(4, 8, 15)[depth]}-bit texture, {name}{', dithered' if dither else ''}")
                script.mode(dither=dither)
                for quad in (0, 8):
                    script.clear(0x402010)
                    for _ in range(3):
                        polygon(script, code | quad, depth=depth)
                    script.image()
    return script


def windows() -> Script:
    script = Script("gpu_windows")
    script.textures()
    script.note("Texture windows, on polygons and rectangles")
    for _ in range(8):
        script.gp0(0xE2000000 | script.random.getrandbits(20))
        script.mode(page=8)
        script.clear()
        polygon(script, 0x0D)
        script.gp0(0x65808080, script.point(0), PALETTE4 << 16 | script.random.getrandbits(14), 0x00300040)
        script.image()
    return script


def rectangles() -> Script:
    script = Script("gpu_rectangles")
    script.textures()
    script.note("Plain, of every size")
    for _ in range(3):
        script.clear()
        for size in range(4):
            for _ in range(3):
                words = [(0x60 | size << 3) << 24 | script.colour(), script.point()]
                if size == 0:
                    words.append(script.random.randint(0, 70) << 16 | script.random.randint(0, 70))
                script.gp0(*words)
        script.image()
    for flip in range(4):
        script.note(f"Textured{', flipped in x' if flip & 1 else ''}{', flipped in y' if flip & 2 else ''}")
        for depth in (0, 1, 2):
            script.mode(page=8, depth=depth, flip=flip, dither=True)
            script.clear(0x402010)
            for size in range(4):
                for raw in (0, 1):
                    palette = PALETTE4 if depth == 0 else PALETTE8
                    words = [(0x64 | size << 3 | raw) << 24 | script.colour(), script.point(),
                             palette << 16 | script.random.getrandbits(6) << 8 | script.random.getrandbits(7)]
                    if size == 0:
                        words.append(script.random.randint(1, 70) << 16 | script.random.randint(1, 70))
                    script.gp0(*words)
            script.image()
    return script


def lines() -> Script:
    script = Script("gpu_lines")
    for dither in (False, True):
        script.mode(dither=dither)
        for code, name in ((0x40, "Flat"), (0x50, "Shaded")):
            script.note(f"{name} lines{', dithered' if dither else ''}")
            for _ in range(3):
                script.clear()
                for _ in range(10):
                    words = [code << 24 | script.colour(), script.point()]
                    if code & 0x10:
                        words.append(script.colour())
                    script.gp0(*words, script.point())
                script.image()
            script.note(f"{name} polylines{', dithered' if dither else ''}")
            script.clear()
            for _ in range(3):
                words = [(code | 8) << 24 | script.colour(), script.point()]
                for _ in range(4):
                    if code & 0x10:
                        words.append(script.colour())
                    words.append(script.point())
                script.gp0(*words, 0x55555555)
            script.image()
    script.note("In all directions from one point, single dots, and lines too long")
    script.mode()
    script.clear()
    for x, y in ((90, 64), (90, 77), (90, 90), (77, 90), (64, 90), (51, 90), (38, 90), (38, 77), (38, 64), (38, 51),
                 (38, 38), (51, 38), (64, 38), (77, 38), (90, 38), (90, 51)):
        script.gp0(0x40000000 | script.colour() | 0x404040, 64 << 16 | 64, y << 16 | x)
    script.gp0(0x40FFFFFF, 0x00080008, 0x00080008)
    script.gp0(0x50FF0000, 0x00080010, 0x0000FF00, 0x00080010)
    script.gp0(0x400000FF, 0x00100000, 0x00100000 | 1024)
    script.gp0(0x4000FF00, 0x00140000, 0x00140000 | 1023)
    script.image()
    return script


def blending() -> Script:
    script = Script("gpu_blending")
    script.textures()
    for blend, name in enumerate(("B/2+F/2", "B+F", "B-F", "B+F/4")):
        script.note(f"{name}: flat, shaded and textured polygons, then rectangles and lines")
        for check in (0, 2):
            script.background()
            script.mode(page=8, blend=blend, dither=True)
            script.gp0(0xE6000000 | check)
            polygon(script, 0x02)
            polygon(script, 0x1A)
            polygon(script, 0x06, depth=2, blend=blend)
            polygon(script, 0x1E, depth=0, blend=blend)
            script.image()
            script.background()
            script.gp0(0xE6000000 | check | 1)
            script.gp0(0x62000000 | script.colour(), script.point(0), 0x00300030)
            script.gp0(0x66000000 | script.colour(), script.point(0), PALETTE4 << 16, 0x00300050)
            script.gp0(0x42000000 | script.colour(), script.point(), script.point())
            script.gp0(0x52000000 | script.colour(), script.point(), script.colour(), script.point())
            script.image()
            script.gp0(0xE6000000)
    return script


def copies() -> Script:
    script = Script("gpu_copies")
    noise = [script.random.getrandbits(16) for _ in range(48 * 40)]
    script.note("Uploads: even and odd sizes, and over the edges of VRAM")
    script.clear()
    script.upload(5, 3, 48, 40, noise)
    script.upload(60, 3, 7, 5, noise[:35])
    script.upload(1020, 508, 12, 9, noise[:108])
    script.image()
    script.write("image 3F0 1F8 10 8")
    script.note("Copies: apart, overlapping both ways, and over the edges")
    script.gp0(0x80000000, 0x00030005, 0x00400040, 0x00280030)
    script.gp0(0x80000000, 0x00400040, 0x00440046, 0x00180021)
    script.gp0(0x80000000, 0x00440046, 0x0040003C, 0x00180021)
    script.gp0(0x80000000, 0x01FC03F8, 0x00600004, 0x000A0010)
    script.image()
    script.note("Fills: rounded to 16 pixels, blind to the mask, the area and the offset")
    script.gp0(0xE6000003)
    script.area(40, 40, 50, 50)
    for corner, size in ((0x00050003, 0x00080001), (0x0010001F, 0x00080011), (0x00200020, 0x00080000),
                         (0x00300020, 0x00000010), (0x01FC03F0, 0x00080020)):
        script.gp0(0x02000000 | script.colour(), corner, size)
    script.image()
    script.note("The mask: checked and set by uploads and copies")
    script.upload(8, 70, 48, 40, noise[::-1])
    script.gp0(0x80000000, 0x00030005, 0x00480040, 0x00200030)
    script.image()
    script.write("image 0 1F8 20 8")
    return script


def main() -> None:
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    for make in (flat, shaded, upright, textured, windows, rectangles, lines, blending, copies):
        make().save(Path(sys.argv[1]))


if __name__ == "__main__":
    main()
