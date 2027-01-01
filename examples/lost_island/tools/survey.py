"""What the game costs a console, everywhere. The console's program measures it when a disc has a file
SETTINGS.BIN whose last word is an hour (2 is the morning, 5 the night), and leaves a table in its memory:

    beetle_run --frames 90000 --until 0x801FFF88=0x454E4421 --output out lost_island.cue
    python3 tools/survey.py out/ram.bin [MAP.ppm]

The map shows the dearest direction of each place, from green to red; white is too late.
"""

from __future__ import annotations

import struct
import sys

FIELD = 263


def main() -> None:
    ram = open(sys.argv[1], "rb").read()
    mark, _, pictures, late, at = struct.unpack_from("<5I", ram, 0x1FFF88)
    if mark != 0x454E4421:
        sys.exit("the survey did not come to its end")
    _, count = struct.unpack_from("<2I", ram, at)
    samples = [struct.unpack_from("<2h3H2B", ram, at + 8 + i * 12) for i in range(count)]
    print(f"{count} views from {len({s[:2] for s in samples})} places; {pictures} pictures, {late} fields late in all")
    for name, column in (("cpu", 2), ("gpu", 3)):
        values = sorted(s[column] * 100 / (2 * FIELD) for s in samples)
        print(f"{name}: half of them under {values[count // 2]:.0f}%, 99 of 100 under {values[count * 99 // 100]:.0f}%, all under {values[-1]:.0f}%; "
              f"{sum(v > 100 for v in values)} over 100%")
    print("the dearest:")
    for x, z, cpu, gpu, faces, direction, behind in sorted(samples, key=lambda s: -max(s[2], s[3]))[:12]:
        print(f"  {x:5} {z:5} looking {direction * 45:3}: cpu {cpu * 100 // (2 * FIELD):3}%  gpu {gpu * 100 // (2 * FIELD):3}%  {faces} faces, {behind} late")
    print("late:", sum(s[6] > 0 for s in samples), "views")
    if len(sys.argv) > 2:
        worst: dict[tuple[int, int], tuple[int, int]] = {}
        for x, z, cpu, gpu, _, _, behind in samples:
            old = worst.get((x, z), (0, 0))
            worst[x, z] = (max(old[0], cpu, gpu), max(old[1], behind))
        xs, zs = sorted({x for x, _ in worst}), sorted({z for _, z in worst}, reverse=True)
        size, rows = 12, []
        for z in zs:
            row = b""
            for x in xs:
                cost, behind = worst.get((x, z), (None, 0))
                if cost is None:
                    color = (40, 40, 60)
                elif behind:
                    color = (255, 255, 255)
                else:
                    part = min(max(cost / (2 * FIELD) * 2 - 1, 0), 1)
                    color = (int(255 * min(2 * part, 1)), int(255 * min(2 - 2 * part, 1)), 0)
                row += bytes(color) * size
            rows += [row] * size
        with open(sys.argv[2], "wb") as file:
            file.write(b"P6 %d %d 255\n" % (len(xs) * size, len(rows)) + b"".join(rows))


if __name__ == "__main__":
    main()
