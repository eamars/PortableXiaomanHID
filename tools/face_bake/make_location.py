"""The places she can be in on the Tab5 (ADR-015), shared by every girl but her bedroom, which is each girl's own
(`bedroom-<girl>`; she knows it as `bedroom`): a picture of the whole screen for each, by day, at sunset and at night, for its
SD card (xiaoman/locations/). What each place is, in words for her, and how it is drawn:
locations/locations.json; the pictures kept: locations/<place>_<light>.webp.

- `make <place>`: the local Qwen draws the place from its `drawing`, two tries, each shown with a girl in front as the Tab5
  draws her: logs/locations/<place>_sheet.jpg.
- `take <place> N`: keeps the one picked, as the light it shows (`light` in the json).
- `lights <place> [light ...]`: Qwen changes that picture into the place's other lights, the same place with another sky and
  other lamps (`lights` in the json says how, where the usual words do not fit; null: it has no such light). Look at them.
- `sheet`: every place in every light, a girl in front: logs/locations/all.jpg.
- without any: the files for the card, board/tab5/locations/<place>_<light>.bin: an LVGL image (a header of 12 bytes, then the
  pixels as the panel has them, RGB565, dithered so a soft sky has no bands), then the words. xh.py locations puts them there.

usage (repo venv):  venv\\Scripts\\python.exe tools\\face_bake\\make_location.py [make <place> | take <place> N |
                    lights <place> [light ...] | sheet]
"""

import functools
import io
import json
import pathlib
import struct
import sys
import time

import numpy as np
from PIL import Image, ImageDraw

HERE = pathlib.Path(__file__).parent
KEPT, OUT = HERE / "locations", HERE / "board" / "tab5" / "locations"
WORK = HERE.parents[1] / "logs" / "locations"
SIZE = (1280, 720)
LIGHTS = ("day", "sunset", "night")
TRIES, SEED = 2, 7100
WORDS_MAX = 119         # location.c, WORDS_LEN

# What every place keeps: she is drawn over its left half, the box over its lower right
STYLE = ("Anime visual novel background art, wide shot at eye level, clean detailed painting, soft light. {drawing} The left half "
         "is simple and softly lit, a little out of focus. The lower third is quiet, plain and uncluttered. Empty scene: no people, "
         "no characters, no animals, no text, no letters, no signs with writing, no watermark, no frame.")
KEEP = (" Keep everything else exactly as it is: the same place, the same view, every object in the same position and size, the same "
        "painting style. No people, no text.")
INSIDE = {
    "day": "Change the time of day to a bright clear day: a blue sky outside the window, natural daylight fills the room, all lamps are "
           "switched off.",
    "sunset": "Change the time of day to sunset: an orange and pink sky outside the window, warm orange light falls into the room from "
              "the window, long soft shadows.",
    "night": "Change the time of day to night: a dark blue night sky outside the window, the room is lit only by warm lamps, soft and "
             "cosy, the corners dark."}
OUTSIDE = {
    "day": "Change the time of day to a bright clear day: a blue sky with a few white clouds, natural daylight, all lights and lanterns "
           "are switched off.",
    "sunset": "Change the time of day to sunset: an orange and pink sky with glowing clouds, warm low light, long soft shadows.",
    "night": "Change the time of day to night: a dark blue sky with stars and a moon, soft moonlight, the lights that are there glow "
             "warmly."}

SHOWN = "living_room_night"      # behind her in the previews and checks, unless they say another


@functools.lru_cache
def places():
    return json.loads((KEPT / "locations.json").read_text(encoding="utf-8"))


def kept():
    """Every picture there is: (place, light), in order."""
    return [(p, light) for p in places() for light in LIGHTS if (KEPT / f"{p}_{light}.webp").exists()]


def picture(name=None):
    path = KEPT / f"{name or SHOWN}.webp"
    img = Image.open(path).convert("RGB")
    if img.size != SIZE:
        raise SystemExit(f"{path} is {img.size[0]} x {img.size[1]}, not {SIZE[0]} x {SIZE[1]}")
    return img


