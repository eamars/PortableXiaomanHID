"""Whether render.Board draws what the unit draws: her clock stopped, each expression shown and settled, the unit's
screen grabbed and compared with Board's frame of the same state, pixel for pixel. The unit must run this
character's pack, in portrait (POST /rotate?deg=0 if it lies otherwise), with nobody touching her; her bangs are held
straight while the clock is stopped with a seed.

usage (repo venv):  venv\\Scripts\\python.exe tools\\face_bake\\check_board.py <name> [expression ...]
Writes logs/check_board_<name>.png: the unit, Board, and their difference, per expression.
"""

import io
import pathlib
import sys

import numpy as np
from PIL import Image, ImageDraw

HERE = pathlib.Path(__file__).parent
REPO = HERE.parents[1]
sys.path.insert(0, str(REPO / "tools" / "remote"))
import xh                                                    # noqa: E402
from render import Board, difference, frame, pack_expressions  # noqa: E402

SETTLE_MS, STEP_MS = 600, 20     # her glides settle in about 200 ms, her head in 400; a wink turns to a smile at 700
AGAIN_MS = 80                    # a second grab this much later: longer than a blink holds any lids (70), before 700


def grab(unit, expression):
    """The unit's screen once her expression has settled, with no blink in it: a blink is retried."""
    for _ in range(4):
        unit.post("/look?dir=centre&ms=600000")
        unit.post(f"/express?name={expression}")
        for _ in range(SETTLE_MS // STEP_MS):
            unit.post(f"/clock?step={STEP_MS}")
        shot = Image.open(io.BytesIO(unit.request("/screen")[0])).convert("RGB")
        unit.post(f"/clock?step={AGAIN_MS}")
        again = Image.open(io.BytesIO(unit.request("/screen")[0])).convert("RGB")
        if difference(shot, again).max() == 0:              # settled, and no blink under way
            return shot
    return shot


def main():
    name, wanted = sys.argv[1], sys.argv[2:]
    board = Board(HERE / "board" / f"{name}.bin", "portrait")
    exprs = pack_expressions(board.pack)
    unit = xh.Unit(xh.default_host("face"))
    rows = []
    unit.post("/clock?run=0&seed=1")      # stopped, from rest, her bangs straight however the unit lies
    try:
        for e in wanted or list(exprs):
            shot = grab(unit, e)
            mine = board.draw(frame(exprs[e]))
            d = difference(shot, mine)
            print(f"{e:10s} pixels differing: {int((d > 0).sum()):6d}, by more than 8: {int((d > 8).sum()):5d}, most {d.max()}")
            rows.append((e, shot, mine, d))
    finally:
        unit.post("/look?dir=centre&ms=1")
        unit.post("/express?name=neutral")
        unit.post("/clock?run=1")
    W, H = rows[0][1].size
    sheet = Image.new("RGB", (3 * W, (H + 16) * len(rows)), "white")
    draw = ImageDraw.Draw(sheet)
    for i, (e, shot, mine, d) in enumerate(rows):
        y = i * (H + 16)
        draw.text((4, y + 2), f"{e}: the unit | Board | difference x8", fill="black")
        sheet.paste(shot, (0, y + 16))
        sheet.paste(mine, (W, y + 16))
        sheet.paste(Image.fromarray(np.clip(d * 8, 0, 255).astype(np.uint8)).convert("RGB"), (2 * W, y + 16))
    sheet.save(REPO / "logs" / f"check_board_{name}.png")


if __name__ == "__main__":
    main()
