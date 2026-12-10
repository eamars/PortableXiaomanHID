# ADR-001 progress

## 2026-12-10: the first build, Xiaoman in landscape

On the owner's test unit (the Open Weapon Mount Computer's board), over Wi-Fi.

**Built:**
- `tools/face_bake/bake_board.py` bakes her face for the board: for each landscape layout (her face alone; her face beside the bubble) the base picture and every part's states, at the panel's pixels, RGB565 and RGB565 with an alpha plane. Each part is cut to the rectangle where it differs from the base picture, so looking aside is a small rectangle around the irises, and the open eyes and the smile are the base picture itself. Xiaoman: 54 pictures, 2.2 MB, in a `face` partition after the two OTA slots (4.9 MB).
- The firmware: the panel, touch and flush from the Open Weapon Mount Computer's firmware; the face pack, copied from flash into PSRAM at start; the parts, each two LVGL images in a fixed order, cross-fading; blinking, glancing, looking at a touch and reacting to it (a tap: happy or laughing; three taps: shy); the ten expressions of the mockup; the bubble, typed out while the mouth talks, with the face's move between the layouts; Wi-Fi with the network already on the unit; the remote control over HTTP.
- `tools/remote/xh.py` drives the unit: the commands, `ota` and `face` uploads, `screen` (the screen as LVGL draws it), `log`, `measure`.

**Measured on the unit** (`xh.py measure`, 90 s, the demo cycling expressions and lines; a refresh redraws every area changed since the one before):

| | Refreshes a second | Average refresh | Longest refresh | Screen redrawn per refresh | Full redraws |
|---|---|---|---|---|---|
| Idle (blinks, glances, expression changes) | 3.9 | 16.9 ms | 29.5 ms | 33% | none |
| Talking | 25.9 | 5.3 ms | 29.1 ms | 9% | none |
| Windows with a move between layouts | 12.4 | 17.0 ms | 71.5 ms | 29% | 75, all during moves |

The pass line (30 frames a second idle and talking, no full redraw except on a layout change) is met. The move itself runs at about 14 frames a second: each of its frames is the whole screen, scaled.

**What made the difference**, each measured on the unit with eight expression changes:

| Change | Average / longest refresh |
|---|---|
| First build: parts read from flash, draw buffers in PSRAM, anti-tearing on, 160 MHz | 57 / 92 ms |
| The face copied into PSRAM | 49 / 83 ms |
| Anti-tearing off | 26 / 39 ms |
| 240 MHz (the Open Weapon Mount Computer's firmware sets it through its power manager, which this firmware does not use) | 25 / 34 ms |
| LVGL's draw buffers a 48-row band in internal RAM, not a full frame in PSRAM | 19 / 30 ms |

- The first build reordered a part's two images to cross-fade, and LVGL redraws the whole screen when the order changes: every blink was a full redraw. The two images now keep their order.
- Anti-tearing (the Open Weapon Mount Computer's ADR-002) waits, before each area it sends, for the panel's scan to pass it: 9 ms on average, up to 17. The face sends two to four small areas a refresh, so the waits were half of each refresh. With anti-tearing on and the band buffers it is worse (70 ms), as there are more areas to wait for. The face runs with it off; `POST /tear_free?on=1` turns it on to compare.
- Internal RAM left: 142 KB free, 108 KB at the lowest. PSRAM: 4.7 MB free.

**Uploads over Wi-Fi:** firmware (1.3 MB) in about 25 s; her face (2.2 MB) in 21 s. Both restart the unit into the new one.

**Left:**
- The owner's look on the unit: whether a tear line ever shows with anti-tearing off, whether the move between the layouts looks smooth enough at 14 frames a second, how touches feel, and her look at the panel's own size.
- Once the bubble did not show in a picture taken while she talked; the same sequence again showed it. Explained in the next entry.
- The proposed burn-in measures (sleep when nobody is around, dimming, a shift of a pixel or two).

## 2026-12-10: portrait, crisp eyes, Chinese in the bubble

**Portrait.** The face is baked for a third layout, her head and shoulders at 280 × 456, with the bubble below her chin. `POST /rotate?deg=0|90|180|270` turns the face and keeps the choice in NVS; the view is rebuilt in place. 90 s demo over Wi-Fi: idle 6.6 refreshes a second, average 9.8 ms, longest 21.8 ms; talking 25.7 a second, average 3.9 ms, longest 20.7 ms; no full redraw.

**Her eyes.** The owner saw blurred edges around her eyes when she looked aside, and her two eyes not matching. The cause: each direction was a separate Qwen edit of her eyes, grafted on with a soft edge, so a glance blended two drawings of her lids, and the two eyes' edits differed. Now:
- One Qwen edit gives her eyes with no irises (`eyes_blank`); her own irises, cut from her picture, move inside the whites, both eyes by the same pixels. Her lids never change when she looks.
- She moves her eyes in steps (a third, two thirds, all the way), each a cut, not a cross-fade: a cross-fade shows two irises at once. Blinks and the mouth while talking are cuts too, as in drawn animation.
- Claude-chan's and DeepSeek-chan's `eyes_blank` are made as well; the mockup bakes all three.
- The face pack is now 129 pictures, 3.0 MB.

A fault found on the way: the first version of the gaze steps read past its table on a glance back to the centre, and the unit reset (watchdog) every half a minute; a firmware upload of 40 s never finished. Fixed, the paths checked on the computer for every pair of gazes. `/status` now says how far the last upload got (`last_upload`), kept across a reset.

**Chinese in the bubble.** `tools/fonts/make_bubble_font.py` makes the bubble's font from Noto Sans SC (SIL Open Font License, installed with Windows): 20 px, ASCII and all of GB2312 (6,763 characters and the common punctuation), 7,542 in all. Uncompressed the glyphs pass the 1 MB LVGL can index, so the font is compressed and LVGL decompresses it (`CONFIG_LV_USE_FONT_COMPRESSED`). The firmware is now 2.2 MB (46% of its slot free); an upload over Wi-Fi takes about 39 s. Chinese is typed at 7 characters a second, English at 17. Measured while typing a long Chinese line: talking refreshes average 5.8 ms, longest 21.1 ms, as before the font.

Checked in pictures from the unit: Chinese in portrait, Chinese and English mixed in landscape. The bubble that was once missing from a picture: it had already gone. It stays 1.5 s after the last character, plus 40 ms for each byte of the line, 6 s at most; a picture taken later shows her without it.

**The move between the layouts.** Each of its frames is her whole picture, scaled. Sending a frame to the panel takes about 2 ms a band; nearly all the rest was LVGL smoothing the scale (bilinear). During the move she is now scaled to the nearest pixel: a move to the bubble draws 11 frames in its 400 ms (about 27 a second, from about 14), the longest 42 ms, with no memory added. Lines are slightly stepped while she moves; she settles on her crisp picture at the end. Baking the frames in between was the other way: about 250 KB of PSRAM a frame, which the agent harness will need.

**Recording her.** `xh.py record <script.json>` makes a GIF of her as the board draws her: it stops her clock (`POST /clock?run=0`), and for each frame does the script's events that are due (expressions, glances, lines, touches through `POST /touch`, which goes the way a touch on the screen goes), moves her clock on 50 ms (`POST /clock?step=50`, drawing every 10 ms as the running clock does) and takes the screen. Every frame is the board's own; 31 s of her takes about 5 minutes over Wi-Fi.

The first recording showed a reaction to a tap cross-fading for 90 ms: for a frame or two, two sets of lids and two mouths. Every change of her eyes and mouth is now a cut, not only glances and blinks.

**Corrupted letters on the panel.** The owner saw letters corrupted in the bubble during the demo; pictures from `/screen` were clean. The cause: LVGL decodes a compressed font's glyphs through one shared state with no lock, and it draws with two threads (`CONFIG_LV_DRAW_SW_DRAW_UNIT_CNT=2`), so two glyphs decoded at once corrupt each other; `/screen` draws in one pass and did not show it. The bubble's font is now uncompressed, in two fonts so each stays under the 1 MB LVGL can index: ASCII, punctuation and GB2312's 3,755 common hanzi, falling back to the 3,008 others. `CONFIG_LV_USE_FONT_COMPRESSED` is off, so no compressed font can come back. The firmware is 2.6 MB (36% of its slot free); an upload takes about 46 s. Typing a long Chinese line: average 5.3 ms a refresh, longest 25.3 ms.

**Colour of the parts.** The owner saw some parts a slightly different tone from her picture. `tools/face_bake/check_parts.py` (then `check_tone.py`) measured it on all three characters: every Qwen edit came back darker and warmer than her picture where it should have left her alone, by 2 to 10 of 255, more on bright skin than on dark hair, and on DeepSeek-chan's mouth not evenly across the edit (none at the top, 7 at the mouth). Her glances showed none: they move her own irises. `bake.py` now maps each edit's colours onto the base, per channel, with a straight line (gain and offset) fitted on the pixels the edit did not redraw inside the part's own box. (A curve learned value by value came first; it wandered on colours the untouched pixels rarely have and turned her tongue salmon.) After: every part of the three within 1 or 2 of 255. On the unit (Xiaoman, sad and pout against neutral), her skin inside the parts is on average within 2 of 255 of her picture, under one step of the panel's 16-bit colour. All three faces re-baked; Xiaoman's is on the unit.

**Her laughing mouth.** The owner saw the laugh's mouth wrong. Its bottom faded into her chin: the open mouth reached past the mouth's box, and a part fades to her picture over its box's soft edge. Talking had the same fault on Xiaoman and Claude-chan. The mouth boxes (and some eye boxes) in each `face.json` are grown to hold every state with its soft edge. Grown, the mouth box showed a second fault: to open her mouth wide Qwen lowered her jaw, and where the box's soft edge crossed the jaw both jaw lines showed. A mouth part now shows only what its edit changed, with a margin and a soft edge, and leaves out a change that runs out of its box (her jaw); the rest of the box is her picture. The eyes stay whole boxes: their edits redraw lids, lashes and brows among her hair, where Qwen nudges every strand and the changes join up across the box. `check_parts.py` also draws every part as the board blends it into `logs/parts_<name>.png`; an attempt to find cuts by numbers followed hair and jaw lines and was dropped. Checked: the sheets of all three, and her laugh on the unit in both layouts. Tone where the parts show: within 2 of 255, the laughs 3 in blue (a step of the panel's blue is 8). Xiaoman's face is on the unit; Claude-chan's and DeepSeek-chan's are baked.

**The owner's look on the unit:** no tearing with anti-tearing off; the face looks good; the bubble's letters are clean with the uncompressed fonts.

**Closed** (2026-12-10). The owner saw the three girls on the unit: no tearing, the face good, the bubble clean, the laugh right. The two items below are parked in the index, each with what brings it back; ADR-001 is Built.

**Parked:**
- LVGL wraps Chinese before any character, so a closing mark (。，！) can start a line on its own.
- The proposed burn-in measures.

## Re-opened: the board test for a Live2D-like face (2026-12-10)

`main/tools/warp_probe.c` (`POST /warp?on=1&bilinear=0`, `GET /warp`):
- **What it does:** bends Claude-chan's landscape base picture (456 × 280, RGB565, in PSRAM) through a 24 × 15 mesh every frame, with a head tilt of ±3.4° about her neck and 2 px of breathing.
- **How it draws:** into a full-screen frame in PSRAM, shown by LVGL as an image over her face. The next frame is bent once the display has shown the last.

| Sampling | Frames a second | Bending, a frame | LVGL's refresh, a frame (draw and panel write) |
|---|---|---|---|
| Nearest pixel | 11.2 | 51 ms (at most 89) | 35 ms |
| Bilinear | 7.4 | 97 ms (at most 137) | 35 ms |

**Verdict:** as built, below the 20 frames a second the plan asked for. The bend itself looks right: her head tilts and her face keeps its look (`logs/warp_bilinear.png`).

**Where the time goes:**
- Bending and showing run one after the other: 51 + 35 ms ≈ 86 ms, which is 11.6 frames a second.
- The bend costs about 400 ns a pixel, which is the price of PSRAM traffic, not arithmetic: it reads her picture from PSRAM and writes the frame to PSRAM.
- LVGL then copies the frame from PSRAM again before writing the panel.

## Re-opened: the asset test, Qwen seeds split by see-through (2026-12-10)

**The seeds** (`logs/see_through/claude/`):
- **Her picture:** her LoRA route drew 8 originals of her at 960 × 1472, front on, on white (`lora_sheet.png`). Qwen straightened the most frontal into a calm reference: head upright, both eyes clear of her bangs (`ref_sheet.png`).
- **The emotions:** Qwen edited the reference into happy, laughing, surprised, sad and eyes closed, changing only her face (`emotions_sheet.png`).
- A first try, pasting her old part edits onto her old base picture, was dropped: her face there is a small crop scaled up.

**see-through** (installed in `C:\workspace\see-through`, its own Python, on the 4090):
- Each seed takes about 2.3 minutes with the depth model, 1.5 without it.
- It gives her head as face skin, eye whites, irises, lashes, brows, mouth, nose and ears, left and right apart; and her body as front hair, back hair, neck, clothes.
- It draws her head at 1280 px from a crop of it, then shrinks the layers about 4× into the whole picture, which leaves an eye 52 px wide. A two-line change to its install keeps the head layers as drawn (`head_full/`): an eye is then about 150 px wide, and sharp.

**Combining the layers** (`combos.png`): her face rebuilt from the calm seed's layers looks like her. Built from parts of different seeds:
- **Gaze:** the surprised seed's whole irises, moved left or right under the calm seed's lids and clipped by its eye whites (the calm irises are only the part the lids leave).
- **A blink:** the happy seed's closed lids on the calm face.
- **Mixes no seed has:** calm eyes with the laughing mouth; surprised eyes with the calm mouth.

**What is wrong:**
- **Her hair** is a body layer, so it stays at the low size; seeds cut to her head and shoulders would put all of it at the head's size.
- **Some layers have a pale rim** (the mouths, the surprised eye whites): it shows where a layer goes on another seed's face.
- **Some layers are missing:** the sad seed has no eye whites, so its eyes come out wrong; her flower and bow are missing on most seeds.
- **The nose layer** draws its highlights as outlined shapes.

**Verdict:** the layers can replace the per-state edits. One picture split into layers keeps her style, and its parts combine into states no seed shows. The faults are in how we cut and pick layers, not in the method.

## Re-opened: her layer set (2026-12-10)

`tools/face_bake/make_seeds.py` and `make_layers.py` (in AGENTS.md):
- **The seeds:** her calm picture and 10 Qwen edits of it: happy, laugh, surprised, sad, closed, sleepy, pout, talk_a, talk, shy.
  - Every edit came back 2 px right and 1 px up, so each is moved back onto the calm picture.
  - A good edit still changes about 9% of the picture a little (her hair retouched).
  - "Sleepy" barely lowers her lids.
- **The split:**
  - Each seed is cut to her head and shoulders, so see-through draws her hair at the size of her face. This needs no change to see-through.
  - About 1.5 minutes a seed on the 4090.
  - Sleepy came without eye whites once and was split again.
- **The set:** 79 layers, at 1024 × 1280 for her head and shoulders. Her ten expressions are settings of them, plus a blink, gaze and two speaking mouths (`logs/layers_claude.png`).

**Fixed on the way, each a fault of the first build:**
- **Her flower and bow:** see-through drew them on only 3 of 11 seeds, none of them the calm one. Since the seeds line up, each body part comes from the seed that has it.
- **A pale shape at the corner of her left eye:** see-through draws the ear her hair hides, whole, and the ears were drawn over her face. They now go behind it.
- **Her irises:** the surprised seed's whole irises are smaller and lighter than hers. Each state now keeps its own iris and fills only its top, which the lid hides, from the whole one; that part shows only when her eyes move.
- **The nose:** see-through's nose layer draws its highlights as outlined shapes, so the nose is cut from the seed's own picture. Each face state has its own nose: on the shy face the blush runs over it.
- **The mouths:** see-through rings a mouth with a pale rim, and drew the shy smile as pale lips. Each mouth is now the seed's own pixels where see-through's mouth layer is.

**Left:**
- Looking up moves her irises only a little, as her upper lid covers their top.
- The board does not draw the set yet. That is step 3.

**After the owner's look at the sheet:**
- **"Thinking" looked angry:** it was mixed from the pout seed's brows and a sideways look. It has its own seed now.
- **A small head turn with her gaze** (the owner's direction):
  - Each layer moves by its depth (`DEPTH` in make_layers.py, in layers.json): her nose most, then her eyes, brows and mouth, her front hair, her face's outline; her back hair and ears a little the other way.
  - A full turn is 16 px of 1024 for her nose. Nothing opens a gap: each layer has the one behind it underneath.
  - The board would move whole layers, not bend pixels, and only while she turns (`logs/layers_turn.gif`).

## Re-opened: the board draws her from layers (2026-12-10)

- **Baking:** `bake_board.py claude` bakes her layer set for the board (face pack version 3).
  - Her layers are at each layout's scale, each with its depth.
  - Everything behind her face (back hair, ears, neck, clothes) is one opaque layer. At the panel's scale a turn moves those parts by under 2 px.
  - Her expressions travel as text in the pack.
  - 4.57 MB for the three layouts, in the 4.875 MB `face` partition.
- **The pack stays in flash:** the board reads her layers in place, not copied to PSRAM. PSRAM free went from 2.66 MB, with Xiaoman's old pack copied in, to 5.14 MB.
- **The compositor** (`main/ui/core/face_layers.c`):
  - It composes the rectangle that changed, row by row, into one frame that LVGL shows.
  - Each layer moves by its depth for her head's turn; her irises move by her gaze, clipped by her eye whites.
  - LVGL still draws the bubble and its text, takes the touches and the screen captures.
- **Her face** (`face_view.c`):
  - Her expressions, blinks (her lids half down, closed, half down) and lip flaps choose layers.
  - She looks left, right, up and down with a small turn of her head, easing there in about 200 ms.
  - Xiaoman's sprite packs (version 2) are still drawn as before.
- **On the unit** (`logs/claude_layers.gif`, recorded frame by frame from the board's screen): all of the above, and the move to the bubble's layout.

| While she looked around (10 s) | Mean | Longest |
|---|---|---|
| Composing (about half the screen during a turn) | 29 ms | 50 ms (the whole screen) |
| LVGL's redraw | 16 ms | 31 ms |

A turn runs at about 13 to 15 frames a second, 3 or 4 steps in its 200 ms. Composing costs about 375 ns a pixel: it reads her layers from flash and writes the frame to PSRAM, and each layer is drawn whole even where another covers it.

**Fixed on the way:** the nose patch showed as a pale oval on the panel, because the seed's skin is a little lighter than the face layer's. The nose now takes only its line and highlights from the seed.

**Limits, each with what lifts it:**
- **The pack nearly fills the `face` partition** (4.57 of 4.875 MB). A new state needs the layers smaller (the shy face is a whole second skin: a tint would do) or the partition larger.
- **Turns are the slowest part.** If they look stepped on the unit: compose straight into LVGL's draw buffer, skip pixels a layer above covers, or read the layers from PSRAM.
- **Xiaoman and DeepSeek-chan still use the sprite engine** (`face_part.c`). It goes when they have layer sets.

**The zoom keeps her expression:** the move to and from the bubble's layout scaled a baked picture of her neutral face, so a shy or laughing face snapped to neutral for 400 ms. The board now composes her as she is, at the talk layout, when the move starts, and scales that (`logs/claude_zoom.gif`: shy throughout). The baked picture is gone from the pack.

## Closed (2026-12-10)

The owner closed the ADR: Claude-chan's face is drawn from her layers on the unit. Left, and parked in the index:
- the pack's room;
- the turn's frame rate;
- layer sets for Xiaoman and DeepSeek-chan, after which the sprite engine goes.
