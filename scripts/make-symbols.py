#!/usr/bin/env python3
"""Makes src/platform/linux/symbols_font.h, the small icon font that Vein brings for Linux, from Google's Material Symbols (Apache 2.0).

Needed only after a new symbol in src/platform/symbols.blood. Needs the Python packages fonttools and skia-pathops, and the font "MaterialSymbolsRounded" from
https://github.com/google/material-design-icons (folder variablefont):  make-symbols.py FONT.ttf [COPY.ttf]
"""
import io
import re
import sys
from pathlib import Path

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.transformPen import TransformPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.subset import Options, Subsetter
from fontTools.ttLib import TTFont
from fontTools.ttLib.removeOverlaps import removeOverlaps
from fontTools.varLib.instancer import instantiateVariableFont

ROOT = Path(__file__).resolve().parent.parent
FILLED = 0x100000  # The same as in src/platform/symbols.blood
EM = 960
SCALE = 1.15       # Google leaves a wide edge around each icon, the Mac does not
PLAIN_SQUARE = 0xE047


def one_style(source: str, codes: list[int], fill: int) -> TTFont:
    font, keep = TTFont(source), Options()
    keep.layout_features, keep.hinting = [], False
    cut = Subsetter(keep)
    cut.populate(unicodes=codes)
    cut.subset(font)
    return instantiateVariableFont(font, {"FILL": fill, "GRAD": 0, "opsz": 24, "wght": 500})


def main() -> None:
    table = (ROOT / "src/platform/symbols.blood").read_text(encoding="utf-8")
    codes = sorted({int(c, 16) for c in re.findall(r'\("[a-z0-9.]+", 0x[0-9A-F]+, (0x[0-9A-F]+)\)', table)} | {PLAIN_SQUARE})
    glyphs, letters = {".notdef": TTGlyphPen(None).glyph()}, {}
    edge = EM * (1 - SCALE) / 2
    for fill in (0, 1):
        font = one_style(sys.argv[1], codes, fill)
        shapes, names = font.getGlyphSet(), font.getBestCmap()
        for code in codes:
            if code not in names:
                sys.exit(f"the font has no letter {code:X}")
            pen = TTGlyphPen(None)
            shapes[names[code]].draw(TransformPen(pen, (SCALE, 0, 0, SCALE, edge, edge)))
            glyph, name = pen.glyph(), f"u{code:X}" + ("f" if fill else "")
            if fill and glyph == glyphs[f"u{code:X}"]:
                name = f"u{code:X}"  # Looks the same filled
            glyphs[name] = glyph
            letters[code + fill * FILLED] = name
    build = FontBuilder(EM, isTTF=True)
    build.setupGlyphOrder(list(glyphs))
    build.setupCharacterMap(letters)
    build.setupGlyf(glyphs)
    build.setupHorizontalMetrics({n: (EM, getattr(g, "xMin", 0) or 0) for n, g in build.font["glyf"].glyphs.items()})
    # A line is exactly as high as an icon, so the middle of the line is the middle of the icon.
    build.setupHorizontalHeader(ascent=EM, descent=0)
    build.setupOS2(sTypoAscender=EM, sTypoDescender=0, sTypoLineGap=0, usWinAscent=EM, usWinDescent=0, sCapHeight=EM)
    build.setupNameTable({"copyright": "Icons from Material Symbols, Copyright Google LLC. Cut, scaled and joined for Vein.", "familyName": "Vein Symbols",
                          "styleName": "Regular", "licenseDescription": "Apache License, Version 2.0"})
    build.setupPost(keepGlyphNames=False)
    removeOverlaps(build.font)  # Shapes that touch would show a hairline between them.
    build.font["head"].created = build.font["head"].modified = 0
    build.font.recalcTimestamp = False
    out = io.BytesIO()
    build.save(out)
    data = out.getvalue()
    if len(sys.argv) > 2:
        Path(sys.argv[2]).write_bytes(data)
    rows = [",".join(str(b) for b in data[i:i + 50]) + "," for i in range(0, len(data), 50)]
    (ROOT / "src/platform/linux/symbols_font.h").write_text(
        "// Made by scripts/make-symbols.py, not by hand. Icons from Google's Material Symbols, cut, scaled and joined for Vein.\n"
        "// Apache License 2.0, in symbols-licence.txt beside this file.\n"
        "#pragma once\n"
        "static const unsigned char SYMBOLS_FONT[] = {\n" + "\n".join(rows) + "\n};\n", encoding="utf-8", newline="\n")
    print(f"{len(codes)} icons, {len(glyphs) - 1} drawings, {len(data)} bytes")


main()
