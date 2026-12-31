#!/usr/bin/env python3
"""Makes src/platform/win/icon_data.h from src/platform/win/vein.ico: Vein's icon in the sizes of the taskbar and of Alt+Tab, so that the program needs no resource file.

Needed only after a new vein.ico. Needs nothing but Python:  make-win-icon.py
"""
import struct
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SIZES = [16, 20, 24, 32, 40, 48, 64]


def entries(ico: bytes) -> dict[int, bytes]:
    count = struct.unpack("<3H", ico[:6])[2]
    rows = [struct.unpack("<4B2H2I", ico[6 + 16 * i:22 + 16 * i]) for i in range(count)]
    return {row[0] or 256: ico[row[7]:row[7] + row[6]] for row in rows}


def pixels(png: bytes) -> tuple[int, list[bytearray]]:
    """The rows of a square RGBA picture with 8 bits a colour, which is all that vein.ico holds."""
    at, data, side = 8, b"", 0
    while at < len(png):
        size, kind = struct.unpack(">I4s", png[at:at + 8])
        body = png[at + 8:at + 8 + size]
        if kind == b"IHDR":
            side, high, depth, colour, _, _, laced = struct.unpack(">2I5B", body)
            if (side, depth, colour, laced) != (high, 8, 6, 0):
                sys.exit("vein.ico must hold square RGBA pictures that are not interlaced")
        elif kind == b"IDAT":
            data += body
        at += size + 12
    raw, wide, rows, above = zlib.decompress(data), side * 4, [], bytearray(side * 4)
    for y in range(side):
        way, row = raw[y * (wide + 1)], bytearray(raw[y * (wide + 1) + 1:(y + 1) * (wide + 1)])
        for x in range(wide):
            left, up, corner = row[x - 4] if x > 3 else 0, above[x], above[x - 4] if x > 3 else 0
            guess = left + up - corner
            nearest = min((left, up, corner), key=lambda one: abs(guess - one))
            row[x] = (row[x] + [0, left, up, (left + up) // 2, nearest][way]) & 255
        rows.append(row)
        above = row
    return side, rows


def smaller(side: int, rows: list[bytearray], to: int) -> list[bytearray]:
    """Every new dot is the average of what it covers, weighted by how solid it is."""
    out = []
    for y in range(to):
        line = bytearray()
        for x in range(to):
            total, area = [0.0] * 4, 0.0
            top, bottom, left, right = y * side / to, (y + 1) * side / to, x * side / to, (x + 1) * side / to
            for sy in range(int(top), min(side, int(bottom - 1e-9) + 1)):
                for sx in range(int(left), min(side, int(right - 1e-9) + 1)):
                    part = (min(bottom, sy + 1) - max(top, sy)) * (min(right, sx + 1) - max(left, sx))
                    r, g, b, a = rows[sy][sx * 4:sx * 4 + 4]
                    for i, value in enumerate((r * a, g * a, b * a, a)):
                        total[i] += value * part
                    area += part
            solid = total[3]
            line += bytes([round(c / solid) if solid else 0 for c in total[:3]] + [round(solid / area)])
        out.append(line)
    return out


def packed(rows: list[bytearray]) -> bytes:
    def part(kind: bytes, body: bytes) -> bytes:
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    side = len(rows)
    return (b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">2I5B", side, side, 8, 6, 0, 0, 0))
            + part(b"IDAT", zlib.compress(b"".join(b"\0" + r for r in rows), 9)) + part(b"IEND", b""))


def main() -> None:
    have = entries((ROOT / "src/platform/win/vein.ico").read_bytes())
    side, rows = pixels(have[max(have)])
    data, table = b"", []
    for size in SIZES:
        # What was drawn for a size is better than anything made from a larger one.
        one = have.get(size) or packed(smaller(side, rows, size))
        table.append(f"{{ {size}, {len(data)}, {len(one)} }}")
        data += one
    lines = [", ".join(str(b) for b in data[i:i + 40]) for i in range(0, len(data), 40)]
    text = ("// Vein's icon as PNG pictures, one after the other. Made by scripts/make-win-icon.py from vein.ico; do not change it by hand.\n#pragma once\n\n"
            f"static const struct {{ int side; unsigned at, size; }} icon_sizes[] = {{ {', '.join(table)} }};\n"
            "static const unsigned char icon_bytes[] = {\n    " + ",\n    ".join(lines) + "\n};\n")
    (ROOT / "src/platform/win/icon_data.h").write_text(text, encoding="utf-8")
    print(f"{len(SIZES)} sizes, {len(data)} bytes")


main()
