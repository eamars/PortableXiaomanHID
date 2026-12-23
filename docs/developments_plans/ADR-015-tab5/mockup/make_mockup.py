"""The Tab5's screens as the ADR shows them, 1280 x 720, drawn by a browser (Edge) from her own layer set.

usage (repo venv):  venv\\Scripts\\python.exe docs\\developments_plans\\ADR-015-tab5\\mockup\\make_mockup.py [name [screen ...]]
"""
import json
import math
import pathlib
import shutil
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

HERE = pathlib.Path(__file__).resolve().parent
BAKE = HERE.parents[3] / "tools" / "face_bake"
sys.path.insert(0, str(BAKE))
import make_layers  # noqa: E402

EDGE = r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe"
HER = 700                   # her layer set's height on the screen

CSS = """
*{box-sizing:border-box}
body{margin:0;width:1280px;height:720px;overflow:hidden;position:relative;color:#f3f1f8;font-family:"Noto Sans SC","Microsoft YaHei",sans-serif;
 background:radial-gradient(900px 500px at 78% 12%,#ffcf9e 0,#f09a86 28%,#8f6a9c 58%,#39406f 100%)}
.floor{position:absolute;inset:0;background:linear-gradient(#171b3500 45%,#171b35d0)}
.her{position:absolute;left:-98px;top:20px}
.up{top:-150px}
.top{position:absolute;top:0;right:0;height:72px;display:flex;align-items:center;gap:22px;font-size:22px;padding:0 26px}
.box{position:absolute;left:410px;top:430px;width:846px;height:200px;border-radius:18px;background:#171a34;border:1px solid #ffffff33;
 padding:44px 90px 0 32px;font-size:30px;line-height:1.5}
.name{position:absolute;left:436px;top:404px;height:52px;border-radius:12px;padding:0 26px;font-size:28px;display:flex;align-items:center;background:#3f5fb5}
.you{background:#b5653f}
.log{position:absolute;right:20px;bottom:16px;width:40px;height:40px;opacity:.8}
.in{position:absolute;left:24px;right:24px;top:646px;height:62px;border-radius:14px;background:#faf8ff;color:#23243d;font-size:28px;display:flex;align-items:center;padding:0 16px;gap:14px}
.hint{color:#77768c}.mode{background:#3f5fb5;color:#fff;border-radius:8px;width:44px;height:40px;display:flex;align-items:center;justify-content:center;font-size:24px}
.cur{display:inline-block;width:3px;height:1.1em;background:#3f5fb5;vertical-align:-5px;margin-left:2px}
.py{border-bottom:3px solid #3f5fb5;color:#3f5fb5}
.cand{position:absolute;left:84px;top:576px;height:62px;border-radius:14px;background:#fff;color:#23243d;font-size:30px;display:flex;align-items:center;padding:0 12px;gap:8px;box-shadow:0 4px 18px #0008}
.cand span{padding:4px 16px;border-radius:10px}.cand i{font-style:normal;font-size:20px;color:#77768c;margin-right:8px}
.cand .on{background:#3f5fb5;color:#fff}.cand .on i{color:#d5defa}
.dots span{display:inline-block;width:14px;height:14px;border-radius:7px;background:#f3f1f8;margin-right:12px}
.choice{position:absolute;left:560px;width:640px;height:72px;border-radius:16px;background:#171a34;border:1px solid #ffffff44;display:flex;align-items:center;justify-content:center;font-size:30px}
.pick{border:3px solid #ffb98a}
.dim{position:absolute;inset:0;background:#0e1024e8}
.hist{position:absolute;left:120px;right:120px;top:84px;bottom:0;font-size:26px;line-height:1.5}
.hist div{margin-bottom:8px}.who{font-size:24px;margin-top:14px;color:#a9bdf5}.who.u{color:#ffb98a}
.th{color:#a9a6c2;font-size:24px;border-left:3px solid #5d5b80;padding-left:16px}.tl{color:#8fd6cf;font-size:22px}.nt{color:#8a88a3;font-size:22px}
.kb{position:absolute;left:0;right:0;bottom:0;height:372px;background:#23264a;padding:10px 12px}
.row{display:flex;gap:8px;height:80px;margin-bottom:8px;justify-content:center}
.home{position:absolute;inset:0;background:url(scene.png)}
.set{position:absolute;left:560px;top:24px;width:696px;height:672px;border-radius:18px;background:#171a34;border:1px solid #ffffff33;overflow:hidden}
.set .head{height:76px;display:flex;align-items:center;font-size:30px;padding:0 30px;gap:18px}.set .x{margin-left:auto;font-size:32px}
.tabs{height:56px;display:flex;gap:8px;padding:0 22px;font-size:26px}
.tabs span{height:52px;padding:0 24px;border-radius:12px;display:flex;align-items:center;color:#a9a6c2}.tabs .on{background:#3f5fb5;color:#fff}
.rows{position:absolute;left:12px;right:12px;top:148px;bottom:0;font-size:26px}
.r{height:64px;border-radius:12px;padding:0 18px;display:flex;align-items:center;border-bottom:1px solid #ffffff14}
.r b{margin-left:auto;font-weight:400;color:#a9bdf5;white-space:nowrap}.r.at{background:#262b52}.r i{font-style:normal;color:#8a88a3;margin-left:14px}
.sw{margin-left:auto;width:62px;height:34px;border-radius:17px;background:#3f5fb5;position:relative}.sw::after{content:"";position:absolute;right:4px;top:4px;width:26px;height:26px;border-radius:13px;background:#fff}
.about{padding:0 18px 14px;font-size:22px;line-height:1.45;color:#a9a6c2}.r.on{background:#3f5fb5}
.field{margin:4px 18px;height:62px;border-radius:14px;background:#faf8ff;color:#23243d;font-size:26px;display:flex;align-items:center;padding:0 16px;white-space:nowrap;overflow:hidden}
.act{display:flex;gap:14px;padding:18px}.act span{flex:1;height:64px;border-radius:14px;display:flex;align-items:center;justify-content:center;background:#262b52;font-size:26px}.act .go{background:#3f5fb5}
.k{flex:1;max-width:118px;background:#3a3f6e;border-radius:10px;display:flex;align-items:center;justify-content:center;font-size:30px}
.w{max-width:180px;flex:1.5;background:#2f3360;font-size:24px}.sp{max-width:640px;flex:6}.go{background:#3f5fb5}
"""
TEETH = "M" + "L".join(f"{12 + rad * math.cos(math.radians(a)):.2f} {12 + rad * math.sin(math.radians(a)):.2f}"
                       for k in range(8) for rad, a in ((7.2, 45 * k - 15), (9.8, 45 * k - 9), (9.8, 45 * k + 9), (7.2, 45 * k + 15))) + "Z"
