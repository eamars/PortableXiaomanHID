"""Her animation on the computer: the board's clock (devices/face/main/ui/views/face_view.c: tick_cb, layers_tick, her expressions,
moments, looks, glances, blinks, the lids an opening eye passes, her blush fading), stepped every 10 ms in 32-bit
floats as the chip computes, each frame drawn by render.Board from her pack. Her bangs hang still, she does not talk,
and the layout does not change: what a script of expressions and looks shows.

Her random choices (when she blinks, a double blink, where she glances) come from a fixed sequence from the seed, as
the board's do while its clock is stopped with that seed (POST /clock?run=0&seed=N), so the same script shows the same
frames on both.

usage (repo venv):  venv\\Scripts\\python.exe tools\\face_bake\\animate.py <name> <script.json> [--layout portrait]
                    [--fps 20] [--seed 1] [--unit]
The script is xh.py record's: a JSON list of [seconds, command, args...], with express (name), look (dir, ms), wear
(an item of her wardrobe, or none: nothing on her head) and end.
Writes logs/animate_<name>.gif. --unit also records the same script on the unit (her pack on it, the same layout, her
agent off, level, nobody touching her), writes logs/animate_<name>_unit.gif, and compares the two frame by frame.
"""

import json
import pathlib
import sys

import numpy as np

from render import Board, difference, pack_animation, wear_opa

HERE = pathlib.Path(__file__).parent
REPO = HERE.parents[1]
F = np.float32
TICK_MS = 10
EMOTION_MS = 20000


def lroundf(v):
    return int(np.floor(abs(v) + 0.5)) * (1 if v >= 0 else -1)


