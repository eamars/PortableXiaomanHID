"""Make the speech bubble's font: Noto Sans SC at 20 px, 2 bits a pixel (4 shades: half the PSRAM of 16, which her face pack needs), with ASCII and every character of GB2312
(6,763 hanzi, and the punctuation and symbols in common Chinese text).

usage (repo venv):  venv\\Scripts\\python.exe tools\\fonts\\make_bubble_font.py [path to NotoSansSC]

Writes two fonts into devices/face/main/fonts/, with LVGL's lv_font_conv (Node.js; once: npm install --prefix tools\\fonts
lv_font_conv):
  font_bubble_20      ASCII, the punctuation and symbols, and GB2312's 3,755 common hanzi
  font_bubble_20_ext  GB2312's 3,008 less common hanzi; LVGL turns to it for a character the first lacks
Both uncompressed: LVGL decodes compressed glyphs through one shared state, unlocked, and with its two draw threads
two glyphs decoded at once corrupt each other. Uncompressed, one font of them all passes the 1 MB LVGL can index.
The font is Noto Sans SC (SIL Open Font License), as Windows installs it (C:\\Windows\\Fonts\\NotoSansSC-VF.ttf) or
from fonts.google.com.
"""

import json
import pathlib
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
FONT = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else r"C:\Windows\Fonts\NotoSansSC-VF.ttf")
SIZE = 20
BPP = 2
NAME = f"font_bubble_{SIZE}"


def gb2312(rows):
    chars = []
    for hi in rows:
        for lo in range(0xA1, 0xFF):
            try:
                chars.append(bytes([hi, lo]).decode("gb2312"))
            except UnicodeDecodeError:
                pass
    return chars


def convert(name, symbols):
    out = ROOT / "devices" / "face" / "main" / "fonts" / f"{name}.c"
    out.parent.mkdir(parents=True, exist_ok=True)
    args = ["--font", str(FONT), "--size", str(SIZE), "--bpp", str(BPP), "--format", "lvgl", "--no-compress",
            "--symbols", symbols, "--lv-include", "lvgl.h", "--lv-font-name", name, "-o", str(out)]
    args_file = HERE / "args.json"
    args_file.write_text(json.dumps(args, ensure_ascii=False), encoding="utf-8")
    try:
        subprocess.run(["node", str(HERE / "lv_font_conv_file.js"), str(args_file)], check=True, cwd=HERE)
    finally:
        args_file.unlink()
    print(f"{len(symbols)} characters into {out} ({out.stat().st_size // 1024} KB of C)")
    return out


def main():
    # GB2312: rows A1-A9 are punctuation and symbols, B0-D7 the common hanzi (level 1), D8-F7 the rest (level 2)
    common = set(gb2312(range(0xA1, 0xAA))) | set(gb2312(range(0xB0, 0xD8))) | \
        {chr(c) for c in range(0x20, 0x7F)} | set("…—·“”‘’")
    rare = set(gb2312(range(0xD8, 0xF8))) - common
    convert(f"{NAME}_ext", "".join(sorted(rare)))
    main_c = convert(NAME, "".join(sorted(common)))
    text = main_c.read_text(encoding="utf-8")
    assert text.count(".fallback = NULL,") == 1
    text = text.replace(".fallback = NULL,", f".fallback = &{NAME}_ext,")
    guard = f"#ifndef {NAME.upper()}\n"
    assert text.count(guard) == 1
    text = text.replace(guard, f"extern const lv_font_t {NAME}_ext;\n\n" + guard)
    main_c.write_text(text, encoding="utf-8")


if __name__ == "__main__":
    main()