GEAR = ('<svg width=36 height=36 viewBox="0 0 24 24" fill=none stroke=#fff stroke-width=1.8><circle cx=12 cy=12 r=3.2 />'
        '<path stroke-linejoin=round d="' + TEETH + '"/></svg>')
LOG = ('<svg class=log viewBox="0 0 24 24" fill=none stroke=#fff stroke-width=1.8 stroke-linecap=round>'
       '<path d="M4 6h16M4 12h16M4 18h10"/></svg>')
TOP = f"<div class=top><span>19:42</span><span>86%</span>{GEAR}</div>"
HINT = "<div class=in><span class=mode>中</span><span class=hint><span class=cur></span> Say something</span></div>"


def scene(face, body, up=False):
    return f"<div class=floor></div><img class='her {'up' if up else ''}' src={face}.png>{TOP}{body}"


def box(who, text, you=False):
    return f'<div class=box>{text}{LOG}</div><div class="name {"you" if you else ""}">{who}</div>'


SAID = "明天早上是晴天，不过下午会下雨。<br>伞放在门口吧，我怕你又忘记。"
KEYS = "".join("<div class=row>" + r + "</div>" for r in (
    "".join(f"<div class=k>{c}</div>" for c in "qwertyuiop"),
    "".join(f"<div class=k>{c}</div>" for c in "asdfghjkl"),
    '<div class="k w">Shift</div>' + "".join(f"<div class=k>{c}</div>" for c in "zxcvbnm") + '<div class="k w">Delete</div>',
    '<div class="k w">123</div><div class="k w">中 / En</div><div class="k sp">Space</div><div class="k w go">Send</div>'))