class Sim:
    """face_view's state for a face of layers, and its clock."""

    def __init__(self, pack_path, layout, seed):
        self.board = Board(pack_path, layout)
        a = pack_animation(self.board.pack)
        self.ex = {n: dict(e, name=n) for n, e in a["expressions"].items()}
        self.first = next(iter(self.ex.values()))
        self.moments = a["moments"]
        self.looks = a["looks"]
        b = a["blink"]
        self.once, self.twice = b["once"], b.get("twice", [])
        self.every, self.double_in = b["every"], b["double_in"]
        g = a["glance"]
        self.glance_look, self.glance_rest, self.glance_after = g["look"], g["rest"], g["after"]
        c = a["change"]
        self.ease = F(c["ease"])
        self.pass_lid, self.pass_ms = c["pass"]
        self.blush_s = F(c["blush"] / 1000)
        self.wear_ms = c.get("wear", 800)
        self.rng = seed & 0xFFFFFFFF
        # face_view_fix: at rest, her blink and glance clocks from the seed
        self.now = 0
        self.shown = self.expr = self.mood = self.first
        self.react_until = self.emotion_until = 0
        self.gaze, self.gaze_held, self.gaze_until = None, False, 0
        self.look, self.look_to = [F(0)] * 4, [F(0)] * 4
        self.iris_off = [[F(0), F(0)], [F(0), F(0)]]
        self.brow_off = [[F(0), F(0)], [F(0), F(0)]]
        self.passing, self.pass_until = [False, False], 0
        self.blush, self.blush_face = F(0), None
        self.under, self.under_face = F(0), None
        self.blink_seq, self.blink_step, self.blink_steps, self.blink_until = [], 0, 0, 0
        self.spring_ms = 0
        # what she wears (ADR-013): her own outfit and nothing on her head, and the change under way
        self.outfit = self.accessory = self.makeup = None
        self.wear_kind, self.wear_from, self.wear_at = None, None, 0
        self.next_blink = self.now + self.rand_between(*self.every)
        self.next_glance = self.now + self.rand_between(*self.glance_rest)

    # ---- the board's random choices: xorshift32 from the seed
    def random(self):
        x = self.rng
        x ^= (x << 13) & 0xFFFFFFFF
        x ^= x >> 17
        x ^= (x << 5) & 0xFFFFFFFF
        self.rng = x
        return x

    def rand_between(self, lo, hi):
        return lo + self.random() % (hi - lo + 1)

    # ---- her layers: where things are on the panel (face_layers_centre, face_layers_iris)
    def centre(self, key):
        img = self.board.layer(key)
        return None if img is None else (F(img["x"] + img["w"] / 2), F(img["y"] + img["h"] / 2))

    def iris(self, seed, side):
        img = self.board.layer(f"iris_{seed}_{'LR'[side]}")
        return None if img is None else (F(img["x"] + img["w"] / 2), F(img["y"] + img["h"]))

    # ---- face_view.c
    def layers_rest(self):
        e = self.shown
        look = self.looks.get(self.gaze) if e["glances"] and self.gaze is not None else None
        self.look_to = [F(look["gaze"][0]) if look else F(0), F(look["gaze"][1]) if look else F(0),
                        F(look["turn"][0] if look else e["turn"][0]), F(look["turn"][1] if look else e["turn"][1])]

    def move_parts(self, a, b):
        old, new = (a["eyeL"], a["eyeR"]), (b["eyeL"], b["eyeR"])
        for i, side in enumerate("LR"):
            if a["brows"] != b["brows"]:
                o, n = self.centre(f"brow_{a['brows']}_{side}"), self.centre(f"brow_{b['brows']}_{side}")
                if o and n:
                    self.brow_off[i] = [F(self.brow_off[i][0] + (o[0] - n[0])), F(self.brow_off[i][1] + (o[1] - n[1]))]
            if old[i] == new[i]:
                continue
            o, n = self.iris(old[i], i), self.iris(new[i], i)
            if o and n:
                self.iris_off[i] = [F(self.iris_off[i][0] + (o[0] - n[0])), F(self.iris_off[i][1] + (o[1] - n[1]))]
            else:
                self.iris_off[i] = [F(0), F(0)]
            if bool(o) != bool(n) and self.iris(self.pass_lid, i):
                self.passing[i] = True
                self.pass_until = self.now + self.pass_ms

    def show_expression(self, e):
        if self.shown is not None:
            self.move_parts(self.shown, e)
        self.shown = e
        self.blink_steps = 0
        self.layers_rest()

    def settled(self, e):
        m = self.moments.get(e["name"])
        return e if m is None else self.ex.get(m[0]) if m[0] is not None else None

    def begin_emotion(self, e):
        m = self.moments.get(e["name"])
        keep = self.settled(e)
        if keep is not None:
            self.expr = keep
            self.emotion_until = self.now + EMOTION_MS
        self.show_expression(e)
        self.react_until = self.now + m[1] if m is not None else 0

    def blink(self):
        twice = self.double_in > 0 and self.random() % self.double_in == 0 and len(self.twice) > 0
        self.blink_seq = self.twice if twice else self.once
        self.blink_step, self.blink_steps = 0, len(self.blink_seq)
        self.blink_until = self.now + self.blink_seq[0][1]

    def layers_tick(self):
        now = self.now
        dt = F(min(F(now - self.spring_ms) / F(1000), F(.05)))
        self.spring_ms = now
        if self.blink_step < self.blink_steps and now - self.blink_until >= 0:
            self.blink_step += 1
            self.blink_until = now + (self.blink_seq[self.blink_step][1] if self.blink_step < self.blink_steps else 0)
        for i in range(4):
            d = F(self.look_to[i] - self.look[i])
            if d != 0:
                self.look[i] = self.look_to[i] if abs(d) < F(.01) else F(self.look[i] + F(d * self.ease))
        if (self.passing[0] or self.passing[1]) and now - self.pass_until >= 0:
            self.passing = [False, False]
        blushing = self.shown is not None and self.shown["face"] != "calm"
        if blushing and self.blush_face != self.shown["face"]:
            if self.blush_face is not None and self.blush > 0 and self.blush >= self.under:
                self.under_face, self.under = self.blush_face, self.blush
            self.blush_face, self.blush = self.shown["face"], F(0)
        to = F(1) if blushing else F(0)
        if dt > 0 and (self.blush != to or self.under > 0):
            step = F(dt / self.blush_s)
            self.blush = to if abs(F(to - self.blush)) <= step else F(self.blush + (step if to > self.blush else -step))
            self.under = F(0) if self.under <= step else F(self.under - step)
            if self.under == 0:
                self.under_face = None
        for offs in (self.iris_off, self.brow_off):
            for i in range(2):
                for j in range(2):
                    o = offs[i][j]
                    if o != 0:
                        offs[i][j] = F(0) if abs(o) < F(.3) else F(o * F(F(1) - self.ease))

    def tick(self):
        now = self.now
        if self.react_until != 0 and now - self.react_until >= 0:
            self.react_until = 0
            self.show_expression(self.expr)
        if self.emotion_until != 0 and now - self.emotion_until >= 0:
            self.emotion_until = 0
            self.expr = self.mood
            if self.react_until == 0:
                self.show_expression(self.expr)
        if self.gaze_held and now - self.gaze_until >= 0:
            self.gaze_held, self.gaze = False, None
            self.next_glance = now + self.rand_between(*self.glance_after)
            self.layers_rest()
        elif not self.gaze_held and now - self.next_glance >= 0:
            names = list(self.looks)
            self.gaze = names[self.random() % len(names)] if self.gaze is None and names else None
            self.next_glance = now + (self.rand_between(*self.glance_look) if self.gaze else
                                      self.rand_between(*self.glance_rest))
            self.layers_rest()
        if now - self.next_blink >= 0:
            self.next_blink = now + self.rand_between(*self.every)
            if self.iris(self.shown["eyeL"], 0) or self.iris(self.shown["eyeR"], 1):     # not when both are shut
                self.blink()
        self.layers_tick()

    # ---- what the script and the remote control do
    def express(self, name):
        self.begin_emotion(self.ex[name])

    def look_at(self, direction, ms=2000):
        self.gaze = None if direction in ("centre", "center") else direction
        self.gaze_held, self.gaze_until = True, self.now + ms
        self.layers_rest()

    def wear(self, item, kind="accessory"):
        """face_view_wear: an outfit, accessory or look of makeup of her wardrobe put on ("none" with its kind: none of
        it), over what she wore, fading over wear_ms; one under way ends at once"""
        kind = kind if item == "none" else self.board.kinds[item]
        item = None if item == "none" else item
        slot = {"outfit": "outfit", "accessory": "accessory", "makeup": "makeup"}[kind]
        worn = (self.outfit or self.board.own) if kind == "outfit" else getattr(self, slot)
        if item == worn:
            return                                          # worn already: nothing changes
        self.wear_kind = kind
        self.wear_from = worn
        setattr(self, slot, item)
        self.wear_at = self.now

    def step(self, ms):
        for _ in range(ms // TICK_MS):
            self.now += TICK_MS
            self.tick()

    def frame(self):
        """layers_show's state, as render.Board takes it."""
        e = self.shown
        lid = self.blink_seq[self.blink_step][0] if self.blink_step < self.blink_steps else None
        eye = lambda i, own: lid if lid and self.iris(own, i) else self.pass_lid if self.passing[i] else own
        return {"eyeL": eye(0, e["eyeL"]), "eyeR": eye(1, e["eyeR"]), "brows": e["brows"], "mouth": e["mouth"],
                "face": self.blush_face or "calm", "face_opa": lroundf(self.blush * F(255)) / 255,
                "under": self.under_face, "under_opa": lroundf(self.under * F(255)) / 255,
                "gaze": [self.look[0], self.look[1]], "turn": [self.look[2], self.look[3]],
                "iris": [list(self.iris_off[0]), list(self.iris_off[1])],
                "brow": [list(self.brow_off[0]), list(self.brow_off[1])], "dip": 1 if lid else 0,
                **self.worn()}

    def worn(self):
        """What she wears, and the change under way, as render.Board takes them"""
        changing = self.wear_kind is not None and self.now - self.wear_at < self.wear_ms   # face_view's wear_step
        new, old = wear_opa(self.now - self.wear_at, self.wear_ms) if changing else (255, 0)
        return {"outfit": self.outfit, "accessory": self.accessory, "look": self.makeup, "wear_new": new, "wear_old": old,
                "look_from": self.wear_from if changing and self.wear_kind == "makeup" else None,
                "wear_kind": self.wear_kind if changing else None,
                "outfit_from": self.wear_from if changing and self.wear_kind == "outfit" else None,
                "accessory_from": self.wear_from if changing and self.wear_kind == "accessory" else None}


def run(sim, script, fps):
    """The script's frames, as xh.py record takes them: each frame's due events, then the clock one frame on."""
    script = sorted(script, key=lambda e: e[0])
    end = next((e[0] for e in script if e[1] == "end"), script[-1][0] + 3)
    frame_ms, at, frames = 1000 // fps, 0, []
    for n in range(int(end * 1000) // frame_ms):
        while at < len(script) and script[at][0] * 1000 <= n * frame_ms:
            cmd, args = script[at][1], script[at][2:]
            if cmd == "express":
                sim.express(*args)
            elif cmd == "look":
                sim.look_at(*args)
            elif cmd == "wear":
                sim.wear(*args)
            elif cmd != "end":
                sys.exit(f"animate.py does not do '{cmd}' (express, look, wear, end)")
            at += 1
        sim.step(frame_ms)
        frames.append(sim.board.draw(sim.frame()))
    return frames


def save_gif(frames, path, fps):
    from PIL import Image
    sample = Image.new("RGB", (frames[0].width, frames[0].height * 8))
    for i, f in enumerate(frames[:: max(1, len(frames) // 8)][:8]):
        sample.paste(f, (0, i * f.height))
    palette = sample.quantize(255, method=Image.Quantize.FASTOCTREE)
    gif = [f.quantize(palette=palette, dither=Image.Dither.FLOYDSTEINBERG) for f in frames]
    gif[0].save(path, save_all=True, append_images=gif[1:], duration=1000 // fps, loop=0, optimize=False)


def main():
    args = [a for a in sys.argv[1:]]
    opt = lambda k, d: type(d)(args[args.index(k) + 1]) if k in args else d
    name, script_path = args[0], args[1]
    layout, fps, seed = opt("--layout", "portrait"), opt("--fps", 20), opt("--seed", 1)
    script = json.loads(pathlib.Path(script_path).read_text(encoding="utf-8"))
    sim = Sim(HERE / "board" / f"{name}.bin", layout, seed)
    frames = run(sim, script, fps)
    out = REPO / "logs" / f"animate_{name}.gif"
    save_gif(frames, out, fps)
    print(f"{len(frames)} frames on the computer: {out}")
    if "--unit" not in args:
        return
    sys.path.insert(0, str(REPO / "tools" / "remote"))
    import xh
    # Her own agent off while the unit is recorded: told she is being dressed, she answers with a face and words of
    # her own, which the computer's frames do not have
    unit = xh.Unit(xh.default_host("face"))
    her_on = unit.request("/her")[0].strip() == b"on"
    unit.post("/her?on=0")
    try:
        unit_frames = xh.record(unit, script_path, REPO / "logs" / f"animate_{name}_unit.gif", fps, seed=seed)
    finally:
        if her_on:
            unit.post("/her?on=1")
    worst = []
    for n, (a, b) in enumerate(zip(frames, unit_frames)):
        d = difference(a, b)
        worst.append((int((d > 24).sum()), int((d > 0).sum()), int(d.max()), n))
    clear = np.array([w[0] for w in worst])
    px = frames[0].width * frames[0].height
    print(f"{len(worst)} frames compared: identical {sum(w[1] == 0 for w in worst)}; clearly different pixels (>24 of "
          f"255) mean {clear.mean() / px:.3%}, worst {clear.max() / px:.3%} (frame {max(worst)[3]})")
    for c, anyd, most, n in sorted(worst, reverse=True)[:5]:
        print(f"  frame {n:4d} ({n * 1000 // fps / 1000:.2f} s): clearly different {c} px, any {anyd} px, most {most}")


if __name__ == "__main__":
    main()
