"""Make a character's base picture: her face, front on, on black, in her own style, from one of her pictures.

The picture is cut around her face (head and shoulders, 3:4; by the service's face finder, or by pixels where it
finds no face), upscaled with the anime upscaler when it is small, then
redrawn front on by the Qwen image editor, which keeps her style. Writes characters/<name>/base.png.

usage (repo venv):  venv\\Scripts\\python.exe tools\\face_bake\\make_base.py <name>
The characters and their pictures are in CHARACTERS. Needs the image service at http://127.0.0.1:8191.
"""

import io
import json
import pathlib
import sys
import time

from PIL import Image

from image_service import SERVICE, request, upload

HERE = pathlib.Path(__file__).parent
WORKSPACE = HERE.parents[2]
ART = WORKSPACE / "OpenWeaponMountComputerFirmware" / "docs" / "user_manual" / "explore" / "art"

FRAME = ("Redraw this same girl as a front view head-and-shoulders portrait: she faces the viewer straight on, head "
         "upright and centred, no hands or arms in the picture, a calm gentle closed-mouth smile, both eyes open "
         "looking straight at the viewer. Keep {keep} and the same anime art style. Plain pure black background.")
CHARACTERS = {
    "xiaoman": dict(picture=HERE.parents[1] / "references" / "xiaoman" / "selfie.webp", crop=False,
                    keep="her face, her black bob haircut with side-swept bangs, her blue eyes, the mole under her "
                         "eye, her white shirt"),
    "claude": dict(picture=ART / "claude_worried.png", crop=True,
                   keep="her face, her very long orange hair, the orange flower and the black bow with tassels in her "
                        "hair, her amber eyes, her white scholar dress with its frilled collar"),
    # the face finder does not find her face, so her head and shoulders are cut by pixels
    "deepseek": dict(picture=ART / "deepseek_worried.png", crop={"x": 130, "y": 30, "width": 400, "height": 533},
                     keep="her face, her long dark-blue hair with its ahoge, the white maid headband, her whale-fin "
                          "ears, the blue bows, her blue eyes, her navy maid dress with white frills",
                     # her picture is a worried one: her face at rest should not be
                     extra=" Her eyebrows relaxed, not worried; no sweat drops on her face."),
}


def job(path, body):
    r = json.loads(request("POST", path, json.dumps(body).encode(), {"Content-Type": "application/json"}))
    if "job_id" not in r and "job_url" not in r:
        return r
    url = (r.get("job_url") or f"/project/jobs/{r['job_id']}").replace(SERVICE, "")
    while True:
        s = json.loads(request("GET", url))
        if s["state"] in ("succeeded", "failed"):
            break
        time.sleep(2)
    if s["state"] == "failed":
        raise RuntimeError(json.dumps(s)[:800])
    return s


def main():
    name = sys.argv[1]
    c = CHARACTERS[name]
    out = HERE / "characters" / name
    out.mkdir(parents=True, exist_ok=True)
    src = out / "_picture.png"
    Image.open(c["picture"]).convert("RGB").save(src)
    image = upload(src)
    src.unlink()
    if c["crop"]:
        crop = c["crop"] if isinstance(c["crop"], dict) else {"around": "face", "framing": "head-and-shoulders", "aspect": "3:4"}
        cut = job("/project/images/transform", {"image": image, "crop": crop, "resize": {"width": 576}})
        up = job("/project/images/upscale", {"image": cut["name"], "scale": 2, "look": "anime"})
        image = upload_from(up["outputs"][0]["url"], out / "_upscaled.png")
    done = job("/project/generate", {"workflow": "qwen-image-2.1-edit",
                                     "parameters": {"input_image": image,
                                                    "prompt": FRAME.format(keep=c["keep"]) + c.get("extra", "")}})
    picture = Image.open(io.BytesIO(request("GET", done["outputs"][0]["url"].replace(SERVICE, "")))).convert("RGB")
    picture.save(out / "base.png")
    print(f"{name}: base {picture.size} written to {out / 'base.png'}")


def upload_from(url, tmp):
    tmp.write_bytes(request("GET", url.replace(SERVICE, "")))
    name = upload(tmp)
    tmp.unlink()
    return name


if __name__ == "__main__":
    main()