SCREENS = {
    "1_talking": scene("smile", box("DeepSeek-chan", SAID) + HINT),
    "2_working": scene("thinking", box("You", "明天要带伞吗？<div class=dots style='margin-top:14px'><span></span><span style='opacity:.6'></span>"
                                       "<span style='opacity:.3'></span></div>", True) + HINT),
    "3_typing": scene("smile", box("DeepSeek-chan", SAID) +
                      "<div class=cand><span class=on><i>1</i>谢谢你</span><span><i>2</i>谢谢</span><span><i>3</i>写写</span>"
                      "<span><i>4</i>谢</span><span><i>5</i>写</span></div>"
                      "<div class=in><span class=mode>中</span><span>好，<span class=py>xie xie ni</span><span class=cur></span></span></div>"),
    "4_choices": scene("happy", box("DeepSeek-chan", "今晚想吃什么？我陪你。") +
                       '<div class="choice pick" style="top:112px">面条</div><div class=choice style="top:204px">火锅</div>'
                       '<div class=choice style="top:296px">还不饿</div>' + HINT),
    "5_history": scene("smile", "<div class=dim></div>" + '<div class=top style="left:26px;right:auto;font-size:28px">'
                       "<span style='font-size:34px'>‹</span><span>History</span></div><div class=hist>"
                       "<div class='who u'>You</div><div>今天好累。</div>"
                       "<div class=who>DeepSeek-chan</div><div>辛苦了。先坐一会儿，水在你左手边。</div>"
                       "<div class=nt>19:40 &nbsp;You were picked up, then put down</div>"
                       "<div class='who u'>You</div><div>明天要带伞吗？</div>"
                       "<div class=who>DeepSeek-chan</div>"
                       "<div class=th>他问明天要不要带伞。先看看他住在哪里，记忆里写过奥克兰。明天早上是晴的，下午有雨，"
                       "所以他出门时不会想到带伞……</div>"
                       "<div class=tl>Read her memory: home.md</div><div class=tl>Face: smile</div>"
                       f"<div>{SAID.replace('<br>', '')}</div></div>"),
    "6_no_keyboard": scene("smile", f"<div class=box style='top:72px;height:126px;padding-top:16px'>{SAID}{LOG}</div><div class=kb>" + KEYS + "</div>"
                           "<div class=in style='top:276px;left:410px'><span class=mode>中</span><span>好，<span class=py>xie xie ni</span><span class=cur></span></span></div>"
                           "<div class=cand style='top:206px;left:410px'><span class=on><i>1</i>谢谢你</span><span><i>2</i>谢谢</span>"
                           "<span><i>3</i>写写</span><span><i>4</i>谢</span><span><i>5</i>写</span></div>", up=True),
}


def settings(face, inside):
    return f"<div class=home></div><img class=her src={face}.png><div class=set>{inside}</div>"


def tabs(on):
    return ("<div class=head><span>Settings</span><span class=x>✕</span></div><div class=tabs>" +
            "".join(f"<span class={'on' if t == on else ''}>{t}</span>" for t in ("Her", "Wi-Fi", "Screen", "Tab5")) + "</div>")


def row(label, value, more="›", at=False):
    end = "<span class=sw></span>" if value is True else f"<b>{value}</b>" + (f"<i>{more}</i>" if more else "")
    return f"<div class='r{' at' if at else ''}'>{label}{end}</div>"


