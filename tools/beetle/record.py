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
    gp0 02FFFFFF 00000000 00100010   send a packet to the GPU once it takes commands
    image 0 0 40 20 = 1A2B3C4D       read VRAM back: x, y, width, height (hex); the
                                     CRC-32 of its pixels is recorded
    gte 0180001 1 200 = 1A2B3C4D     run a GTE command on 200h made-up register
                                     states from seed 1 on; a hash of all the
                                     registers after each is recorded
    pad 0 0142000000 = FF415AFFFF    send bytes to controller port 0 or 1 as the
                                     kernel does. The replies are recorded; fewer
                                     when the pad stopped asking for more
    plugged analog cross+up 1,0,0,-1 what is in port 0, for the whole script: a
                                     digital or an analog pad, the buttons held
                                     (or none) and the sticks. Digital otherwise
    card                             there is a new, formatted memory card in slot 0 for the
                                     whole script. "pad 0 8152..." talks to it
    sram 1000 0102AABB...            write to sound RAM, an even number of bytes
    sread 1000 40 = 1A2B3C4D         read 40h halfwords of it back, by DMA: a multiple
                                     of 20h. Their CRC-32 is recorded
    noise = 1A2B                     what the SPU's noise generator puts out, which the
                                     test then goes on from. Do this first: it uses
                                     voice 1 and turns the SPU on
    disc                             start from the tests' disc, for the whole script
                                     (tests/support/TestDisc.hpp; needs --disc)
    cd 1402 = 3:020014               send a command to the disc drive, with its
                                     parameters. The interrupt and answer are recorded
    cd 1A 2 = 3:02 2:0200200053434541    the same for a command that answers twice.
                                     "-" stands for an interrupt that does not come
    cdread 80 000200 4 = 1A2B3C4D    read 4 sectors from 00:02:00 on in mode 80h; the
                                     CRC-32 of what was read is recorded
    mdec 3C000010 60 AB12... = 1A2B3C4D   send the MDEC a command and its data, in bytes, a
                                     multiple of 40h, by DMA. 60h words, a multiple
                                     of 20h, come out; their CRC-32 is recorded.
                                     With 0 for none there is no result
    listen 4000 = 1A2B3C4D           4000h samples of the finished sound, from the
                                     first that is not silent in the whole script,
                                     as Beetle gives them: at 3/4 of the volume.
                                     Their CRC-32 is recorded. Once a script

