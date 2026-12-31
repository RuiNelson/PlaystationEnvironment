"""Compresses pictures the way most PS1 games did ("BS", version 2), for the MDEC."""

from __future__ import annotations

import math

import numpy as np

# After a prefix, a few bits choose between these: a run of zeros << 10 | the size of the value after it.
CODES = [("11", [0x0001]), ("011", [0x0401]), ("010", [0x0002, 0x0801]), ("0011", [0x1001, 0x0C01]), ("00101", [0x0003]),
         ("00100", [0x3401, 0x0006, 0x3001, 0x2C01, 0x0C02, 0x0403, 0x0005, 0x2801]), ("0001", [0x1C01, 0x1801, 0x0402, 0x1401]),
         ("00001", [0x0802, 0x2401, 0x0004, 0x2001]), ("0000001", [0x4001, 0x1402, 0x0007, 0x0803, 0x0404, 0x3C01, 0x3801, 0x1002]),
         ("00000001", [0x000B, 0x2002, 0x1003, 0x000A, 0x0804, 0x1C02, 0x5401, 0x5001, 0x0009, 0x4C01, 0x4801, 0x0405, 0x0C03, 0x0008, 0x1802, 0x4401]),
         ("000000001", [0x2802, 0x2402, 0x1403, 0x0C04, 0x0805, 0x0407, 0x0406, 0x000F, 0x000E, 0x000D, 0x000C, 0x6801, 0x6401, 0x6001, 0x5C01, 0x5801]),
         ("0000000001", list(range(0x001F, 0x000F, -1))),
         ("00000000001", list(range(0x0028, 0x001F, -1))[:9] + [0x040E, 0x040D, 0x040C, 0x040B, 0x040A, 0x0409, 0x0408]),
         ("000000000001", [0x0412, 0x0411, 0x0410, 0x040F, 0x1803, 0x4002, 0x3C02, 0x3802, 0x3402, 0x3002, 0x2C02, 0x7C01, 0x7801, 0x7401, 0x7001, 0x6C01])]
QUANTISATION = np.array([2, 16, 19, 22, 26, 27, 29, 34, 16, 16, 22, 24, 27, 29, 34, 37, 19, 22, 26, 27, 29, 34, 34, 38, 22, 22, 26, 27, 29, 34, 37, 40,
                         22, 26, 27, 29, 32, 35, 40, 48, 26, 27, 29, 32, 35, 40, 48, 58, 26, 27, 29, 34, 38, 46, 56, 69, 27, 29, 35, 38, 46, 56, 69, 83])

WORDS: dict[int, str] = {}
for prefix, meanings in CODES:
    extra = (len(meanings) - 1).bit_length()
    for index, meaning in enumerate(meanings):
        WORDS[meaning] = prefix + (format(index, f"0{extra}b") if extra else "")
LENGTH = np.full((64, 512), 22)
for meaning, word in WORDS.items():
    LENGTH[meaning >> 10, meaning & 0x3FF] = len(word) + 1
ZIGZAG = []
for total in range(15):
    for i in range(total + 1):
        y = total - i if total % 2 == 0 else i
        if y < 8 and total - y < 8:
            ZIGZAG.append(y * 8 + total - y)
ZIGZAG = np.array(ZIGZAG)
COSINE = np.array([[(math.sqrt(0.125) if u == 0 else 0.5) * math.cos((2 * x + 1) * u * math.pi / 16) for x in range(8)] for u in range(8)])


def blocks_of(image: np.ndarray) -> np.ndarray:
    """RGB 0 to 1 -> frequencies of blocks in the MDEC's order: down the columns; Cr, Cb, Y1 to Y4."""
    h, w = image.shape[:2]
    rgb = image[:, :, :3] * 255
    light = rgb @ np.array([0.299, 0.587, 0.114])
    chroma = [(rgb[:, :, 0] - light) / 1.402, (rgb[:, :, 2] - light) / 1.772]
    chroma = [c.reshape(h // 2, 2, w // 2, 2).mean((1, 3)) for c in chroma]
    out = []
    for x in range(0, w, 16):
        for y in range(0, h, 16):
            out += [c[y // 2:y // 2 + 8, x // 2:x // 2 + 8] for c in chroma]
            out += [light[y + j:y + j + 8, x + i:x + i + 8] - 128 for j in (0, 8) for i in (0, 8)]
    return (COSINE @ np.array(out) @ COSINE.T).reshape(-1, 64)[:, ZIGZAG]


def compress(image: np.ndarray, limit: int) -> bytes:
    """The best quality that fits into so many bytes."""
    frequencies = blocks_of(image)
    first = np.clip(np.rint(frequencies[:, 0] / 2), -510, 510).astype(int)
    table = QUANTISATION[ZIGZAG]
    for quality in range(1, 64):
        levels = np.clip(np.rint(frequencies[:, 1:] * 8 / (table[1:] * quality)), -510, 510).astype(int)
        block, place = np.nonzero(levels)
        values = levels[block, place]
        before = np.where(np.diff(block, prepend=-1) != 0, -1, np.concatenate([[-1], place[:-1]]))
        runs = place - before - 1
        bits = int(LENGTH[runs, np.abs(values)].sum()) + 12 * len(levels) + 10
        if (bits + 15) // 16 * 2 + 8 + 2 <= limit:
            break
    pieces = []
    at = 0
    ends = np.searchsorted(block, np.arange(len(levels)), side="right")
    for number, end in enumerate(ends):
        pieces.append(format(first[number] & 0x3FF, "010b"))
        for run, value in zip(runs[at:end].tolist(), values[at:end].tolist()):
            word = WORDS.get(run << 10 | abs(value))
            pieces.append(word + ("1" if value < 0 else "0") if word else "000001" + format(run << 10 | value & 0x3FF, "016b"))
        pieces.append("10")
        at = end
    pieces.append("0111111111")
    text = "".join(pieces)
    text += "0" * (-len(text) % 16)
    halves = np.array([int(text[i:i + 16], 2) for i in range(0, len(text), 16)], dtype="<u2")
    size = (len(values) + 2 * len(levels)) // 2 + 1
    size = (size + 31) // 32 * 32
    data = np.array([size, 0x3800, quality, 2], dtype="<u2").tobytes() + halves.tobytes()
    return data + b"\0" * (-len(data) % 4)
