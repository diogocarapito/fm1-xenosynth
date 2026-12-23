# SPDX-License-Identifier: GPL-3.0-only
"""FM-1 Xenosynth: a BDF bitmap font -> the glyph tables of gen_aa_font.py (the same dict as aa_raster.raster_font).

A bitmap font is drawn at its native pixel size, so nothing is scaled or filtered: every pixel is ink (alpha 15) or
not (0), the advance is a whole number of pixels (one phase, no kerning) and the text stays as crisp as the font's
author drew it. Used for Terminus (assets/fonts/terminus, SIL OFL 1.1), the Xenosynth's UI font.

The line box: line_h / line_asc set the face's height and baseline (None = the font's own). Giving a face the line
of the face it stands in for keeps every layout's baselines where they were.
"""
import gzip
from pathlib import Path

import aa_raster as ar


def read_bdf(path):
    """path (.bdf or .bdf.gz) -> (ascent, descent, {codepoint: (dwidth, bbx w, h, xoff, yoff, [row ints])})"""
    p = Path(path)
    raw = gzip.decompress(p.read_bytes()) if p.suffix == ".gz" else p.read_bytes()
    asc = desc = None
    glyphs, cur, rows = {}, None, None
    for line in raw.decode("ascii").splitlines():
        k, _, v = line.partition(" ")
        if k == "FONT_ASCENT":
            asc = int(v)
        elif k == "FONT_DESCENT":
            desc = int(v)
        elif k == "STARTCHAR":
            cur = {}
        elif k == "ENCODING":
            cur["enc"] = int(v.split()[0])
        elif k == "DWIDTH":
            cur["dw"] = int(v.split()[0])
        elif k == "BBX":
            cur["bbx"] = tuple(int(x) for x in v.split())
        elif k == "BITMAP":
            rows = []
        elif k == "ENDCHAR":
            w, h, xo, yo = cur["bbx"]
            glyphs[cur["enc"]] = (cur["dw"], w, h, xo, yo, rows)
            cur = rows = None
        elif rows is not None:
            w = cur["bbx"][0]
            rows.append(int(line, 16) >> (len(line) * 4 - w))      # a row is padded to whole bytes, MSB first
    if asc is None or desc is None:
        raise SystemExit(f"{path}: no FONT_ASCENT / FONT_DESCENT")
    return asc, desc, glyphs


def raster_bdf(path, chars, line_h=None, line_asc=None):
    """-> dict(h, asc, phases 1, glyphs{ch: (adv16, [(bx, by, bw, bh, bytes)])}, kern {}) like aa_raster.raster_font:
    each glyph trimmed to its ink, 4-bit alpha (0 / 15), by from the top of the line box"""
    fasc, fdesc, font = read_bdf(path)
    asc = fasc if line_asc is None else line_asc
    h = fasc + fdesc if line_h is None else line_h
    glyphs = {}
    for ch in chars:
        if ord(ch) not in font:
            raise SystemExit(f"{path}: no glyph for U+{ord(ch):04X}")
        dw, w, gh, xo, yo, rows = font[ord(ch)]
        ink = [(x, y) for y, r in enumerate(rows) for x in range(w) if r >> (w - 1 - x) & 1]
        if not ink:
            glyphs[ch] = (dw * 16, [(0, 0, 0, 0, b"")])
            continue
        x0, x1 = min(x for x, _ in ink), max(x for x, _ in ink) + 1
        y0, y1 = min(y for _, y in ink), max(y for _, y in ink) + 1
        nib = [15 if rows[y] >> (w - 1 - x) & 1 else 0 for y in range(y0, y1) for x in range(x0, x1)]
        top = asc - (yo + gh) + y0                    # the bitmap's top row in the line box (yo: its bottom vs the baseline)
        assert top >= 0 and top + (y1 - y0) <= max(h, asc + fdesc), f"{ch!r} leaves the line box"
        glyphs[ch] = (dw * 16, [(xo + x0, top, x1 - x0, y1 - y0, ar.pack(nib))])
    return {"h": h, "asc": asc, "glyphs": glyphs, "kern": {}, "px": fasc + fdesc, "phases": 1}
