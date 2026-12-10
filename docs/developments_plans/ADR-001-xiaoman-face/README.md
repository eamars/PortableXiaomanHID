# ADR-001: Xiaoman's face, and how the board draws it

**Status: Built** (2026-12-10). First built 2026-12-10; re-opened the same day for her assets as layers, built for Claude-chan and closed by the owner on 2026-12-10. Xiaoman, Claude-chan and DeepSeek-chan, in both orientations, on the owner's test unit; Claude-chan drawn from her layers. What was built and measured is in [progress.md](progress.md). Its polish items and what the re-opening left are parked in the [index](../README.md#parked).

## What we want

Xiaoman's face on the board's screen, alive: she blinks, looks around and at you, changes expression and talks, smoothly. Like M5Stack's StackChan, whose face sits on a pan and tilt body, but with her face, not a cartoon. The same for Claude-chan and DeepSeek-chan, from their pictures in the Open Weapon Mount Computer's user manual.

## The owner's direction

- **Her own look.** The face keeps the visual style of her pictures (`references/xiaoman/`). New pictures of her come from the local Qwen image editor, working from her pictures, not from a redrawing in another style.
- **Both orientations, landscape first.** The rig may mount the screen either way.
- **The cheapest way to draw it** that is still smooth: real-time rendering on the ESP32-S3 may be too expensive.
- **No speaker:** what she says is shown in a speech bubble.
- **Later:** Xiaoman connects to the unit and chooses what the face shows.
- **Claude-chan and DeepSeek-chan too**, made the same way from their pictures (`OpenWeaponMountComputerFirmware/docs/user_manual/explore/art/`).
- **The plan, in three steps** (2026-12-10). This ADR is the first.
  1. The face on the present hardware: a proof of concept that measures the rendering and the interactions.
  2. An agent harness for each girl: her system prompt, reasoning steps, a small database and tools (online search, moving the turret, taking pictures).
  3. The unit mounted on the turret, the agent moving it.
- **Xiaoman first, and one girl per build** (2026-12-10).
- **The unit runs the agent harness; no inference runs on the ESP32** (2026-12-10). Xiaoman's model runs on a local API (the 5090 in DSH), Claude-chan's on the Claude API, DeepSeek-chan's on the DeepSeek API. The firmware changes only when the prompts or the tools do.
- **In the proof of concept, a web backend drives the face** (2026-12-10).
- **Tests of the unit go over Wi-Fi first**, from this ADR on (2026-12-10); USB is for flashing and for when Wi-Fi is down.

## What we know