Scripts are updated in place. The C++ tests replay the same files on this
library's hardware and compare the reads (tests/support/RegisterScript.hpp).
With --check nothing is written, and a changed result is an error. With --dump
the images are also written out as SCRIPT-LINE.ppm, to look at or to compare
with the ones a test writes to $IMAGE_DUMP_DIR; sound, sound RAM and what the MDEC
gave as SCRIPT-LINE.raw, 16 bits a sample.
"""

from __future__ import annotations

import argparse
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
TEXT_BASE = 0x80010000
SCRIPT_BASE = 0x80080000
RESULT_BASE = 0x100000  # RAM offset
MAX_SCRIPT = 0x80100000 - SCRIPT_BASE - 16
MAX_RESULTS = (0x1F0000 - RESULT_BASE) // 4
DONE = 0x454E4F44
CODES = {"end": 0, "w8": 1, "w16": 2, "w32": 3, "r8": 4, "r16": 5, "r32": 6, "wait": 7, "until": 8, "gp0": 9, "image": 10, "gte": 11, "pad": 12,
         "sram": 13, "sread": 14, "noise": 15, "cd": 16, "cdread": 17, "mdec": 18}
CD_ANSWER_WORDS = 6
READ = re.compile(
    r"^(?P<op>r8|r16|r32)\s+(?P<address>[0-9A-Fa-f]+)"
    r"(?:\s+mask\s+(?P<mask>[0-9A-Fa-f]+))?"
    r"(?:\s+within\s+(?P<within>[0-9A-Fa-f]+))?"
    r"(?:\s*=\s*(?P<value>[0-9A-Fa-f]+))?$"
)
IMAGE = re.compile(
    r"^image\s+(?P<x>[0-9A-Fa-f]+)\s+(?P<y>[0-9A-Fa-f]+)\s+(?P<w>[0-9A-Fa-f]+)\s+(?P<h>[0-9A-Fa-f]+)"
    r"(?:\s*=\s*(?P<value>[0-9A-Fa-f]+))?$"
)
GTE = re.compile(
    r"^gte\s+(?P<command>[0-9A-Fa-f]+)\s+(?P<seed>[0-9A-Fa-f]+)\s+(?P<count>[0-9A-Fa-f]+)"
    r"(?:\s*=\s*(?P<value>[0-9A-Fa-f]+))?$"
)
SREAD = re.compile(r"^sread\s+(?P<address>[0-9A-Fa-f]+)\s+(?P<count>[0-9A-Fa-f]+)(?:\s*=\s*(?P<value>[0-9A-Fa-f]+))?$")
NOISE = re.compile(r"^noise(?:\s*=\s*(?P<value>[0-9A-Fa-f]+))?$")
CD = re.compile(r"^cd\s+(?P<bytes>(?:[0-9A-Fa-f]{2})+)(?:\s+(?P<count>[0-9]+))?(?:\s*=\s*(?P<value>[-0-9A-Fa-f: ]+))?$")
CDREAD = re.compile(
    r"^cdread\s+(?P<mode>[0-9A-Fa-f]{2})\s+(?P<time>[0-9A-Fa-f]{6})\s+(?P<count>[0-9A-Fa-f]+)"
    r"(?:\s*=\s*(?P<value>[0-9A-Fa-f]+))?$"
)
MDEC = re.compile(
    r"^mdec\s+(?P<command>[0-9A-Fa-f]+)\s+(?P<count>[0-9A-Fa-f]+)\s+(?P<bytes>(?:[0-9A-Fa-f]{2})+)"
    r"(?:\s*=\s*(?P<value>[0-9A-Fa-f]+))?$"
)
LISTEN = re.compile(r"^listen\s+(?P<count>[0-9A-Fa-f]+)(?:\s*=\s*(?P<value>[0-9A-Fa-f]+))?$")
PAD = re.compile(r"^pad\s+(?P<port>[01])\s+(?P<bytes>(?:[0-9A-Fa-f]{2})+)(?:\s*=\s*(?P<value>[0-9A-Fa-f]*))?$")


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


def parse(path: Path) -> tuple[list[str], bytes, list[tuple[int, re.Match[str]]], list[str]]:
    lines = path.read_text().splitlines()
    program, reads, options = b"", [], []
    for index, line in enumerate(lines):
        text = line.split("#", 1)[0].strip()
        if not text:
            continue
        fields = text.split()
        try:
            if match := READ.match(text):
                operation = (CODES[match["op"]], int(match["address"], 16), 0, 0)
                reads.append((index, match))
            elif match := IMAGE.match(text):
                x, y, width, height = (int(match[name], 16) for name in "xywh")
                operation = (CODES["image"], y << 16 | x, height << 16 | width, 0)
                reads.append((index, match))
            elif match := SREAD.match(text):
                if int(match["count"], 16) % 32:
                    raise ValueError
                operation = (CODES["sread"], int(match["address"], 16), int(match["count"], 16), 0)
                reads.append((index, match))
            elif match := NOISE.match(text):
                operation = (CODES["noise"], 0, 0, 0)
                reads.append((index, match))
            elif match := CD.match(text):
                sent = bytes.fromhex(match["bytes"])
                operation = (CODES["cd"], 0, len(sent), int(match["count"] or 1), *sent, *[0] * (-len(sent) % 4))
                reads.append((index, match))
            elif match := CDREAD.match(text):
                operation = (CODES["cdread"], *(int(match[name], 16) for name in ("mode", "time", "count")))
                reads.append((index, match))
            elif match := MDEC.match(text):
                sent, wanted = bytes.fromhex(match["bytes"]), int(match["count"], 16)
                if len(sent) % 64 or wanted % 32:
                    raise ValueError
                words = struct.unpack(f"<{len(sent) // 4}I", sent)
                operation = (CODES["mdec"], int(match["command"], 16), len(words), wanted, *words)
                if wanted:
                    reads.append((index, match))
            elif fields == ["card"]:
                continue  # Beetle always has it
            elif fields == ["disc"]:
                options += ["disc"]
                continue
            elif match := LISTEN.match(text):
                reads.append((index, match))
                continue
            elif fields[0] == "sram" and len(fields) == 3:
                data = bytes.fromhex(fields[2])
                halves = struct.unpack(f"<{len(data) // 2}H", data)
                operation = (CODES["sram"], int(fields[1], 16), len(halves), 0, *halves, *[0] * (-len(halves) % 4))
            elif match := PAD.match(text):
                sent = bytes.fromhex(match["bytes"])
                operation = (CODES["pad"], int(match["port"]), len(sent), 0, *sent, *[0] * (-len(sent) % 4))
                reads.append((index, match))
            elif fields[0] == "plugged" and 2 <= len(fields) <= 4 and fields[1] in ("digital", "analog"):
                options = ["--analog", "--option", "beetle_psx_analog_toggle=enabled"] if fields[1] == "analog" else []
                if len(fields) > 2:
                    options += ["--pad", ":".join(["0", *fields[2:]])]
                continue
            elif match := GTE.match(text):
                operation = (CODES["gte"], *(int(match[name], 16) for name in ("command", "seed", "count")))
                reads.append((index, match))
            elif fields[0] in ("w8", "w16", "w32") and len(fields) == 3:
                operation = (CODES[fields[0]], int(fields[1], 16), int(fields[2], 16), 0)
            elif fields[0] == "wait" and len(fields) == 2:
                operation = (CODES["wait"], 0, int(fields[1], 16), 0)
            elif fields[0] == "until" and len(fields) == 4:
                operation = (CODES["until"], int(fields[1], 16), int(fields[3], 16), int(fields[2], 16))
            elif fields[0] == "gp0" and len(fields) > 1:
                words = [int(field, 16) for field in fields[1:]]
                operation = (CODES["gp0"], 0, len(words), 0, *words, *[0] * (-len(words) % 4))
            else:
                raise ValueError
        except (ValueError, struct.error):
            sys.exit(f"{path}:{index + 1}: cannot read: {line}")
        program += struct.pack(f"<{len(operation)}I", *operation)
    if len(program) > MAX_SCRIPT or sum(result_words(match) for _, match in reads) > MAX_RESULTS:
        sys.exit(f"{path}: too long; split it")
    return lines, program, reads, options


def result_words(match: re.Match[str]) -> int:
    if match.re is PAD:
        return 1 + len(match["bytes"]) // 2
    if match.re is LISTEN:
        return 0
    if match.re is CD:
        return CD_ANSWER_WORDS * int(match["count"] or 1)
    if match.re is CDREAD:
        return int(match["count"], 16) * (0x249 if int(match["mode"], 16) & 0x20 else 0x200)
    if match.re is SREAD:
        return int(match["count"], 16) // 2
    if match.re is MDEC:
        return int(match["count"], 16)
    return (int(match["w"], 16) * int(match["h"], 16) + 1) // 2 if match.re is IMAGE else 1


def write_ppm(path: Path, width: int, pixels: bytes) -> None:
    halves = struct.unpack(f"<{len(pixels) // 2}H", pixels)
    rgb = bytes(channel for half in halves for channel in
                ((half & 31) * 8 + (half >> 15), (half >> 5 & 31) * 8, (half >> 10 & 31) * 8))
    path.write_bytes(b"P6 %d %d 255\n" % (width, len(halves) // width) + rgb)


def sound_from(path: Path, count: int) -> bytes:
    """The first `count` samples of a stereo WAV after its silence."""
    data = path.read_bytes()[44:]
    start = next((at for at in range(0, len(data), 4) if data[at : at + 4] != bytes(4)), len(data))
    return data[start : start + 4 * count]


def executable(player: bytes, script: bytes) -> bytes:
    body = player.ljust(SCRIPT_BASE - TEXT_BASE, b"\0")
    body += script + bytes(16)
    body += bytes(-len(body) % 0x800)
    header = bytearray(0x800)
    header[:8] = b"PS-X EXE"
    struct.pack_into("<I", header, 0x10, TEXT_BASE)
    struct.pack_into("<2I", header, 0x18, TEXT_BASE, len(body))
    struct.pack_into("<I", header, 0x30, 0x801FFFF0)
    return bytes(header) + body


def cd_answers(words: tuple[int, ...]) -> str:
    answers = []
    for at in range(0, len(words), CD_ANSWER_WORDS):
        kind, length, *data = words[at : at + CD_ANSWER_WORDS]
        answers.append(f"{kind}:{struct.pack('<4I', *data)[:length].hex().upper()}" if kind else "-")
    return " ".join(answers)


def record(path: Path, runner: Path, player: bytes, work: Path, check: bool,
           dump: Path | None, disc: Path | None) -> bool:
    lines, script, reads, options = parse(path)
    program = work / (path.stem + ".exe")
    program.write_bytes(executable(player, script))
    output = work / path.stem
    if "disc" in options:
        options.remove("disc")
        if not disc:
            sys.exit(f"{path}: needs --disc")
        subprocess.run([str(disc), str(work / f"{path.stem}-disc"), str(program)], check=True, capture_output=True)
        program = work / f"{path.stem}-disc/test.cue"
    run = subprocess.run(
        [str(runner), "--frames", "1800", "--until", f"{RESULT_BASE:#x}={DONE:#x}", "--output", str(output),
         "--option", "beetle_psx_spu_silent_voice=disabled", *options, str(program)],
        capture_output=True, text=True,
    )
    if run.returncode != 0:
        sys.exit(f"{path}: Beetle did not finish the script\n{run.stdout}{run.stderr}")
    ram = (output / "ram.bin").read_bytes()
    count = struct.unpack_from("<I", ram, RESULT_BASE + 4)[0]
    if count != sum(result_words(match) for _, match in reads):
        sys.exit(f"{path}: {count} results do not fit the {len(reads)} reads")

    changed = False
    at = RESULT_BASE + 8
    for index, match in reads:
        within = 0
        if match.re in (PAD, CD):
            if match.re is CD:
                reply = cd_answers(struct.unpack_from(f"<{result_words(match)}I", ram, at))
            else:
                count = struct.unpack_from("<I", ram, at)[0]
                reply = "".join(f"{word:02X}" for word in struct.unpack_from(f"<{count}I", ram, at + 4))
            at += 4 * result_words(match)
            if match["value"] != reply:
                if check and match["value"] is not None:
                    print(f"{path}:{index + 1}: recorded {match['value']}, now {reply}")
                changed = True
                code, hash_, comment = lines[index].partition("#")
                lines[index] = f"{code.split('=')[0].rstrip()} = {reply}" + (f"  {hash_}{comment}" if hash_ else "")
            continue
        if match.re is IMAGE:
            width, height = int(match["w"], 16), int(match["h"], 16)
            pixels = ram[at : at + 2 * width * height]
            value = zlib.crc32(pixels)
            if dump:
                write_ppm(dump / f"{path.stem}-{index + 1}.ppm", width, pixels)
        elif match.re in (LISTEN, SREAD, CDREAD, MDEC):
            count = 2 * result_words(match) if match.re in (CDREAD, MDEC) else int(match["count"], 16)
            data = sound_from(output / "sound.wav", count) if match.re is LISTEN else ram[at : at + 2 * count]
            if match.re is LISTEN and len(data) != 4 * count:
                sys.exit(f"{path}:{index + 1}: only {len(data) // 4} samples after the first sound")
            value = zlib.crc32(data)
            if dump:
                (dump / f"{path.stem}-{index + 1}.raw").write_bytes(data)
        elif match.re in (GTE, NOISE):
            value = struct.unpack_from("<I", ram, at)[0]
        else:
            value = struct.unpack_from("<I", ram, at)[0] & int(match["mask"] or "FFFFFFFF", 16)
            within = int(match["within"] or "0", 16)
        at += 4 * result_words(match)
        if match["value"] is not None:
            old = int(match["value"], 16)
            if abs(old - value) <= within:
                continue  # as good as before: keep the file as it is
            if check:
                print(f"{path}:{index + 1}: recorded {old:X}, now {value:X}")
        changed = True
        digits = 4 if match.re is NOISE else 8 if match.re is not READ else {"r8": 2, "r16": 4, "r32": 8}[match["op"]]
        code, hash_, comment = lines[index].partition("#")
        lines[index] = f"{code.split('=')[0].rstrip()} = {value:0{digits}X}" + (f"  {hash_}{comment}" if hash_ else "")
    if changed and not check:
        path.write_text("\n".join(lines) + "\n")
    print(f"{path}: {len(reads)} reads, {'changed' if changed else 'unchanged'}")
    return changed


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("scripts", nargs="+", type=Path)
    parser.add_argument("--runner", required=True, type=Path, help="the beetle_run executable")
    parser.add_argument("--disc", type=Path, help="the playstation_environment_test_disc executable")
    parser.add_argument("--check", action="store_true", help="compare only; write nothing")
    parser.add_argument("--dump", type=Path, help="write the images to this folder")
    arguments = parser.parse_args()
    if arguments.dump:
        arguments.dump.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        player = build_player(work)
        changed = [record(path, arguments.runner.resolve(), player, work, arguments.check, arguments.dump,
                          arguments.disc)
                   for path in arguments.scripts]
    if arguments.check and any(changed):
        sys.exit(1)


if __name__ == "__main__":
    main()
