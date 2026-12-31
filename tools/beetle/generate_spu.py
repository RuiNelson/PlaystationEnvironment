#!/usr/bin/env python3
"""Writes the sound scripts tests/vectors/spu_*.regs: random voices, always the
same ones. Run record.py on them afterwards to fill in the results.

    generate_spu.py tests/vectors [SEED]

A SEED gives other sounds, for a wider check than the tests keep: write them to a
temporary folder, record them, and pass them to the registers test.

Everything is written while nothing sounds, or right after the capture buffers
change halves, which happens every 256 samples and shows in the SPU's status. So
each change falls into the same sample on both sides.
"""

from __future__ import annotations

import random
import sys
from pathlib import Path

SEED = sys.argv[2] if len(sys.argv) > 2 else ""
HEADER = "# Written by tools/beetle/generate_spu.py; the results are Beetle's.\n"
VOICES = 24
HOLD = (0x00FF, 0x1FC0)  # an envelope that opens at once and stays


class Script:
    def __init__(self, name: str) -> None:
        self.name = name
        self.random = random.Random(name + SEED)
        self.lines: list[str] = []
        self.half = 0
        self.samples: list[int] = []
        self.free = 0x1000
        self.write("noise")
        self.reg(0x1AA, 0)  # off: every voice silent
        self.reg(0x1AC, 4)
        for offset in (*range(0x180, 0x188, 2), *range(0x190, 0x19C, 2), 0x1B0, 0x1B2):
            self.reg(offset, 0)
        for voice in range(VOICES):
            self.volume(voice, 0, 0)
            self.reg(voice * 16 + 4, 0)
        self.write("wait 2000")
        self.control = 0xC000
        self.reg(0x1AA, self.control)
        for _ in range(6):
            self.samples.append(self.sample(self.random.randint(4, 16)))

    def write(self, line: str) -> None:
        self.lines.append(line)

    def reg(self, offset: int, value: int) -> None:
        self.write(f"w16 {0x1F801C00 + offset:08X} {value & 0xFFFF:04X}")

    def read(self, offset: int) -> None:
        self.write(f"r16 {0x1F801C00 + offset:08X}")

    def next(self, halves: int = 1) -> None:
        """To the start of the next half of the capture buffers."""
        for _ in range(halves):
            self.half ^= 1
            self.write(f"until 1F801DAC 08000000 {self.half << 27:08X}")

    def settle(self) -> None:
        self.half = 0
        self.write("until 1F801DAC 08000000 08000000")
        self.write("until 1F801DAC 08000000 00000000")

    def sample(self, blocks: int) -> int:
        start = self.free
        loop = self.random.randrange(blocks)
        data = b""
        for block in range(blocks):
            flags = (4 if block == loop else 0) | (self.random.choice((3, 3, 1)) if block == blocks - 1 else 0)
            header = self.random.randint(0, 12) | self.random.randint(0, 4) << 4
            data += bytes((header, flags)) + self.random.randbytes(14)
        for at in range(0, len(data), 64):
            self.write(f"sram {start + at:X} {data[at : at + 64].hex().upper()}")
        self.free += len(data)
        return start

    def volume(self, voice: int, left: int, right: int) -> None:
        self.reg(voice * 16, left)
        self.reg(voice * 16 + 2, right)

    def loudness(self) -> int:
        return self.random.randint(-0x1000, 0x1000) & 0x7FFF

    def voice(self, voice: int, pitch: int | None = None, envelope: tuple[int, int] = HOLD) -> None:
        self.volume(voice, self.loudness(), self.loudness())
        self.reg(voice * 16 + 4, self.random.randint(0x100, 0x3FFF) if pitch is None else pitch)
        self.reg(voice * 16 + 6, self.random.choice(self.samples) // 8)
        self.reg(voice * 16 + 8, envelope[0])
        self.reg(voice * 16 + 10, envelope[1])

    def keys(self, offset: int, voices: int) -> None:
        self.reg(offset, voices & 0xFFFF)
        self.reg(offset + 2, voices >> 16)

    def look(self) -> None:
        """At what software can see of a voice or two."""
        voice = self.random.randrange(VOICES)
        self.next()
        for offset in (voice * 16 + 0xC, voice * 16 + 0xE, 0x200 + voice * 4, 0x202 + voice * 4):
            self.read(offset)

    def finish(self, folder: Path, halves: int) -> None:
        self.next(halves + 2)
        self.write(f"listen {halves * 256:X}")
        (folder / f"{self.name}.regs").write_text(HEADER + "\n".join(self.lines) + "\n")


def samples(folder: Path) -> None:
    s = Script("spu_samples")
    s.reg(0x180, 0x3FFF)
    s.reg(0x182, 0x3FFF)
    for voice in range(VOICES):
        s.voice(voice)
    s.settle()
    s.keys(0x188, 0xFFFFFF)
    for _ in range(8):
        s.look()
        s.next()
        s.reg(s.random.randrange(VOICES) * 16 + 4, s.random.randint(0, 0x3FFF))
        s.next()
        s.keys(0x188, s.random.getrandbits(24) & s.random.getrandbits(24))
    s.next()
    s.read(0x19C)
    s.read(0x19E)
    s.finish(folder, 26)


def envelopes(folder: Path) -> None:
    s = Script("spu_envelopes")
    s.reg(0x180, 0x3000)
    s.reg(0x182, 0x5000)  # negative
    for voice in range(VOICES):
        # Fast enough for something to happen while the test listens.
        attack = s.random.randint(0, 0x3B) << 8 | s.random.getrandbits(1) << 15
        sustain = s.random.randint(0, 0x3F) << 6 | s.random.getrandbits(2) << 14
        release = s.random.randint(0, 0xE) | s.random.getrandbits(1) << 5
        s.voice(voice, envelope=(attack | s.random.getrandbits(8), sustain | release))
    s.settle()
    s.keys(0x188, 0xFFFFFF)
    for turn in range(12):
        s.look()
        s.next()
        s.keys(0x188 if turn % 3 == 2 else 0x18C, s.random.getrandbits(24) & s.random.getrandbits(24))
        s.look()
    s.finish(folder, 36)


def sweeps(folder: Path) -> None:
    s = Script("spu_sweeps")
    s.reg(0x180, 0x3FFF)
    s.reg(0x182, 0x3FFF)
    for voice in range(VOICES):
        s.voice(voice)
    s.settle()
    s.keys(0x188, 0xFFFFFF)
    for turn in range(16):
        s.next()
        for _ in range(2):
            voice, side = s.random.randrange(VOICES), s.random.randrange(2)
            up, exponential = s.random.getrandbits(1), s.random.getrandbits(1)
            # A linear decrease that would step past zero is where psx-spx and
            # Beetle differ, for one sample; steps of 8 from here do not.
            level = s.random.randrange(0, 0x4000, 0x400) if not up and not exponential else s.random.randint(0, 0x3FFF)
            rate = s.random.randint(0x10, 0x3F) & (0x7F if up or exponential else 0x7C)
            if not up and not exponential:
                rate = max(rate, 0x1C)
            negative = s.random.getrandbits(1) if not exponential else 0
            if negative and not up:
                level = s.random.randrange(0, 0x3800, 0x380)  # its steps are of 7
            s.reg(voice * 16 + 2 * side, (-level if negative else level) & 0x7FFF)
            s.next()
            s.reg(voice * 16 + 2 * side, 0x8000 | exponential << 14 | (not up) << 13 | negative << 12 | rate)
            s.next()
            s.read(0x200 + voice * 4 + 2 * side)
        if turn == 8:
            s.reg(0x180, 0xE000 | 0x2A)
            s.reg(0x182, 0xC000 | 0x2A)
            s.next()
            s.read(0x1B8)
            s.read(0x1BA)
    s.finish(folder, 80)


def modulation(folder: Path) -> None:
    s = Script("spu_modulation")
    s.reg(0x180, 0x3FFF)
    s.reg(0x182, 0x2000)
    noise = s.random.getrandbits(24) & s.random.getrandbits(24)
    modulated = s.random.getrandbits(24)
    for voice in range(VOICES):
        # Doubled it stays below 4000h, the most there is for psx-spx; for Beetle
        # that is 3FFFh.
        s.voice(voice, pitch=s.random.randint(0x100, 0x1FFF))
    s.keys(0x190, modulated | 1)
    s.keys(0x194, noise)
    s.settle()
    s.reg(0x1AA, 0xC000 | 0x3C00)  # the fastest noise, from a sample that is known
    s.next()
    s.keys(0x188, 0xFFFFFF)
    for shift in range(10, 15):
        s.look()
        s.next()
        s.reg(0x1AA, 0xC000 | shift << 10)
    s.finish(folder, 24)


def reverb(folder: Path) -> None:
    s = Script("spu_reverb")
    s.reg(0x180, 0x3FFF)
    s.reg(0x182, 0x3FFF)
    base = 0x7F000  # 200h units of 8 bytes
    for voice in range(VOICES):
        s.voice(voice)
    s.reg(0x1A2, base // 8)
    volumes = [s.random.randint(-0x7FFF, 0x7FFF) for _ in range(8)]
    addresses = [s.random.randint(1, 0x1FF) for _ in range(20)]
    registers = [s.random.randint(1, 0x80), s.random.randint(1, 0x80), *volumes, *addresses, 0x7000, -0x6000]
    for index, value in enumerate(registers):
        s.reg(0x1C0 + 2 * index, value)
    s.reg(0x184, 0x3000)
    s.reg(0x186, -0x5000)
    s.keys(0x198, s.random.getrandbits(24))
    s.settle()
    s.reg(0x1A2, base // 8)  # from a sample that is known
    s.reg(0x1AA, 0xC080)
    s.next()
    s.keys(0x188, 0xFFFFFF)
    s.next(20)
    s.keys(0x18C, 0xFFFFFF)
    s.next(8)
    s.reg(0x1AA, 0xC000)  # reads only
    s.next()
    s.write(f"sread {base:X} 800")
    s.finish(folder, 30)


def main() -> None:
    folder = Path(sys.argv[1])
    for script in (samples, envelopes, sweeps, modulation, reverb):
        script(folder)


if __name__ == "__main__":
    main()
