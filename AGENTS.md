# Working on this repository

Firmware for XiaomanHID: Xiaoman's animated face on the Open Weapon Mount Computer's board (ESP32-S3, 280 × 456 AMOLED touch screen), carried by the OpenAutoTurret's pan and tilt (see the [README](README.md)). This page is for anyone, person or agent, about to change it.

The project copies the layout, rules and process of the [Open Weapon Mount Computer firmware](../OpenWeaponMountComputerFirmware/AGENTS.md), on the same board. When this page says nothing on a matter, that project's AGENTS.md is the guide, and its board code is the starting point for ours.

## Build, flash

- **Build:** ESP-IDF v6.1.1, as the Open Weapon Mount Computer firmware uses. `idf.py build`. Run it from PowerShell or cmd: ESP-IDF refuses Git Bash (MSys).
- **Flash over Wi-Fi first** (the owner's direction, ADR-001): `venv\Scripts\python.exe tools/remote/xh.py ota` uploads `build/XiaomanHID.bin` and checks that the unit restarted into it; `xh.py face` uploads her face. USB (`idf.py -p <port> flash`, which writes her face too) is for a new partition table, a unit without Wi-Fi, or one that does not start.
- **The unit's Wi-Fi network** is the one the Open Weapon Mount Computer's firmware set up on it (the Wi-Fi driver keeps it in NVS). It answers at `xiaoman.local`.
  - `sdkconfig` is generated and not tracked. Change `sdkconfig.defaults` (the target) or `sdkconfig.defaults.esp32s3` (everything else), then delete `sdkconfig` and run `idf.py reconfigure`.
  - `main/` is built by a recursive glob: after adding or removing a source file, run `idf.py reconfigure`.
- **Host tools:** Python from the venv at the repo root (`venv/`, built from `requirements.txt`). Never a second venv.

## The face, from her pictures to the screen

Her look comes from her own pictures (`references/xiaoman/`), changed only with the local Qwen image editor (the `text_to_image_comfyui` service at `http://127.0.0.1:8191`), never redrawn in another style (ADR-001).

- `tools/face_bake/characters/<name>/`: one folder per character (Xiaoman, Claude-chan, DeepSeek-chan): her base picture (`base.png`), where her eyes and mouth are on it (`face.json`), and the edits her parts are cut from.
- `tools/face_bake/make_base.py <name>`: makes her base picture, front on, on black, from one of her pictures (Claude-chan's and DeepSeek-chan's are in the Open Weapon Mount Computer's `docs/user_manual/explore/art/`).
- `tools/face_bake/make_parts.py <name> [part ...]`: asks Qwen for each state of the eyes and the mouth, on that part's band of the picture only (given the whole picture, Qwen turns her head), moves each edit back onto the base and asks again when an edit redrew too much. The prompts are in the script.
- `tools/face_bake/bake.py [name ...]`: cuts the parts with a soft edge into `tools/face_mockup/parts/<name>/`, every character scaled so her eyes sit where Xiaoman's do.
- `tools/face_bake/check_parts.py [name ...]`: how far each part's colour is off from her base picture where it shows (`bake.py` matches each edit's tone to the base; this measures what is left), and a sheet of every part as the board blends it, with its box, in `logs/parts_<name>.png`: look at it after changing a part, an edit or a box (`face.json`).
- `tools/face_bake/bake_board.py [name] [--preview]`: for a character with a layer set (Claude-chan, DeepSeek-chan, Xiaoman), bakes her layers for the board, which composes them (`main/ui/core/face_layers.c`): each at its exact place on the panel, stored as runs of each row, without what no state draws or what is never seen; each character sized and placed for each orientation so her head fits the screen and no edge where her picture is cut shows; with where on her each spot of the screen is, in words, for a touch (`touch_map.py`); `--preview` draws her calm face on each layout into `tools/face_bake/board/<name>_<layout>.png`, and her touch map beside it (`<name>_<layout>_touch.png`); for the others, it bakes her face for the board, at the panel's pixels in LVGL's formats, each part cut to where it differs from her picture, into `tools/face_bake/board/<name>.bin` for the `face` partition.
- **Her layer set** (ADR-001, re-opened), which is to replace the per-state edits:
  - `tools/face_bake/make_seeds.py <name> [state ...]`: Qwen edits her calm picture (`characters/<name>/seeds/calm.png`, drawn by her LoRA route and straightened by Qwen) into each state of her face, lined up with it. The prompts are in the script. A character with no LoRA (Xiaoman) starts from her base picture instead: `make_seeds.py <name> calm` has Qwen redraw it upright, calm and on white, a few times, into `logs/seeds/<name>/` with a sheet, and `calm N` takes the one picked. `wide` (made only when named) is her calm picture extended at the sides and the top, for a character whose picture cuts her hair or headdress (DeepSeek-chan).
  - `tools/face_bake/make_layers.py <name> [state ...]`: see-through splits each seed's head and shoulders into layers. The script keeps from each seed the parts its state changes, in `characters/<name>/layers/` with `layers.json` (where each layer sits, the order they are drawn in, her expressions as settings of the layers), and draws her expressions from the set into `logs/layers_<name>.png`: look at it after any change. Her eyes are fixed on her face: each state's eyes (and the brow on that side) are moved so their lower lid sits on calm's, since what Qwen moves there is her head; it says how far, and names a state whose eyes had moved far: make that seed again. `--draft` writes the set into `logs/layers/<name>/draft` instead, to compare before replacing hers. Her calm (or wide) picture is also split uncut, for `rest`: her picture beyond the crop, which fills the screen below her shoulders. see-through is installed beside this repository (`../see-through`, with its own Python), outside it.
- **Her animation** (ADR-007): `tools/face_bake/animation.json` says how a face of layers moves (her expressions and their head poses, the blink and its dip, her looks and glances, her talking mouths, the moments, the ease, pass and blush times), for every character; `characters/<name>/animation.json` changes part of it for one. `animation.py <name>` checks it against her layer set and prints what it compiles to; `bake_board.py` compiles it into her pack, and the board reads it there (`face_view.c`, `load_animation`), so changing how she moves needs a new pack, not new firmware.
- **The check** (ADR-007): `tools/face_bake/render.py` draws a frame from her design (`Design`) and from her pack as the board composes it (`Board`); `compare.py <name> [--pack PATH] [--out NAME]` draws every state her animation reaches and frames of every change both ways, in every layout, and compares them (`logs/compare_<name>.json`, `.png`, about 2 minutes); `check_board.py <name> [expression ...]` checks `Board` against the unit's own screen (her pack on the unit, portrait, nobody touching her). `bench_board.py [label]` times the board's composing under one fixed workload of her looks and expressions (`logs/bench_board.jsonl`).
- `tools/face_bake/analyse_pack.py <name>`: what her baked pack holds and what the board does with it, per layout: where the bytes go, layers no state draws, pixels always hidden, pixels a whole frame visits (`logs/pack_<name>.json`). Takes about a minute and a half a character.
- `tools/face_mockup/index.html`: the face as the board would draw it, at the panel's size, in both orientations, with the speech bubble and a view of what the board would redraw. Serve it with `venv\Scripts\python.exe tools/face_mockup/serve.py` (caching off) and open `http://localhost:8765`. `vector_sketch.html` beside it is an early sketch drawn with shapes, kept only for its motion.

## Where code goes

`main/` is in folders by role, as in the Open Weapon Mount Computer firmware.

| Folder | What belongs there |
|---|---|
| `app/` | `app_main`: start-up order and wiring; the build-time settings |
| `board/` | Bring-up of the board: panel and touch, the LVGL port, the panel flush; the pins |
| `common/` | Helpers with no UI: settings in NVS, small data structures |
| `services/` | Each owns its state and one task, and starts at boot without the UI: Wi-Fi, the power manager, the link to Xiaoman |
| `ui/core/` | The face's engine: the parts, the springs, the expressions |
| `ui/views/` | What is on screen: the face, and any page besides it |
| `tools/` | Device tests and diagnostics: the remote control over Wi-Fi |
| `fonts/` | Generated fonts: the bubble's, by `tools/fonts/make_bubble_font.py` (Node.js; once, `npm install --prefix tools\fonts lv_font_conv`) |

On the computer, `tools/remote/xh.py` drives the unit over Wi-Fi: her commands, the display's numbers (`measure`), the screen as LVGL draws it (`screen`), a recording of her frame by frame into a GIF (`record`, from a script such as `tools/remote/interaction.json`), the log, uploads; what happens to her in words (`events`), as her agent is told; her own agent on or off (`her`), for another agent to drive her. `GET http://xiaoman.local/` lists the unit's own commands.

Our own drivers go in `components/`.

## The agent harness

`harness/` is her agent harness (ADR-002), in plain C: `core/` is the same code for the computer and the unit, and reaches the system only through `platform/plat.h`; `platform/host/` is the computer's side.

- **Build on the computer:** `powershell harness\build.ps1` (MSVC Build Tools, with ESP-IDF's CMake and Ninja) makes `harness\build\harness.exe`.
- **Talk to her:** `harness\build\harness.exe chat --settings harness\settings\local.json --data logs\harness\<name> --stats logs\harness\<name>_stats.jsonl`. Type a message, or pipe a file of them; `/status`, `/compact`, `/wait SECONDS` and `/quit` go to the harness. `--quiet SECONDS` and `--budget TOKENS` change those settings for one run, to test compaction.
- **The engine** in `harness/settings/local.json` is the local one on port 1919 (Anthropic's Messages API). Her character is in `harness/characters/`.
- **On the unit** (ADR-003) the same core runs as the `her` service (`main/services/her.c`, built through `components/harness/`), with her storage on the `harness` partition at `/h`. Give her settings and character with `venv\Scripts\python.exe tools/remote/xh.py harness-setup --tz <POSIX time zone>` (it puts this computer's address in for the engine; neither goes into the repository). Talk to her at `http://xiaoman.local/chat`, or `xh.py chat "text"`; `xh.py file <path>` reads her files (`claude_chan/conv/000001.jsonl`, ...). Each character keeps her own data folder, named by her character file; `xh.py harness-setup harness/settings/deepseek.json` switches the unit to DeepSeek-chan (and her face must be uploaded with her).
- **Her data folder** holds the transcripts (`conv/`, one message per line, exactly as sent: never edit them, or the cache and her thinking no longer match), her memory files (`memories/`) and `state.json`.

## The board and the agent

The owner's rule (ADR-008): what happens without a thought is the board's; whatever needs a thought is the agent's.

- **The board's:** what a body does by itself: her blinks and glances, her bangs swinging with the motion, the screen staying upright, the screen dark while she lies face down.
- **The agent's:** every answer to what happens to her. A touch, a knock, a shake, being picked up or waking never changes her face by itself: each reaches the agent as an event in words (for a touch, where on her and how), and her face shows what the agent chooses.
- **One interface, for any agent:** the controls her own agent uses (her expression, where she looks, what she says) and the events she is told of are offered over the network too, so another agent can drive the unit the same way when hers is not running, or use the unit as its face and senses.

## Decisions and ADRs

Work is planned and recorded as architecture decision records in [docs/developments_plans](docs/developments_plans/README.md), in the Open Weapon Mount Computer firmware's form: plain words; what we want, the owner's direction, what we know (measured or checked), what we do, how the unit shows it works. An ADR is approved by the owner before work starts, and one is open at a time.

## Do not

- Do not reuse a log tag for something else: device tests match on log lines.
