"""Make the Tab5's fonts: Noto Sans SC at the three sizes its screens use, 4 bits a pixel, with ASCII, accented Latin letters
and every character of GB2312 (6,763 hanzi, and the punctuation and symbols in common Chinese text). They go on its SD card, not into
the firmware.

usage (repo venv):  venv\\Scripts\\python.exe tools\\fonts\\make_tab5_fonts.py [path to NotoSansSC]

Writes tools/fonts/tab5/text_<size>.bin, which `xh.py face` puts on the card (or `xh.py fonts`). A file is what LVGL draws from,
as it lies in memory (lv_font_fmt_txt.h, CONFIG_LV_FONT_FMT_TXT_LARGE), so the Tab5 reads it in one go
(devices/tab5/main/services/fonts.c):
  "XFNT", the line's height and its baseline from the bottom (16 bits each), how many glyphs and how many bytes of bitmaps (32)
  the characters, in order, each less the first (16 bits), filled up to 4 bytes
  a description of each glyph, 16 bytes, one that stands for none before them
  the bitmaps
The font is Noto Sans SC (SIL Open Font License), as Windows installs it (C:\\Windows\\Fonts\\NotoSansSC-VF.ttf) or from
fonts.google.com.
"""

import pathlib
import struct
import sys

import numpy as np
from PIL import ImageFont

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from make_bubble_font import FONT, gb2312  # noqa: E402

OUT = pathlib.Path(__file__).resolve().parent / "tab5"
SIZES = (30, 26, 22)
LINE = 1.5          # a line's height, of the size (the mockup's)


def make(size, chars):
    font = ImageFont.truetype(str(FONT), size, layout_engine=ImageFont.Layout.BASIC)
    font.set_variation_by_axes([400])
    ascent, descent = font.getmetrics()
    none = bytes(font.getmask("\uffff", mode="L"))                      # how it draws what it has not
    chars = [c for c in chars if bytes(font.getmask(c, mode="L")) != none]
    height = round(size * LINE)
    base = round((height - (ascent + descent)) / 2) + descent
    glyphs, bits = [struct.pack("<IIHHhh", 0, 0, 0, 0, 0, 0)], bytearray()
    for c in chars:
        mask, (x, y) = font.getmask2(c, mode="L", anchor="ls")
        w, h = mask.size
        a = np.array(mask, dtype=np.uint8).reshape(h, w) if w and h else np.zeros((0, 0), np.uint8)
        glyphs.append(struct.pack("<IIHHhh", len(bits), round(font.getlength(c) * 16), a.shape[1], a.shape[0], x if a.size else 0,
                                  -(y + h) if a.size else 0))
        four = ((a.astype(np.uint16) * 15 + 127) // 255).astype(np.uint8).ravel()
        if len(four) % 2:
            four = np.append(four, 0)
        bits += (four[0::2] << 4 | four[1::2]).astype(np.uint8).tobytes()
    first = ord(chars[0])
    index = struct.pack(f"<{len(chars)}H", *(ord(c) - first for c in chars))
    index += b"\0" * (-len(index) % 4)
    head = b"XFNT" + struct.pack("<HHII", height, base, len(glyphs), len(bits)) + struct.pack("<I", first)
    OUT.mkdir(exist_ok=True)
    to = OUT / f"text_{size}.bin"
    to.write_bytes(head + index + b"".join(glyphs) + bits)
    print(f"{to.name}: {len(chars)} characters, {to.stat().st_size / 1e6:.1f} MB, a line of {height} px, its baseline {base} up")


def main():
    chars = set(gb2312(range(0xA1, 0xAA))) | set(gb2312(range(0xB0, 0xF8))) | {chr(c) for c in range(0x20, 0x7F)} | \
        {chr(c) for c in range(0xA1, 0x180) if c != 0xAD} | set("…—“”‘’–•→←↑↓✓～")
    for size in SIZES:
        make(size, sorted(chars))


if __name__ == "__main__":
    main()
