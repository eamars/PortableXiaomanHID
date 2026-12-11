"""The local image service (text_to_image_comfyui, http://127.0.0.1:8191), as the face tools use it: its requests,
an upload, and an edit moved back onto the picture it was made from."""

import json
import pathlib
import urllib.request
import uuid

import numpy as np
from PIL import Image

SERVICE = "http://127.0.0.1:8191"
CHARACTERS = pathlib.Path(__file__).parent / "characters"


def request(method, path, body=None, headers=None):
    req = urllib.request.Request(SERVICE + path, data=body, method=method, headers=headers or {})
    with urllib.request.urlopen(req, timeout=600) as r:
        return r.read()


def upload(path):
    b = uuid.uuid4().hex
    head = (f"--{b}\r\nContent-Disposition: form-data; name=\"image\"; filename=\"face_{path.parent.name}_{path.name}\"\r\n"
            f"Content-Type: image/png\r\n\r\n").encode()
    tail = (f"\r\n--{b}\r\nContent-Disposition: form-data; name=\"type\"\r\n\r\ninput\r\n"
            f"--{b}\r\nContent-Disposition: form-data; name=\"overwrite\"\r\n\r\ntrue\r\n--{b}--\r\n").encode()
    r = json.loads(request("POST", "/upload/image", head + path.read_bytes() + tail,
                           {"Content-Type": f"multipart/form-data; boundary={b}"}))
    return (r["subfolder"] + "/" if r.get("subfolder") else "") + r["name"]


def align(base, img):
    """The edit moved back onto the base: the integer shift that leaves the least difference, among those within 6 px
    and those within 3 px of the phase correlation's guess (up to 24 px)."""
    b = np.asarray(base).astype(np.int16)
    e = np.asarray(img.resize(base.size, Image.LANCZOS) if img.size != base.size else img).astype(np.int16)
    F = np.fft.fft2(b.mean(2)) * np.conj(np.fft.fft2(e.mean(2)))
    r = np.fft.ifft2(F / (np.abs(F) + 1e-6)).real
    gy, gx = np.unravel_index(np.argmax(r), r.shape)
    gy, gx = (gy - r.shape[0] if gy > r.shape[0] // 2 else gy), (gx - r.shape[1] if gx > r.shape[1] // 2 else gx)
    if max(abs(gx), abs(gy)) > 24:     # a far match is the texture of hair repeating, not the edit moving
        gx = gy = 0
    m = 8 + max(abs(gx), abs(gy)) + 6
    best = None
    candidates = {(gx + i, gy + j) for i in range(-3, 4) for j in range(-3, 4)}
    candidates |= {(i, j) for i in range(-6, 7) for j in range(-6, 7)}
    for dx, dy in sorted(candidates):
        s = np.roll(np.roll(e, dy, 0), dx, 1)
        score = (np.abs(b - s).max(2)[m:-m, m:-m] > 24).mean()
        if best is None or score < best[0]:
            best = (score, dx, dy)
    _, dx, dy = best
    return Image.fromarray(np.roll(np.roll(e, dy, 0), dx, 1).astype(np.uint8)), dx, dy, best[0]
