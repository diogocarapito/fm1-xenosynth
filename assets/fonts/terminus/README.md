# Terminus (FM-1 Xenosynth's UI font)

Terminus Font 4.49.1 by Dimitar Toshkov Zhekov, SIL Open Font License 1.1 (`OFL.txt`; Reserved Font Name
"Terminus Font"). Source: the upstream release, <https://terminus-font.sourceforge.net/>
(`terminus-font-4.49.1.tar.gz`, SHA-256 `d961c1b781627bf417f9b340693d64fc219e0113ad3a3af1a3424c7aa373ef79`).

Three of its BDF bitmaps, unmodified, compressed with `gzip -n -9`:

| File | Size | Used for | SHA-256 of the `.bdf` |
| --- | --- | --- | --- |
| `ter-u12n.bdf.gz` | 6x12 normal | face S (labels), the keycap labels | `9e942cad8173fddf34fc8a784e9ec6d2d4cfb8b82363faf65f43b236fe2f5a99` |
| `ter-u16b.bdf.gz` | 8x16 bold | face M (values, headers) | `92861fecd6f94c5ecc764fc43df5a69eb000ae13a75f652c6525db0495274f0a` |
| `ter-u32b.bdf.gz` | 16x32 bold | face L (big numerals, titles) | `f6295e92ebbf95afbb6274f4621608d255c1287ec90d3fefbc50f077bf09dab4` |

`tools/gen_aa_font.py --preset terminus` and `tools/gen_aa_keycaps.py --terminus` copy their glyphs into the
firmware's tables (`tools/bdf_raster.py`) at their native size: every pixel is ink or not, nothing is scaled.