**The board** (the Open Weapon Mount Computer's; its display RCA, measured): a full-screen redraw (280 × 456, RGB565, 255,360 bytes) costs about 50 ms in LVGL, render and QSPI flush together, so about 17 full frames a second. Landscape costs more: the panel's controller cannot rotate, so LVGL rotates in software (render about 51 ms against 43 ms unrotated). What makes the screen fast is redrawing less of it.

**StackChan** (M5Stack's product page): an ESP32-S3 (CoreS3) with a 320 × 240 screen on two servos, 360° pan and 90° tilt. The face is simple shapes on a plain background; the body's servos move the head.

**Qwen edits of her picture** (probed 2026-12-10, `tools/face_bake/`):
- From her selfie, one edit gave a front-facing head-and-shoulders picture in her own style, with the bob, blue eyes, mole and whale-tail logo (`tools/face_bake/characters/xiaoman/base.png`). The same from one picture each of Claude-chan and DeepSeek-chan, cut around the face and upscaled first (their faces are about 120 px wide in a 640 px picture).
- An edit such as "close her eyes" draws the change in her style, but it redraws the whole picture and moves it by 1 or 2 px. Moved back, 2 to 3% of the picture still differs by more than 24/255, mostly re-inked lines. Close around the edited part it differs more (about 12% of pixels within 40 px of the eyes): Qwen also retouches the lids, the blush and nearby strands. So a part must be cut with a generous margin and a soft edge.
- Asked to look left or right, given the whole picture, Qwen turned her whole head (her ear, hair and eyes moved), whatever the prompt said. Given only the band of the picture with her eyes, it moves only the irises. So every part is now edited on its band: the eyes, or the mouth with room around it. On a band an edit takes 6 to 15 s once the model is loaded (80 s on the whole picture).
- About one edit in six still redraws its band (moved more than 8 px, or more than 25% of it changed, against 11 to 19% for a good one). `make_parts.py` asks again, up to three times, and keeps the best.
- Inpainting with a mask (Anima Turbo) keeps every pixel outside the mask, but its eyes are drawn in another hand (glossy, heavy lashes). Not her style; not used.

## The options for drawing her

| Approach | Cost on the board | Her look | Verdict |
|---|---|---|---|
| Live2D | A deformed textured mesh each frame, every frame full screen; the Cubism runtime is closed and has no ESP32 build | Needs a rigged model made by hand | No |
| Drawing her with shapes each frame (the vector sketch, `tools/face_mockup/vector_sketch.html`) | Full redraws, under 17 a second | A redrawing in another style | No |
| Video clips per expression (MJPEG) | No JPEG hardware on the S3; about 30 to 50 ms a frame to decode; fixed clips, no smooth change between them | Hers | No |
| **Her picture once, and small parts swapped on it** | Only the eye and mouth rectangles (and the bubble) are redrawn: 5 to 11% of the screen a frame on average, measured in the mockup | Hers: every part is a Qwen edit of her picture | **Proposed** |

## What we will do (proposed)

**On the computer, once (`tools/face_bake/`):**
1. `make_base.py` makes each character's base picture from one of her pictures. `make_parts.py` asks Qwen for each state of each part from that base picture, on the part's band: the eyes closed, half closed, happy, wide, looking left, right, up and down, sad, annoyed; the mouth saying "ah", talking, "o", laughing, frowning, pouting. Each edit is moved back onto the base and kept.
2. `bake.py` cuts each part (an eye with its brow, or the mouth) with a soft edge, so the open eyes and the closed smile are parts too, cut from the base itself. For the board it will also write them in LVGL's image format (RGB565 with an 8-bit alpha, as the Open Weapon Mount Computer's skins already are), sized for each layout.

**On the board:**
- The base picture is drawn once, when the layout changes.
- Each part is an LVGL image over it. Changing state is a cross-fade of about 50 to 130 ms between two sprites inside that rectangle; a blink is half closed, closed, half closed, open, in about 250 ms.
- Expressions, blinking and looking around run on timers with a little randomness, as in the mockup.
- **The head moves with the turret, not on the screen.** She turns towards what she looks at, as StackChan does. The screen never redraws for head movement.
- **A small command interface** (proposed): set an expression, look somewhere, say a text, and report touches back, over Wi-Fi beside the remote control the Open Weapon Mount Computer already has. The web backend drives the face through it in the proof of concept, a script tests the face through it, and the harness of step 2 calls it on the unit.
- **Against burn-in** (proposed): an AMOLED holding the same picture for hours burns it in, the hair and the face's outline first. She sleeps when nobody is around (a touch wakes her), dims when idle, and her picture shifts by a pixel or two now and then.
- **The speech bubble** is an LVGL label typed out a few characters at a time while the mouth talks. In landscape the face slides to the right and zooms out a little to make room, in a fixed 0.4 s eased move (12 full redraws at 30 frames a second); in portrait the face sits high enough for the bubble to fit over her shoulders, so nothing moves.

**What it costs**, measured in the mockup: its own animation stepped at 30 frames a second for 90 s per case, auto-play cycling the expressions and two spoken lines, for each of the three characters. The share of the screen the board would redraw:

| | Average | Idle | Talking | Frames with a full redraw | Frames with nothing to redraw |
|---|---|---|---|---|---|
| Landscape | 9 to 11% | 5 to 7% | 22 to 23% | 3.6% (the bubble's slide) | 76 to 77% |
| Portrait | 5% | 2% | 12.5% | none | 75 to 79% |

The busiest partial frame (a blink, a mouth change and the bubble's text at once) is 47 to 67% of the screen. At the level view's measured cost of about 50 ms a full screen, that is an average of 3 to 6 ms a frame and at most about 34 ms: within 30 frames a second, with the busiest frame at the edge. To be measured on the board. (A first version moved the face with a spring that took over a second to settle: 17 to 20% of frames were full redraws. The fixed-length move replaced it.)

**Storage:** one character's parts for one layout are about 2 MB (an eye about 75 KB in RGB565 with alpha, 11 states each; a mouth about 35 KB, 7 states). After the two 4 MB OTA slots, the 16 MB flash has about 4.9 MB free for a data partition. With one girl per build, her master set and a Chinese font for the bubble (GB2312 at 20 px, 4 bits, about 1 to 2 MB) fit. As built (progress.md): both landscape layouts are baked, each part cut to where it differs from her picture, 2.2 MB in all for Xiaoman, and copied into PSRAM at start, as parts read through the flash cache drew too slowly. That leaves 4.7 MB of PSRAM for the harness of step 2.

## Left open

- **Looking around is in five steps** (centre, left, right, up, down), cross-faded. A smooth gaze needs the irises as their own layer: one more edit ("her eyes without irises") and an iris sprite moved under the lids. Worth it if the five steps look stiff on the unit. (Built: her own irises move over the blank whites, in steps, as cuts; see progress.md.)
- **The board numbers above come from the Open Weapon Mount Computer's level view**, not from this face. The first build measures them for the face. (Measured; see progress.md.)
- **For step 2, noted here so they are not lost** (carried into [ADR-002](../ADR-002-agent-harness/README.md)):
  - The API keys live on the unit, in flash anyone with the unit and a USB cable can read (the project uses no flash encryption). The owner accepts this on the owner's own test unit (2026-12-10).
  - The prompts could live in a file the web backend or the remote control replaces over Wi-Fi, so a change of prompt needs no new firmware (proposed).
  - The turret: the agent's tools reach only pan and tilt, within limits and at a bounded speed, and never the actuator. The turret's own interface enforces it, not a prompt. Pictures need no permission in this project, on the local model or the APIs (the owner, 2026-12-10).
  - Claude's web search runs on Anthropic's side, so the unit only declares it. Whether DeepSeek's API has a search of its own is not checked; if not, the unit calls a search service itself.

## To re-open later: a Live2D-like face from her picture

The owner will re-open this ADR for it (2026-12-10). Two open projects may remove both reasons Live2D was set aside above: her art is a flat picture, and the Cubism runtime is closed. What follows is the projects' own descriptions (read 2026-12-10), not tried.

- **[see-through](https://github.com/shitagaki-lab/see-through)** (shitagaki-lab; SIGGRAPH 2026, arXiv 2602.03749; Apache-2.0).
  - **What it does:** splits one anime illustration into up to 23 layers (hair, face, eyes, clothing, accessories), with what each layer hides painted in and the draw order inferred, into a layered PSD with depth maps and masks.
  - **How:** SDXL-based transparent-layer diffusion, a depth model and SAM segmentation.
  - **Needs:** Python and PyTorch, and about 12 to 16 GB of GPU memory (8 to 10 GB with offloading or 4-bit weights).
  - **Leaves out:** rigging.
- **[psd2live](https://github.com/tsunehimatoi/psd2live)** (tsunehimatoi; the editor GPL-3.0, its runtime and several exports MIT).
  - **What it does:** rigs a layered PSD automatically, with meshes from the layers' outlines, deformer chains, facial parameters, a skeleton from the layers' names, and hair and cloth physics.
  - **Output:** Cubism `.moc3` / `.model3.json` or its own `.p2lrt` container.
  - **Its runtime:** in Rust, MIT, with C and C++ bindings among others, plays the meshes, deformers, parameters and physics without Live2D's SDK.
  - **Needs:** Java 21 (installers bundle it).

**What it could give:**
- **The art:** her picture, cut into layers by see-through (her style kept, as the Qwen path keeps it).
- **The rig:** psd2live from those layers.
- **The player:** a puppet played by an open runtime, which we can read, or port to the ESP32-S3, or learn from to write a small player of our own.
- **On the board:** software drawing of a deformed mesh, every frame full screen (the cost noted under the options above), so a measurement on the unit decides how much of it the board can draw.

## Re-opened: her assets as layers, from Qwen and see-through (2026-12-10)

**The owner's direction:**
- Re-open this ADR with the two references above, and start with Claude-chan.
- **The purpose:** see-through is for making her assets, not for rendering her as Live2D. Layers of her face, and of some body parts, cut from one picture, give more natural and consistent assets than an edit per state. They give more combinations, and more moving parts for different uses, with less work to prepare.
- **Combine the two:** Qwen makes seed pictures of her (as many as needed), and see-through splits them into layers.
- **Her head moves with the turret; the screen animates her face.** But when she looks aside, her face turns a little on the screen too: eyes moving alone in a still face look wrong. The turret does the large turns.

**Why** (what this ADR ran into, under "Qwen edits" above and in progress.md):
- Each state was a separate Qwen redraw of a band. Each came back with its colour drifted, its lines re-inked or her jaw moved, which the tone fit, the shape masks and the retries patch afterwards.
- Every gaze step, blink and expression is a whole picture of an eye box, so the states multiply.
- Layers cut from one picture match by construction, and combine: the irises slide anywhere under the lids, the brows move on their own, and an expression becomes a setting of layers rather than a new picture.

**What we know:**
- **see-through's parts:** it splits an illustration into up to 23 parts (front hair, back hair, face, eye whites, irises, eyelashes, eyebrows, mouth, ears, neck, clothes, …), with what each hides painted in, and depth.
- **How we'd run it:** on the RTX 4090 beside the engine's GPU (16 GB free; it needs 12 to 16 GB), about 2 to 3 minutes a picture by its demo.
- **What it can't give:** it splits only what the picture shows. Closed lids, an open mouth, teeth and a laugh come from Qwen seeds of her in those states, split the same way, or from bending layers. Both eyes are likely one layer, and the mouth one layer.
- **The board** (the test in progress.md):
  - Bending her picture costs about 400 ns a pixel as tested.
  - The eyes, brows and mouth are about a fifth of the screen in landscape, so bending them fits within 30 frames a second.
  - The whole screen bent each frame ran at 11 frames a second; with the head on the turret, that isn't needed.

**What we did, in order** (built; progress.md):
1. **The asset test, on the computer:**
   - Qwen makes seeds of Claude-chan: her base picture, eyes closed, mouth open, laughing.
   - see-through splits each into layers.
   - We look at whether the layers keep her style, line up across seeds, and are fine enough (eye parts, lids, mouth).
   - It needs see-through's code and weights, downloaded with the owner's leave, into its own folder outside the repository.
2. **The asset pipeline,** if the layers are good: `tools/face_bake/` makes her layer set (each part, its states, where it sits) from the seeds, in place of the per-state edits.
3. **The board composes the layers:** the irises move under the lids, the lids and the mouth are bent or swapped, and the brows move on their own, each redrawing only its own rectangle.
4. **psd2live is set aside** until it is clear its rig adds something a layer composer doesn't.

## How the unit shows it works

- On the unit, in each orientation: she blinks, looks around, changes expression and talks with the bubble, and nothing stutters.
- The display profiler (from the Open Weapon Mount Computer's firmware) shows the share of the screen flushed and the frame rate. Pass: 30 frames a second or more while idle and while talking, with no full-screen flush except on a layout change.