SCREENS.update({
    "7_settings": settings("smile", tabs("Her") + "<div class=rows>" + row("Her agent", True) + row("Character", "DeepSeek-chan") +
                           row("Outfit", "maid", at=True) + row("On her head", "none") + row("Makeup", "none") +
                           row("Time zone", "New Zealand") + row("Engine URL", "http://192.168.1.10:1919/…") +
                           row("Engine key", "not set") + row("Engine model", "qwen38") + "</div>"),
    "8_settings_choice": settings("hoodie", "<div class=head><span>‹</span><span>Outfit</span><span class=x>✕</span></div>"
                                  "<div class=rows style='top:76px'><div class=about>What she wears, of her face's wardrobe</div>" +
                                  "".join(f"<div class='r{' on' if o == 'hoodie' else ''}'>{o}</div>"
                                          for o in ("maid", "sailor", "sweater", "hoodie", "claude_blouse")) + "</div>"),
    "9_settings_typed": settings("smile", "<div class=head><span>‹</span><span>Engine URL</span><span class=x>✕</span></div>"
                                 "<div class=rows style='top:76px'><div class=about>Where her engine answers, as Anthropic's Messages API: a "
                                 "computer at home (http://192.168.1.10:1919/v1/messages) or a service "
                                 "(https://api.anthropic.com/v1/messages)</div><div class=field>http://192.168.1.10:1919/v1/messages"
                                 "<span class=cur></span></div><div class=act><span>Cancel</span><span class=go>Save</span></div></div>"),
    "10_settings_tab5": settings("smile", tabs("Tab5") + "<div class=rows>" + row("Applications", "", at=True) + row("Version", "1.0", "") +
                                 row("Restart", "", "") + row("Reset settings", "", "") + "</div>"),
})


def cut_out(name, expression, to, outfit=None):
    """Her picture in one expression with nothing behind it: from her layers over white and over black"""
    folder = BAKE / "characters" / name / "layers"
    spec = json.loads((folder / "layers.json").read_text(encoding="utf-8"))
    # `compose` leaves out her body beyond the crop (`rest`), which the board draws: here it goes by its path instead
    rest = "../layers/rest"
    x, y, w, h = spec["layers"][rest] = spec["layers"]["rest"]
    if outfit:
        for part, place in json.loads((folder.parent / "wardrobe" / outfit / "layers.json").read_text(encoding="utf-8"))["layers"].items():
            worn = f"../wardrobe/{outfit}/{part}"
            spec["layers"][worn] = place
            spec["order"] = [worn if p in (part, f"../layers/{part}") else p for p in spec["order"]]
        x, y, w, h = spec["layers"][f"../wardrobe/{outfit}/rest"]
    size = spec["size"][0]
    spec["size"] = [size, max(size, y + h)]
    spec["order"] = [rest if part == "rest" else part for part in spec["order"]]
    state = json.loads((BAKE / "animation.json").read_text(encoding="utf-8"))["expressions"][expression]
    w, b = (np.asarray(make_layers.compose(folder, spec, state, bg)).astype(float) for bg in ((255,) * 3, (0,) * 3))
    a = np.clip(255 - (w - b).mean(-1), 0, 255)
    rgb = np.where(a[..., None] > 0, b * 255 / np.maximum(a[..., None], 1), 0)
    Image.fromarray(np.dstack([np.clip(rgb, 0, 255), a]).round().astype(np.uint8)).resize(
        (HER, round(spec["size"][1] * HER / size)), Image.LANCZOS).save(to)


def main():
    name = sys.argv[1] if len(sys.argv) > 1 else "deepseek"
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as t:
        t = pathlib.Path(t)
        for e in ("smile", "thinking", "happy"):
            cut_out(name, e, t / f"{e}.png")
        cut_out(name, "smile", t / "hoodie.png", "hoodie")
        shutil.copy(BAKE / "characters" / name / "scene.png", t)
        for screen, body in SCREENS.items():
            if len(sys.argv) > 2 and not screen.startswith(tuple(sys.argv[2:])):
                continue
            (t / "page.html").write_text(f"<!doctype html><meta charset=utf-8><style>{CSS}</style>{body}", encoding="utf-8")
            subprocess.run([EDGE, "--headless=new", "--disable-gpu", "--hide-scrollbars", "--window-size=1280,720",
                            f"--user-data-dir={t / 'profile'}", f"--screenshot={HERE / (screen + '.png')}",
                            (t / "page.html").as_uri()], check=True, capture_output=True, timeout=60)
            print(screen, Image.open(HERE / f"{screen}.png").size)


if __name__ == "__main__":
    main()
