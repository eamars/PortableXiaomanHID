# Working on this repository

Firmware for XiaomanHID: Xiaoman's animated face on the Open Weapon Mount Computer's board (ESP32-S3, 280 × 456 AMOLED touch screen), carried by the OpenAutoTurret's pan and tilt (see the [README](README.md)). This page is for anyone, person or agent, about to change it.

The project copies the layout, rules and process of the [Open Weapon Mount Computer firmware](../OpenWeaponMountComputerFirmware/AGENTS.md), on the same board. When this page says nothing on a matter, that project's AGENTS.md is the guide, and its board code is the starting point for ours.

## The devices and the layout

A device is a folder, never a switch (ADR-015, as the Open Weapon Mount Computer firmware's ADR-035): another board is another folder in `devices/`, its own ESP-IDF project, not an `#if` in a device's code.

| Folder | What it is |
|---|---|
| `devices/face/` | **The unit**: her face on the Open Weapon Mount Computer's board |
| `devices/tab5/` | **The Tab5** (M5Stack, ESP32-P4, 1280 × 720, always landscape): an application its loader loads from the SD card (ADR-015) |
| `components/` | The parts two devices use: `unit_base` (the settings both build with, the log, why it last stopped), `screen` (the screen's one owner, its picture, what it costs), `face` (her: her pack, her layers composed into a frame, her expressions, blinks, looks and wardrobe, and the web requests about them; which layout, and where on the screen, is the device's), `events` (what happens to her, in words), `net` (Wi-Fi, a new firmware's trial, and the web interface every device serves: a device adds its own requests through `web_device_t`), `harness` (her agent). A part moves here in the change that first needs it on a second device; it has no board in it and includes nothing from a device's folder |
| `harness/`, `tools/`, `docs/` | Her agent harness; the host tools; the ADRs |

A device has its own `main/`, `sdkconfig.defaults*`, `partitions.csv`, `dependencies.lock`, and in its `components/` the drivers only it uses. Where this page says "the unit", it means `devices/face`, and `idf.py` is run in that folder.

## Build, flash

- **Build:** ESP-IDF v6.1.1, as the Open Weapon Mount Computer firmware uses. `idf.py build` in the device's folder. Run it from PowerShell or cmd: ESP-IDF refuses Git Bash (MSys).
- **Flash over Wi-Fi first** (the owner's direction, ADR-001): `venv\Scripts\python.exe tools/remote/xh.py ota` uploads `devices/face/build/XiaomanHID.bin` and waits for its trial: a new firmware is kept once it has run 30 s with its screen drawing and on the network, else the unit goes back to the one before (by 90 s at most), and `ota` says which; `xh.py face` uploads her face. USB (`idf.py -p <port> flash`, which writes her face too) is for a new partition table, a unit without Wi-Fi, or one that does not start.
- **The Tab5** (ADR-015) is never flashed by cable (`idf.py flash` refuses there): its bootloader and its loader are the Open Weapon Mount Computer's planning station's (its ADR-035, step 9). `idf.py build` in `devices/tab5` also makes `build/Xiaoman.bin`, the whole application as one file: copy it into the card's `apps/` folder and choose it in Applications (any application's Applications button, or a finger on the screen while the Tab5 switches on). After that, `xh.py ota` updates it over Wi-Fi as the unit, and `xh.py face <name>` puts a girl on its card, with the scene behind her, and makes her the one shown. Everything of hers is on the card, in `xiaoman/`; the Wi-Fi network is kept on the radio chip, one for every application.
- **The unit on the network** (ADR-009): with no network stored it waits to be set up by the QR code on its screen, read by Espressif's ESP SoftAP Prov app; the Wi-Fi driver then keeps the network. It answers at `xiaoman-<n>.local`, `<n>` its 7-digit number, shown on its Wi-Fi page; `xh.py find` lists the units, and without `--host` the tools use the one found. Setting up a unit from the flasher to talking: [docs/setting_up_a_unit.md](docs/setting_up_a_unit.md). Changing the girl on it (her face, her skin, her character, what she wears): [docs/changing_her_girl.md](docs/changing_her_girl.md).
  - `sdkconfig` is generated and not tracked. Change `sdkconfig.defaults` (the target) or `sdkconfig.defaults.esp32s3` (everything else), then delete `sdkconfig` and run `idf.py reconfigure`.
  - `main/` is built by a recursive glob: after adding or removing a source file, run `idf.py reconfigure`.
- **Host tools:** Python from the venv at the repo root (`venv/`, built from `requirements.txt`). Never a second venv.

## The face, from her pictures to the screen

Her look comes from her own pictures (`references/xiaoman/`), changed only with the local Qwen image editor (the `text_to_image_comfyui` service at `http://127.0.0.1:8191`), never redrawn in another style (ADR-001).

- `tools/face_bake/characters/<name>/`: one folder per character (Xiaoman, Claude-chan, DeepSeek-chan): her seed pictures (`seeds/`) and her layer set (`layers/`), and her own animation if she has one; Xiaoman's base picture (`base.png`), which her calm picture is made from.
- `tools/face_bake/make_base.py <name>`: makes a base picture, front on, from one of her pictures, for a character with no LoRA (Xiaoman).
- `tools/face_bake/bake_board.py [name] [--preview]`: bakes her layer set for the board, which composes them (`components/face/face_layers.c`): each at its exact place on the panel, stored as runs of each row, without what no state draws or what is never seen; each character sized and placed for each orientation: her eyes where Xiaoman's are; in landscape her face as wide as Xiaoman's, her head's sides cropped where wider; in portrait smaller where her head is wider than the screen, and then placed by the top of her head where her eyes' place would leave a band above it; no edge where her picture is cut shows; with where on her each spot of the screen is, in words, for a touch (`touch_map.py`); into `tools/face_bake/board/<name>.bin` for the `face` partition; `--preview` draws her calm face on each layout as the board draws it into `tools/face_bake/board/<name>_<layout>.png`, and her touch map beside it (`<name>_<layout>_touch.png`). `--tab5` bakes the Tab5's one layout instead, into `board/tab5/`: her whole layer set 700 px high on the left of its screen, with nothing black behind her.
- `tools/face_bake/make_scene.py <name>`: the picture behind her on the Tab5, each girl's own (`characters/<name>/scene.png`), into `board/tab5/scenes/<name>.bin`. `make` has Qwen draw the ideas for her (the prompts in the script), shown with her in front on one sheet; `take <idea> N` keeps the one picked.
- **Her layer set** (ADR-001, re-opened):
  - `tools/face_bake/make_seeds.py <name> [state ...]`: Qwen edits her calm picture (`characters/<name>/seeds/calm.png`, drawn by her LoRA route and straightened by Qwen) into each state of her face, lined up with it. The prompts are in the script. A character with no LoRA (Xiaoman) starts from her base picture instead: `make_seeds.py <name> calm` has Qwen redraw it upright, calm and on white, a few times, into `logs/seeds/<name>/` with a sheet, and `calm N` takes the one picked. What see-through is sent must show her whole head and upper torso, nothing of her cut by its top or sides (the owner's rule; the board may crop her, the pictures may not): `extend` makes her calm picture larger where it cuts her, keeping its own pixels.
  - `tools/face_bake/make_layers.py <name> [state ...]`: see-through splits each seed's head and shoulders into layers. The script keeps from each seed the parts its state changes, in `characters/<name>/layers/` with `layers.json` (where each layer sits, the order they are drawn in, her expressions as settings of the layers), and draws her expressions from the set into `logs/layers_<name>.png`: look at it after any change. Her eyes are fixed on her face: each state's eyes (and the brow on that side) are moved so their lower lid sits on calm's, since what Qwen moves there is her head, unless the state's `TAKES` names its `lids` (an eye smile, where her cheeks push the lower lid up, or a drawn sign); it says how far, and names a state whose eyes had moved far: make that seed again. It stops before splitting the rest when her calm picture cuts her or shows too little below her chin. `--draft` writes the set into `logs/layers/<name>/draft` instead, to compare before replacing hers. Her calm picture is also split uncut, for `rest`: her picture beyond the crop, which fills the screen below her shoulders. see-through is installed beside this repository (`../see-through`, with its own Python), outside it.
- **Her wardrobe** (ADR-013): `tools/face_bake/make_wardrobe.py <name> <item>` has Qwen change her calm picture into an outfit, an accessory or a look of makeup (the prompts in the script), three candidates with a sheet; `take <item> N` keeps the one picked in `characters/<name>/wardrobe/` (`wardrobe.json`: each item's kind and what it is in words; `own` marks the outfit of her own layer set). A look of makeup is all her mouths made up: `make_wardrobe.py <name> <look> --states` makes up each expression's seed (the mouths in words in `MOUTHS`, or Qwen closes them), `take <look> <state>|all N` keeps them. `make_layers.py <name> --wardrobe` splits and builds each item's layers into `characters/<name>/wardrobe/<item>/`, and `bake_board.py` stores them in her pack (`body@<item>`, `headwear@<item>`, `mouth_<state>@<look>`: a name under 32 bytes, so a look's name is short) with a preview of each (`board/<name>_<layout>@<item>.png`).
- **Her animation** (ADR-007): `tools/face_bake/animation.json` says how a face of layers moves (her expressions and their head poses, the blink and its dip, her looks and glances, her talking mouths, the moments, the ease, pass and blush times), for every character; `characters/<name>/animation.json` changes part of it for one. `animation.py <name>` checks it against her layer set and prints what it compiles to; `bake_board.py` compiles it into her pack, and the board reads it there (`her_face.c`, `load_animation`), so changing how she moves needs a new pack, not new firmware.
- **The check** (ADR-007): `tools/face_bake/render.py` draws a frame from her design (`Design`) and from her pack as the board composes it (`Board`); `compare.py <name> [--pack PATH] [--out NAME]` draws every state her animation reaches and frames of every change both ways, in every layout, and compares them (`logs/compare_<name>.json`, `.png`, about 2 minutes; `--tab5` for its layout, 3 minutes); `check_board.py <name> [expression ...]` checks `Board` against the unit's own screen (her pack on the unit, portrait, nobody touching her; `--tab5` for the Tab5). `animate.py <name> <script.json> [--layout L] [--seed N] [--unit]` draws her animation on the computer, the board's clock copied (expressions, moments, looks, glances, blinks, lid passes, blush), into `logs/animate_<name>.gif`, from a script as `xh.py record` takes it (`animate_check.json`); her random choices come from the seed, as the board's do when its clock is stopped with it (`/clock?run=0&seed=N`), so `--unit` records the same on the unit and compares them frame by frame: preview her motion here, not on the unit (talking, layout moves and her bangs' swing are not drawn). `lifecycle.py <name> [--layout L]` follows every change from one of her expressions to another through the same clock and says what goes wrong (a layer her pack lacks, a blink over a shut eye, a moment that does not settle, a blush left behind), and draws her changes between blush skins frame by frame (`logs/lifecycle_<name>.png`): run it after any change to her expressions or to how the board moves her. `bench_board.py [label]` times the board's composing under one fixed workload of her looks and expressions (`logs/bench_board.jsonl`; `--tab5` for the Tab5).
- `tools/face_bake/analyse_pack.py <name>`: what her baked pack holds and what the board does with it, per layout: where the bytes go, layers no state draws, pixels always hidden, pixels a whole frame visits (`logs/pack_<name>.json`). Takes about a minute and a half a character.

## Where the unit's code goes

`devices/face/main/` is in folders by role, as in the Open Weapon Mount Computer firmware.

| Folder | What belongs there |
|---|---|
| `app/` | `app_main`: start-up order and wiring; the build-time settings |
| `board/` | Bring-up of the board: panel and touch, the LVGL port, the panel flush; the pins |
| `common/` | Helpers with no UI: settings in NVS, small data structures |
| `services/` | Each owns its state and one task, and starts at boot without the UI: Wi-Fi, the power manager, the link to Xiaoman |
| `ui/core/` | What goes over her face (`over_her.h`); the settings pages, value editor, confirmation and theme, from the Open Weapon Mount Computer |
| `ui/views/` | What is on screen: her face (`components/face`) in the unit's layouts, and her bubble; the power button's menu and her settings over it |
| `skins/` | The Claude and DeepSeek skins' button trims, copied from the Open Weapon Mount Computer |
| `tools/` | Device tests and diagnostics: the remote control over Wi-Fi |
| `fonts/` | Generated fonts: the bubble's, by `tools/fonts/make_bubble_font.py` (Node.js; once, `npm install --prefix tools\fonts lv_font_conv`) |

On the computer, `tools/remote/xh.py` drives the unit over Wi-Fi: her commands, the display's numbers (`measure`), the screen as LVGL draws it (`screen`), a recording of her frame by frame into a GIF (`record`, from a script such as `tools/remote/interaction.json`), the log, uploads; what happens to her in words (`events`), as her agent is told; her own agent on or off (`her`), for another agent to drive her; the units on the network (`find`). `GET /wardrobe` and `POST /wear?item=` dress her (ADR-013; `item=none&kind=accessory|makeup` takes one off); `/status` says the last crash's task and backtrace, read from the core dump in flash. `tools/remote/rtt.py run` times her round trip from an event to what she shows, per kind of event and state of the screen (`--when dimming|edge|dark`), and `table` compares runs (ADR-012). `GET http://xiaoman-<n>.local/` lists the unit's own commands.

Her settings (ADR-009) are described once, in `devices/face/main/app/settings.c`: the pages on the device (the power button held, then Settings) and the page in a browser (`http://xiaoman-<n>.local/settings`) are both built from that table, and each setting stays stored where its module keeps it. A new setting is a line there. Her pages wear the skin of the girl whose face is on the unit (her pack's `name`): there is no skin setting, so a new skin is a new face uploaded.

The unit's own drivers go in `devices/face/components/`.

## The agent harness

`harness/` is her agent harness (ADR-002), in plain C: `core/` is the same code for the computer and the unit, and reaches the system only through `platform/plat.h`; `platform/host/` is the computer's side.

- **Build on the computer:** `powershell harness\build.ps1` (MSVC Build Tools, with ESP-IDF's CMake and Ninja) makes `harness\build\harness.exe`.
- **Talk to her:** `harness\build\harness.exe chat --settings harness\settings\local.json --data logs\harness\<name> --stats logs\harness\<name>_stats.jsonl`. Type a message, or pipe a file of them; `/status`, `/compact`, `/wait SECONDS` and `/quit` go to the harness. `--quiet SECONDS` and `--budget TOKENS` change those settings for one run, to test compaction.
- **The engine** in `harness/settings/local.json` is the local one on port 1919 (Anthropic's Messages API). Her character is in `harness/characters/`.
- **On the unit** (ADR-003) the same core runs as the `her` service (`devices/face/main/services/her.c`, built through `components/harness/`), with her storage on the `harness` partition at `/h`. Give her settings and character with `venv\Scripts\python.exe tools/remote/xh.py harness-setup --tz <POSIX time zone>` (it puts this computer's address in for the engine; neither goes into the repository). Talk to her at `http://xiaoman-<n>.local/chat`, or `xh.py chat "text"`; `xh.py file <path>` reads her files (`claude_chan/conv/000001.jsonl`, ...); `xh.py backup <folder>` copies all of her storage to this computer and `restore <folder>` puts it back, each file checked. Her storage is LittleFS (ADR-010). Each character keeps her own data folder, named by her character file; `xh.py harness-setup harness/settings/deepseek.json` switches the unit to DeepSeek-chan (and her face must be uploaded with her).
- **Her wardrobe** (ADR-013): her `dress` tool is made from her face pack's wardrobe; on the unit she dresses through her settings (`settings_set_by`, said as hers), and each change, by anyone, is an event in her feed saying who made it. On the computer, `harness.exe chat ... --wardrobe FILE` (lines `<kind><TAB><name><TAB><what it is>`) gives her one to try.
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
