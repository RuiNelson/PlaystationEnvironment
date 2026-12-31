#!/usr/bin/env python3
"""Runs register scripts on Beetle PSX and records what each read returned.

    record.py --runner BUILD/beetle_run tests/vectors/*.regs

A script is a text file, one operation per line; addresses and values are hex:

    w32 1F8010F0 07654321            write (w8, w16, w32)
    r32 1F8010F0 = 07654321          read (r8, r16, r32); the result is recorded
    r16 1F801100 mask FF = 12        only these bits count
    r16 1F801100 within 20 = 0120    the test may differ by this much (hex)
    wait 200                         about this many CPU cycles (hex)
    until 1F8010A8 01000000 0        poll a word until (word & mask) == value

Scripts are updated in place. The C++ tests replay the same files on this
library's hardware and compare the reads (tests/support/RegisterScript.hpp).
With --check nothing is written, and a changed result is an error.
"""

from __future__ import annotations

import argparse
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
TEXT_BASE = 0x80010000
SCRIPT_BASE = 0x80080000
RESULT_BASE = 0x100000  # RAM offset
MAX_OPERATIONS = (0x80100000 - SCRIPT_BASE) // 16 - 1
DONE = 0x454E4F44
CODES = {"end": 0, "w8": 1, "w16": 2, "w32": 3, "r8": 4, "r16": 5, "r32": 6, "wait": 7, "until": 8}
READ = re.compile(
    r"^(?P<op>r8|r16|r32)\s+(?P<address>[0-9A-Fa-f]+)"
    r"(?:\s+mask\s+(?P<mask>[0-9A-Fa-f]+))?"
    r"(?:\s+within\s+(?P<within>[0-9A-Fa-f]+))?"
    r"(?:\s*=\s*(?P<value>[0-9A-Fa-f]+))?$"
)


def build_player(work: Path) -> bytes:
    prefix = "mipsel-none-elf-"
    gcc = shutil.which(prefix + "gcc") or str(Path.home() / ".local/mipsel-none-elf/bin" / (prefix + "gcc"))
    if not Path(gcc).exists():
        sys.exit("record.py: mipsel-none-elf-gcc not found on PATH")
    elf, binary = work / "player.elf", work / "player.bin"
    subprocess.run(
        [gcc, "-O2", "-march=r3000", "-mabi=32", "-mfp32", "-msoft-float", "-G0", "-mno-abicalls", "-fno-pic",
         "-ffreestanding", "-nostdlib", "-fno-builtin", "-Wall", "-Wextra",
         "-T", str(HERE / "player/player.ld"), str(HERE / "player/player.c"), "-o", str(elf)],
        check=True,
    )
    subprocess.run([gcc[: -len("gcc")] + "objcopy", "-O", "binary", str(elf), str(binary)], check=True)
    return binary.read_bytes()


def parse(path: Path) -> tuple[list[str], list[tuple[int, int, int, int]], list[tuple[int, re.Match[str]]]]:
    lines = path.read_text().splitlines()
    operations, reads = [], []
    for index, line in enumerate(lines):
        text = line.split("#", 1)[0].strip()
        if not text:
            continue
        fields = text.split()
        try:
            if match := READ.match(text):
                operations.append((CODES[match["op"]], int(match["address"], 16), 0, 0))
                reads.append((index, match))
            elif fields[0] in ("w8", "w16", "w32") and len(fields) == 3:
                operations.append((CODES[fields[0]], int(fields[1], 16), int(fields[2], 16), 0))
            elif fields[0] == "wait" and len(fields) == 2:
                operations.append((CODES["wait"], 0, int(fields[1], 16), 0))
            elif fields[0] == "until" and len(fields) == 4:
                operations.append((CODES["until"], int(fields[1], 16), int(fields[3], 16), int(fields[2], 16)))
            else:
                raise ValueError
        except ValueError:
            sys.exit(f"{path}:{index + 1}: cannot read: {line}")
    if len(operations) > MAX_OPERATIONS:
        sys.exit(f"{path}: too many operations")
    return lines, operations, reads


def executable(player: bytes, operations: list[tuple[int, int, int, int]]) -> bytes:
    body = player.ljust(SCRIPT_BASE - TEXT_BASE, b"\0")
    body += b"".join(struct.pack("<4I", *operation) for operation in operations) + bytes(16)
    body += bytes(-len(body) % 0x800)
    header = bytearray(0x800)
    header[:8] = b"PS-X EXE"
    struct.pack_into("<I", header, 0x10, TEXT_BASE)
    struct.pack_into("<2I", header, 0x18, TEXT_BASE, len(body))
    struct.pack_into("<I", header, 0x30, 0x801FFFF0)
    return bytes(header) + body


def record(path: Path, runner: Path, player: bytes, work: Path, check: bool) -> bool:
    lines, operations, reads = parse(path)
    program = work / (path.stem + ".exe")
    program.write_bytes(executable(player, operations))
    output = work / path.stem
    run = subprocess.run(
        [str(runner), "--frames", "1800", "--until", f"{RESULT_BASE:#x}={DONE:#x}", "--output", str(output),
         str(program)],
        capture_output=True, text=True,
    )
    if run.returncode != 0:
        sys.exit(f"{path}: Beetle did not finish the script\n{run.stdout}{run.stderr}")
    ram = (output / "ram.bin").read_bytes()
    count = struct.unpack_from("<I", ram, RESULT_BASE + 4)[0]
    if count != len(reads):
        sys.exit(f"{path}: {count} results for {len(reads)} reads")

    changed = False
    for result, (index, match) in enumerate(reads):
        value = struct.unpack_from("<I", ram, RESULT_BASE + 8 + 4 * result)[0]
        if match["mask"]:
            value &= int(match["mask"], 16)
        if match["value"] is not None:
            old = int(match["value"], 16)
            if abs(old - value) <= int(match["within"] or "0", 16):
                continue  # as good as before: keep the file as it is
            if check:
                print(f"{path}:{index + 1}: recorded {old:X}, now {value:X}")
        changed = True
        width = {"r8": 2, "r16": 4, "r32": 8}[match["op"]]
        code, hash_, comment = lines[index].partition("#")
        lines[index] = f"{code.split('=')[0].rstrip()} = {value:0{width}X}" + (f"  {hash_}{comment}" if hash_ else "")
    if changed and not check:
        path.write_text("\n".join(lines) + "\n")
    print(f"{path}: {len(reads)} reads, {'changed' if changed else 'unchanged'}")
    return changed


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("scripts", nargs="+", type=Path)
    parser.add_argument("--runner", required=True, type=Path, help="the beetle_run executable")
    parser.add_argument("--check", action="store_true", help="compare only; write nothing")
    arguments = parser.parse_args()
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        player = build_player(work)
        changed = [record(path, arguments.runner.resolve(), player, work, arguments.check)
                   for path in arguments.scripts]
    if arguments.check and any(changed):
        sys.exit(1)


if __name__ == "__main__":
    main()
