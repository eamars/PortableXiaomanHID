# ADR-008: progress

## 2026-12-11: Claude-chan drawn closer (step 0)

- **Her calm picture:** her LoRA route on a square canvas, asked for her head and shoulders, still drew her bust (her face about 260–290 px wide; asked closer, no closer). So the picture is cut to her head and shoulders, doubled by the anime upscaler and straightened by Qwen (`make_seeds.py claude calm --from PICTURE ...`). The owner picked one of six. Her face is now about 340 px wide in her seed (215 before); the landscape face layout shows it shrunk, no longer enlarged.
- **Her seeds:** all 13 states made again, each at the first try, each changing 6–9% of the picture (12–18% before: with her face small, Qwen redrew more around it).
- **A fault found on the way:** `make_layers.py` took a state's earlier split whenever its folder existed, so the first build of her new set put her old seeds' layers under her new picture. A split now keeps the fingerprint of the picture it was made from, and is made again when the seed or the crop changes (Xiaoman's and DeepSeek-chan's splits match their seeds; all 15 of Claude-chan's did not).
- **Her pack:** 2.55 MB (3.20 MB before). `compare.py`: her board against her design differs clearly in 1.3–1.9% of pixels (0.7–1.1% before), all of it on the edges of her fine lines halfway through a head turn, where her design moves her by part of a pixel and the board by whole pixels; her new picture has more fine lines.

## 2026-12-11: Every event in words, one feed (steps 3, 4, 5, without the list of faces)

- **One feed** (`main/common/events.c`): every event is a clause about her, stamped with the time, kept 32 deep. Her own agent reads it from where it left off; `GET /events?from=N` gives it to anyone (`xh.py events [--follow]`). `wait=` is not offered: the unit's web server answers one request at a time, so a held request would stop an agent's own `/express`; an agent asks again each second instead.
- **No event drives her face:** a knock, a shake, a pickup no longer show surprised or dizzy; waking shows the face she had; a touch neither turns her eyes nor shows happy, laugh or shy. `face_view_react` and the touch counts in her next message are gone.
- **A touch, in words:** a tap; taps on one place with under 0.7 s between ("someone tapped your nose 3 times"); a hold of 0.7 s or more without moving 24 px ("someone held a finger on your left cheek for 2 seconds"); a stroke ("someone stroked you from the top of your head to your hair"). Where comes from her touch map (`touch_map.py`), baked per layout into her pack: about 4 KB a layout, 20 or so places (her forehead, eyes and eyebrows, beside her eyes, nose, cheeks, lips, chin, ears, bangs, the top of her head, hair, hair ornament, neck, chest, shoulders, the screen beside her).
- **Her own agent off** (`POST /her?on=0`, `xh.py her off`, kept in NVS): events and the chat are left to another agent. Turned on, she is told only of what happens from then on.
- **A fault found on the way:** the feed's 12 KB of buffers in internal RAM left too little for her task's 32 KB stack, and her task did not start. They are in PSRAM now; internal RAM free 79 KB (41 KB at the least).
- **On the unit** (firmware e2c7e1861f67bf94, DeepSeek-chan's pack): with her agent off, three taps on her nose, a stroke from the top of her head down her hair, a 2 s hold on her left cheek and a tap on her chest came out in those words, and her face did not change. With her on, three taps on her nose reached her as "[device] Something happened to you: at 20:25 someone tapped your nose 3 times."; she turned surprised and said her nose tickled. From the last tap to her face: 7.5 s (0.7 s for the taps to end, 3 s gathering, 1.8 s to her first thinking, the rest her turn on the local engine).

## 2026-12-11: The owner's look at DeepSeek-chan on the unit

- **An empty band at the top in portrait** (the owner's photo): her picture stopped about 17 px below the screen's top, and the AMOLED shows that black as pixels off. `bake_board.py` kept only the cut sides of her picture off the screen; the top of her head now counts as one too, so in every layout her picture reaches past the top by what a turn can move it. Every girl moved up in portrait and in the talk layout; the face layout, which cut her head already, is unchanged.
- **Her neck behind her collar:** see-through draws her collar whole, its back too, which in her picture is behind her neck. Xiaoman's set (and Claude-chan's new one) already take her body from the picture's own pixels; DeepSeek-chan's set was made before that and is now made again from her existing splits: only her `rest` layer changes, and her neck shows in front of the back of her collar as in her picture.

## 2026-12-11: Her list of faces from her pack (step 2)

- **Each expression says what it shows** (`when` in `animation.json`); `animation.py` compiles them into her pack's `faces` text, a line each, with a moment's end added from her moments ("a moment, then smile"), and where she can look. `animation.py <name> --faces` prints it.
- **Her harness makes her face tool from it:** the platform gives the list (`hx_ui_t.faces`: on the unit her pack's `faces`; on the computer `harness.exe chat --faces FILE`, else the harness's own eleven), and the tool's description names each face and what it shows. The tool's bytes are fixed for an agent's life, so the cache holds.
- **`GET /faces`** gives an outside agent the same list. `/express`'s help no longer names faces.
- **Her character files** no longer name her faces; their device paragraphs now say that a touch or a knock reaches her in words and nothing shows on her face until she chooses (they still said her face had reacted already).
- **On the unit** (firmware 22b3079e212b34e5, DeepSeek-chan's pack): `/faces` lists her 12 faces and 5 looks; asked for a dizzy face, which the old list lacked, she chose dizzy and the face showed it.
- Her "agitated" mood still rests on pout: angry comes with her new seeds (step 1).
