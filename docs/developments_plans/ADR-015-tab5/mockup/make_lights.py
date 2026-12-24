"""The keyboard's two lights (ADR-015): their colour code, each state as the light shows it, into lights.gif.

    venv/Scripts/python.exe docs/developments_plans/ADR-015-tab5/mockup/make_lights.py
"""
import math
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

HERE = Path(__file__).parent
STEP_MS, FRAMES = 100, 40       # 4 s: a whole number of every blink and pulse
STEADY, SLOW, BLINK, FAST, PULSE = "steady", "slow blink", "blink", "fast blink", "breathing"
BLUE, VIOLET, WHITE, YELLOW, RED = (24, 56, 255), (150, 0, 255), (255, 255, 255), (255, 190, 0), (255, 0, 0)
CYAN, ORANGE, GREEN, DARK = (0, 200, 255), (255, 80, 0), (0, 255, 0), None

LEFT = ("Left: her", [
    (RED, STEADY, "Trouble", "her engine did not answer"),
    (YELLOW, BLINK, "She asks you", "a question waits for you"),
    (WHITE, STEADY, "Talking", "her words are coming"),
    (VIOLET, PULSE, "Thinking", "she has your message"),
    (BLUE, STEADY, "Ready", "the girl's own colour"),
    (DARK, "", "Dark", "the screen is dark, or she is off"),
])
RIGHT = ("Right: the Tab5", [
    (RED, FAST, "Battery empty", "5% or less"),
    (RED, BLINK, "Battery low", "15% or less"),
    (CYAN, SLOW, "No Wi-Fi", "connecting, or to be set up"),
    (ORANGE, STEADY, "Chinese", "the line takes pinyin"),
    (GREEN, STEADY, "Charging", "while the line takes English"),
    (DARK, "", "Dark", "nothing to say"),
])


def level(way, ms):
    if way == PULSE:
        return 0.12 + 0.88 * (0.5 - 0.5 * math.cos(2 * math.pi * ms / 2000))
    period = {SLOW: 2000, BLINK: 1000, FAST: 250}.get(way)
    return 1.0 if period is None else float(ms % period < period / 2)


def font(size, bold=False):
    return ImageFont.truetype("msyhbd.ttc" if bold else "msyh.ttc", size)


def frame(ms):
    w, h, row = 1120, 560, 74
    im = Image.new("RGB", (w, h), (24, 26, 40))
    glow = Image.new("RGB", (w, h))
    d, g, lamps = ImageDraw.Draw(im), ImageDraw.Draw(glow), []
    for col, (title, states) in enumerate((LEFT, RIGHT)):
        x = 40 + col * 550
        d.text((x, 22), title, font=font(28, True), fill=(240, 240, 250))
        for i, (colour, way, name, what) in enumerate(states):
            y = 88 + i * row
            box = (x, y + 8, x + 56, y + 36)
            d.rounded_rectangle(box, 6, fill=(44, 46, 62), outline=(80, 82, 100))
            if colour:
                lit = tuple(int(c * level(way, ms)) for c in colour)
                g.rounded_rectangle((box[0] - 4, box[1] - 4, box[2] + 4, box[3] + 4), 8, fill=lit)
                lamps.append((box, tuple(max(a, b) for a, b in zip(lit, (44, 46, 62)))))
            d.text((x + 80, y - 2), name, font=font(23, True), fill=(240, 240, 250))
            d.text((x + 80, y + 28), what + (f" · {way}" if way else ""), font=font(17), fill=(170, 172, 195))

    im = ImageChops.add(im, glow.filter(ImageFilter.GaussianBlur(12)))
    for box, lit in lamps:      # over its own glow, which would pale its colour
        ImageDraw.Draw(im).rounded_rectangle(box, 6, fill=lit)
    return im


if __name__ == "__main__":
    frames = [frame(i * STEP_MS).quantize(128, dither=Image.Dither.NONE) for i in range(FRAMES)]
    frames[0].save(HERE / "lights.gif", save_all=True, append_images=frames[1:], duration=STEP_MS, loop=0)
    frame(900).save(HERE.parents[3] / "logs" / "lights.png")
    print(HERE / "lights.gif")
