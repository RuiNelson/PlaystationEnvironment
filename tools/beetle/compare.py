#!/usr/bin/env python3
"""Runs PS1 programs on Beetle PSX and on this library, and compares pictures or sound.

    compare.py --beetle BUILD/beetle_run --ours BUILD/playstation_environment_run_program PROGRAM.exe...

Beetle boots through a BIOS and this library does not, so the same frame has
another number on each. A picture is taken from Beetle at one frame, and has to
be among the first ones the library shows. With --keep the pictures of programs
that differ are left in a folder: beetle.png and ours.png, the closest one.

With --sound it compares what was heard instead, from the first sound on, for as
long as both have it. That works for programs that start their sounds once, or at
fixed times. Beetle's is at 3/4 of the volume, and so is this library's here.

An interlaced program that moves things every field shows different positions on
the even lines depending on the field it started in, so a second start, half a
field later, is tried when the first does not match.
"""

from __future__ import annotations

import argparse
import struct
import subprocess
import sys
import tempfile
import zlib
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path


def read_png(path: Path) -> tuple[int, int, bytes]:
    """The RGB pixels of a PNG as beetle_run writes them: 8 bits, no filters."""
    data = path.read_bytes()
    width, height = struct.unpack(">II", data[16:24])
    at, body = 8, b""
    while at < len(data):
        size = struct.unpack(">I", data[at : at + 4])[0]
        if data[at + 4 : at + 8] == b"IDAT":
            body += data[at + 8 : at + 8 + size]
        at += size + 12
    rows, stride = zlib.decompress(body), width * 3 + 1
    return width, height, b"".join(rows[y * stride + 1 : (y + 1) * stride] for y in range(height))


def heard(path: Path, quieter: bool) -> list[tuple[int, int]]:
    """The samples of a stereo WAV after its silence."""
    data = path.read_bytes()[44:]
    samples = [(left, right) for left, right in struct.iter_unpack("<hh", data)]
    start = next((at for at, sample in enumerate(samples) if sample != (0, 0)), len(samples))
    return [((left * 3 + 2) >> 2, (right * 3 + 2) >> 2) if quieter else (left, right) for left, right in samples[start:]]


def compare_sound(program: Path, ours: Path, beetle: Path, seconds: float) -> bool:
    theirs, mine = heard(beetle, False), heard(ours, True)
    length = min(len(theirs), len(mine), int(seconds * 44100))
    differ = [at for at in range(length) if theirs[at] != mine[at]]
    enough = length >= 4410
    same = enough and not differ
    detail = f"{length} samples" + (f", {len(differ)} differ, the first is number {differ[0]}" if differ else "")
    print(f"{program.stem}: {'the same sound' if same else 'DIFFERENT sound'} ({detail if enough else 'nearly none: ' + detail})")
    return same


def compare(program: Path, arguments: argparse.Namespace) -> bool:
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        if arguments.keep:
            work = arguments.keep / program.stem
            work.mkdir(parents=True, exist_ok=True)
        analog = ["--analog"] if arguments.analog else []
        beetle = [*analog, "--option", "beetle_psx_analog_toggle=enabled", "--pad", f"0:{arguments.pad}"]
        run = subprocess.run([str(arguments.beetle), "--frames", str(arguments.frame), "--output", str(work),
                              *beetle, str(program)], capture_output=True, text=True)
        if run.returncode != 0:
            print(f"{program.stem}: Beetle failed\n{run.stderr}")
            return False
        if arguments.sound:
            (work / "sound.wav").replace(work / "beetle.wav")
            run = subprocess.run([str(arguments.ours), str(program), "--frames", str(arguments.frame), "--sound",
                                  str(work / "ours.wav"), *analog, "--pad", arguments.pad], capture_output=True, text=True)
            if run.returncode != 0:
                print(f"{program.stem}: failed\n{run.stdout}{run.stderr}")
                return False
            return compare_sound(program, work / "ours.wav", work / "beetle.wav", arguments.seconds)
        width, height, pixels = read_png(work / "picture.png")
        (work / "picture.png").replace(work / "beetle.png")
        wanted = work / "wanted.rgb"
        wanted.write_bytes(struct.pack("<II", width, height) + bytes(byte >> 3 for byte in pixels))
        for delay in ("0", "283000"):
            run = subprocess.run([str(arguments.ours), str(program), "--frames", str(arguments.frame + 60), "--find",
                                  str(wanted), "--picture", str(work / "ours.png"), "--delay", delay, *analog,
                                  "--pad", arguments.pad],
                                 capture_output=True, text=True)
            same = run.returncode == 0
            if same:
                break
        last = (run.stdout.strip().splitlines() or [run.stderr.strip()])[-1]
        print(f"{program.stem}: {'the same' if same else 'DIFFERENT'} ({last})")
        return same


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("programs", nargs="+", type=Path)
    parser.add_argument("--beetle", required=True, type=Path, help="the beetle_run executable")
    parser.add_argument("--ours", required=True, type=Path, help="the run_program executable")
    parser.add_argument("--frame", type=int, default=200, help="which of Beetle's frames to look for (default 200)")
    parser.add_argument("--sound", action="store_true", help="compare the sound of the first frames instead")
    parser.add_argument("--seconds", type=float, default=3600, help="how much of the sound to compare")
    parser.add_argument("--analog", action="store_true", help="a DualShock in port 0 instead of a digital pad")
    parser.add_argument("--pad", default="none", help="buttons held in port 0, and sticks: cross+up:1,0,0,0")
    parser.add_argument("--keep", type=Path, help="leave the pictures in this folder")
    arguments = parser.parse_args()
    with ThreadPoolExecutor(4) as pool:
        results = list(pool.map(lambda program: compare(program, arguments), arguments.programs))
    if not all(results):
        sys.exit(1)


if __name__ == "__main__":
    main()