def grain(h, w):
    """What dithers a picture of h x w to the panel's few steps of a colour: 0 to 1 over 8 x 8 pixels (an ordered pattern: it
    does not crawl)."""
    m = np.array([[0]])
    for _ in range(3):
        m = np.block([[4 * m, 4 * m + 2], [4 * m + 3, 4 * m + 1]])
    return np.tile((m + .5) / 64, (h // 8 + 1, w // 8 + 1))[:h, :w]


def dithered(img):
    """A picture as the panel has it (RGB565), each channel dithered."""
    m = grain(SIZE[1], SIZE[0])
    a = np.asarray(img).astype(float)
    r, g, b = (np.minimum(a[..., i] / 255 * top + m, top).astype(np.uint16) for i, top in enumerate((31, 63, 31)))
    return r << 11 | g << 5 | b


@functools.lru_cache
def rgb565(name=None):
    return dithered(picture(name))


def rgb565_part(size, name=None):
    """A place's top left corner, where she is drawn."""
    return rgb565(name or SHOWN)[:size[1], :size[0]]


def part(size, name=None):
    return picture(name).crop((0, 0, *size)).convert("RGBA")


def draw(prompt, seed):
    """One picture from the local service's Qwen, the size of the screen."""
    from image_service import SERVICE, request
    body = json.dumps({"workflow": "qwen-image-2.1-t2i",
                       "parameters": {"prompt": prompt, "seed": seed, "width": SIZE[0], "height": SIZE[1]}}).encode()
    job = json.loads(request("POST", "/project/generate", body, {"Content-Type": "application/json"}))
    url = (job.get("job_url") or f"/project/jobs/{job['job_id']}").replace(SERVICE, "")
    while (state := json.loads(request("GET", url)))["state"] not in ("succeeded", "failed"):
        time.sleep(2)
    if state["state"] == "failed":
        raise SystemExit(json.dumps(state)[:800])
    img = Image.open(io.BytesIO(request("GET", state["outputs"][0]["url"].replace(SERVICE, "")))).convert("RGB")
    return img if img.size == SIZE else img.resize(SIZE, Image.LANCZOS)


def in_light(place, light):
    """The place's own picture in another light."""
    from image_service import upload
    from make_seeds import edit
    p = places()[place]
    base = picture(f"{place}_{p['light']}")
    # the service draws sides of a multiple of 32: 16 rows more at the bottom, cut off again
    padded = Image.new("RGB", (SIZE[0], SIZE[1] + 16))
    padded.paste(base, (0, 0))
    padded.paste(base.crop((0, SIZE[1] - 16, *SIZE)).transpose(Image.FLIP_TOP_BOTTOM), (0, SIZE[1]))
    source = WORK / f"padded_{place}.png"
    padded.save(source)
    words = p.get("lights", {}).get(light) or (INSIDE if p["inside"] else OUTSIDE)[light]
    img = edit(upload(source), words + KEEP, SEED, keep="")
    source.unlink()
    return img.crop((0, 0, *SIZE))


def with_her(name, img):
    """A place as the Tab5 would show it: her smiling in front, the box and the input line where they will be."""
    import render
    design = render.Design(name, "tab5")
    behind = dithered(img)
    design.behind = behind[:design.size[1], :design.size[0]]
    smile = json.loads((HERE / "animation.json").read_text(encoding="utf-8"))["expressions"]["smile"]
    out = Image.fromarray(render.expand(behind))
    out.paste(design.draw(render.frame(smile)), (0, 0))
    d = ImageDraw.Draw(out)
    d.rounded_rectangle((410, 430, 1255, 629), 18, "#171a34")
    d.rounded_rectangle((24, 646, 1255, 707), 14, "#faf8ff")
    return out


def sheet(pictures, columns, to):
    """Pictures ((title, picture or None), ...) with the girls in front by turns."""
    w, h, top = 640, 360, 28
    girls = ("claude", "deepseek", "xiaoman")
    out = Image.new("RGB", (columns * w, -(-len(pictures) // columns) * (h + top)), "white")
    d = ImageDraw.Draw(out)
    for i, (title, img) in enumerate(pictures):
        x, y = i % columns * w, i // columns * (h + top)
        d.text((x + 8, y + 6), title, fill="black", font_size=16)
        if img is not None:
            own = title.split(" ")[0].partition("-")[2]          # whose room it is
            out.paste(with_her(own or girls[i // columns % len(girls)], img).resize((w, h), Image.LANCZOS), (x, y + top))
    to.parent.mkdir(parents=True, exist_ok=True)
    out.save(to, quality=90)
    print(to)


def store():
    OUT.mkdir(parents=True, exist_ok=True)
    for old in OUT.glob("*.bin"):
        old.unlink()
    w, h = SIZE
    head = struct.pack("<BBHHHHH", 0x19, 0x12, 0, w, h, w * 2, 0)      # lv_image_header_t: its magic, RGB565
    for place, light in kept():
        words = places()[place]["words"].encode()
        if len(words) > WORDS_MAX:
            raise SystemExit(f"{place}: its words are {len(words)} bytes, {WORDS_MAX} at most")
        (OUT / f"{place}_{light}.bin").write_bytes(head + dithered(picture(f"{place}_{light}")).astype("<u2").tobytes() + words)
    print(f"{len(kept())} pictures of {len(places())} places in {OUT}")


def main():
    what, args = (sys.argv[1], sys.argv[2:]) if len(sys.argv) > 1 else ("", [])
    WORK.mkdir(parents=True, exist_ok=True)
    if what == "make":
        tries = [(f"{args[0]} {n}", draw(STYLE.format(drawing=places()[args[0]]["drawing"]), SEED + n)) for n in range(1, TRIES + 1)]
        for title, img in tries:
            img.save(WORK / f"{title.replace(' ', '_')}.png")
        sheet(tries, TRIES, WORK / f"{args[0]}_sheet.jpg")
    elif what == "take":
        img = Image.open(WORK / f"{args[0]}_{args[1]}.png").convert("RGB")
        img.save(KEPT / f"{args[0]}_{places()[args[0]]['light']}.webp", quality=95)
    elif what == "lights":
        p = places()[args[0]]
        for light in args[1:] or [x for x in LIGHTS if x != p["light"] and p.get("lights", {}).get(x, "") is not None]:
            in_light(args[0], light).save(KEPT / f"{args[0]}_{light}.webp", quality=95)
        sheet([(f"{args[0]} {x}", picture(f"{args[0]}_{x}")) for x in LIGHTS if (args[0], x) in kept()], 3, WORK / f"{args[0]}_lights.jpg")
    elif what == "sheet":
        sheet([(f"{p} {x}", picture(f"{p}_{x}") if (p, x) in kept() else None) for p in places() for x in LIGHTS], 3, WORK / "all.jpg")
    else:
        store()


if __name__ == "__main__":
    main()
