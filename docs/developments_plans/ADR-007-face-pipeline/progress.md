# ADR-007 progress

## 2026-12-11: step 1, the check, and DeepSeek-chan's baseline

- `tools/face_bake/render.py` draws a frame two ways:
  - `Design` draws it from her layer set at its own resolution, each part moved by its own depth, then scaled onto the panel where the bake places her (`bake_board.placements`, split out of the bake; her pack is byte for byte the same).
  - `Board` draws it from her baked pack by `face_layers.c`'s rules: order, clip, rounding, the RGB565 blend.
- **`Board` is the board:** `tools/face_bake/check_board.py` stops her clock on the unit, shows each expression, lets it settle and grabs the screen. All 12 expressions match `Board` to the pixel (firmware 47224d8fded61b90, portrait). A first run caught the check itself: it waited 800 ms, and a wink turns into a smile at 700.
- **The comparison,** `tools/face_bake/compare.py`, draws 511 frames per layout, 1533 in all, in about 2 minutes:
  - her 243 states at rest (each expression with its own eyes, a blink's lids or one eye half-shut; its own mouth or a talking one; her blush whole or half);
  - her 4 looks;
  - the cut and the half-way frame of all 132 changes between her expressions.
- **DeepSeek-chan's baseline** (`logs/compare_deepseek_baseline.json`, `.png`), her pack as it is today. Pixels clearly different (by more than 24 of 255 in a channel), on average:

  | Layout | At rest | Looks | Changes |
  |---|---|---|---|
  | Portrait | 6.5% (worst 9.9%) | 9.5% (worst 12.3%) | 5.9% (worst 10.2%) |
  | Landscape face | 5.4% (worst 7.9%) | 7.7% (worst 8.4%) | 5.6% (worst 9.6%) |
  | Landscape talk | 4.5% (worst 7.2%) | 6.1% (worst 7.8%) | 4.1% (worst 7.3%) |

- **What the baseline shows the bake doing:**
  - **Each layer is up to a pixel off its place, and stretched.** The bake puts each layer at a whole pixel and stretches it to the next. Her face, 125.9 px wide on the portrait panel, is stored 127 px wide. Every edge differs a little, which is most of the baseline.
  - **Her body turns with her head.** Everything behind her face is one picture, moved by her back hair's depth, so in a look her shoulders, clothes and the hair down her back shift 2 px with her head. In the design her body stays still. Her looks are the worst frames for this reason.
- Both are the optimizing stage's to fix (step 3), each measured against this baseline.

## 2026-12-11: step 2, her animation as data

- `tools/face_bake/animation.json` holds how a face of layers moves, for every character (a character's own `characters/<name>/animation.json` may change part of it; none does yet):
  - her expressions and their head poses, moved from `make_layers.py`, so `layers.json` no longer carries them;
  - the moments;
  - the blink, the double blink, how often, and its dip;
  - her looks and her glances' timing;
  - her talking mouths and their timing;
  - the ease of the glides, the half-shut pass, the blush's fade.
- `tools/face_bake/animation.py` checks it against her layer set (both characters have every drawing it names), compiles it into two texts in her pack (`expressions`, as before, and `animation`), and parses them back. `bake_board.py` refuses to bake a set that lacks a drawing her animation uses.
- `face_view.c` reads `animation` from a face of layers' pack (`load_animation`); its own defaults are the values it had, for the sprite face and a pack without the section. `face_layers.c` takes the blink's dip from the state. Changing how she moves is now a new pack, not new firmware.
- `render.py` and `compare.py` take the dip, the looks, the blink's lids, the pass and the talking mouths from the pack's animation, so the check covers what the board does. DeepSeek-chan's comparison is the baseline's, frame for frame (the half-shut pass had been drawn with the blink's dip; the board has none there).
- Her pack differs from step 1's only by the `animation` text.
- **On the unit** (firmware ab6d32d4c4242fdd, her new pack): it logs her animation read from the pack (blinks of 3 and 5 lids, 4 looks, 6 talking mouths, 5 moments). All 12 expressions match `Board` to the pixel, and one grab that caught a blink matched `Board`'s half-shut lids with the dip, also to the pixel. Recorded before and after with the same script (`logs/anim_step2.gif`): her look, her talking (17 and 19 mouth changes in 2.5 s, chosen at random both times), the wink settling into a smile, thinking.
- `check_board.py` grabbed the screen a second time 200 ms later to tell a settled face from a blink; a wink turns into a smile by then, so every try failed and the last one caught a blink. It now grabs again 80 ms later: longer than a blink holds any lids, sooner than the wink's 700 ms.

## 2026-12-11: step 3, the optimizations, one at a time

Each is measured three ways: the pack's size, `compare.py` against the baseline (share of pixels clearly different, mean of the frames), and composing on the unit under one fixed workload (`tools/face_bake/bench_board.py`: 40 s of her looks and expressions in real time, from the board's own composing log; `logs/bench_board.jsonl`). The baseline on the unit: 9.2–9.4 ms a frame on average, 33 ms the longest, two runs.

| | Pack | Portrait rest / look / change | Face rest / look / change | Talk rest / look / change | Compose mean / max |
|---|---|---|---|---|---|
| Baseline (step 2) | 2.64 MB | 6.5 / 9.5 / 5.9% | 5.4 / 7.7 / 5.6% | 4.5 / 6.1 / 4.1% | 9.3 / 33 ms |
| Exact placement | 2.63 MB | 3.7 / 7.9 / 2.8% | 2.5 / 4.8 / 2.5% | 2.3 / 4.7 / 2.0% | 9.3 / 31 ms |
| Her body still | 3.39 MB | 0.65 / 0.76 / 0.76% | 0.68 / 0.78 / 0.95% | 0.64 / 0.72 / 0.77% | 12.3 / 46 ms |
| Runs, never-seen cut, dead layers | 1.95 MB | the same frames | the same frames | the same frames | 8.0 / 29.5 ms |

- **Exact placement.** The bake put each layer at a whole pixel and stretched it to the next. It now resamples each layer onto the panel's pixel grid at its exact place and size (the layer padded, so its edges sample nothing). The share of her pixels that differ from her design halves; nothing else changes.
- **Her body still.** Everything behind her face was one opaque picture, turned with her head. Now her back hair and her ears are that picture, and her body (neck, clothes, her picture below the crop) is a second one over it, which does not turn (none of her ears lies on her body, in either character). The board draws `body` after `back` when a pack has one (`face_layers.c`). Her pack now differs from her design in under 1% of her pixels, everywhere: her body turning was most of what was left. The cost: 0.76 MB more (her body's picture carries its soft edge as an alpha byte a pixel, and her back hair is still stored where her body hides it), and composing a turn costs more, 12.3 ms a frame instead of 9.3, 46 ms the longest, because her body is blended over her moving hair pixel by pixel. Storing her layers as runs (opaque, blended, empty) and cutting what is never seen are to take both back. On the unit, all 12 expressions match `Board` to the pixel (firmware 7bf76c1cd5e4608d).
- **Runs, what is never seen, dead layers.** One pack change for three items:
  - A new layer format (3) stores each row as runs: solid pixels, which the board copies a run at a time; soft pixels, with their alpha, which it blends; empty pixels are not stored. Her eye whites (which clip her irises), her irises and her front hair (which bends) keep the whole-row format, so the clip and the bend need no new code. `face_pack.c` checks each run table's ends on loading.
  - The bake leaves out a layer's pixels where a layer drawn over it in every state (her body, her face, her headwear) is solid, that layer shrunk by the furthest her head's turn moves the two apart (from her compiled animation's turns, as the board rounds them, plus a pixel). Most of it is her back hair under her body and face: 46–76 thousand pixels a layout.
  - Layers no state of her animation draws are left out (DeepSeek-chan: `brow_closed` and `brow_sleepy`, both sides).
  - Every frame `compare.py` draws comes out of `Board` the same from this pack as from the last one, pixel for pixel, in all three layouts; on the unit all 12 expressions match `Board` to the pixel (firmware 5cba1570e2ab14ef, 293 images, none refused). Her pack is 1.95 MB, from 3.39 (2.64 at the baseline); composing is faster than at the baseline. Claude-chan's pack, baked by the same tools, is 3.20 MB, from 4.81.
- **Left as it is:** her front hair is the largest layer stored whole (140 KB a layout, about half of it empty); storing it as runs needs the bend to read runs. Her face is still stored where her front hair always hides it (about 30% of it, some 19 KB a layout), since her bangs swing. Tilts stay out, as ADR-001's probe measured them too slow. Neither saving is needed for her to fit.

## 2026-12-11: step 4, Claude-chan through the same pipeline

The owner was away, so Claude-chan went before DeepSeek-chan's judging. Nothing in the tools changed for her.

| Claude-chan | Pack | Portrait rest / look / change | Face rest / look / change | Talk rest / look / change | Compose mean / max |
|---|---|---|---|---|---|
| Before step 3 (baked from step 2's commit) | 4.81 MB | 6.1 / 10.1 / 6.2% | 4.5 / 5.3 / 4.8% | 6.4 / 7.3 / 6.3% | 18.8 / 50 ms |
| The pipeline now | 3.20 MB | 0.73 / 0.86 / 1.12% | 0.67 / 0.99 / 1.02% | 0.85 / 0.95 / 1.10% | 15.0 / 40 ms |

- Her worst frames are halfway through a change into or out of thinking (5.4% in portrait): thin lines along every edge of her head, where her design draws her head's turn at a part of a pixel and the board moves each layer by whole pixels. They last the ~200 ms of the glide; her fine dark hair strands make them show more than on DeepSeek-chan.
- On the unit (firmware 5cba1570e2ab14ef, her pack, her character on the local engine): it read 293 images and her animation; all 12 expressions match `Board` to the pixel. She composes slower than DeepSeek-chan because her head and hair take up twice the screen a turn redraws (38% of the screen a frame against 20%), and faster than her own pack before step 3.

## 2026-12-11: Xiaoman through the same pipeline (the owner's request)

Xiaoman had only her sprite face. She now has a layer set, made by the same steps; three changes to the tools came out of it, each a gap her pictures showed, not a setting for her.

- **Her calm seed.** She has no LoRA, and her look comes only from her own pictures (ADR-001), so her calm picture starts from her base picture (`make_base.py`, a Qwen redraw of her selfie, head tilted, smiling, on black). `make_seeds.py <name> calm` has Qwen redraw it upright, calm and on white, six times (`logs/seeds/xiaoman/calm_sheet.png`); `calm N` takes one. Calm 4 was taken: the only one with both eyes clear of her side-swept bangs, set level, no blush. Her crop is the top square of the picture (1152 px).
- **Her states.** All 13 Qwen edits changed only her face (2–4% of the picture each, against a 15% limit). Her wide picture was dropped: its prompt continues long hair, and gave her bob long strands at its sides; her picture does not cut her hair, as Claude-chan's does not. `make_seeds.py` now makes `wide` only when named.
- **Her eye whites.** see-through gave no eye white for her narrowed eyes (sad, sleepy, pout), three splits each, though it gave their irises and lashes; drawn without, those states showed her eyes shut. Her eyes are fixed on her face, so `make_layers.py` now starts such a state from calm's eye white and cuts it, as every eye white is cut, to what that seed shows open (`seen_white`). The other two characters have eye whites for every state and are not changed by it.
- **Her body.** see-through draws each part whole, so stacked, the back of her shirt collar came out as a grey ring over her neck, and the skin her open collar leaves showed in no layer (black there). Her body never moves, so the layer of her picture beyond the crop (`rest`, her picture's own pixels) is now kept also wherever the picture shows her body with nothing of her head in front of it (her back hair is behind it). Her collar and neck now look as in her picture.
  - This changes Claude-chan's and DeepSeek-chan's `rest` too, if their sets are made again: drafts of both (`logs/layers/<name>/draft`) differ from their sets in that layer only, and their clothes come out sharper and truer to their pictures (`logs/body_from_picture_claude_deepseek.png`). Their sets are not rebuilt: that is the owner's choice.
- **Left as they are:** her surprised seed's right eye sat 13 px off calm's lower lid, flagged by the anchoring; on her face, anchored, it looks right. A few faint strand tips show on the right of her neck, and the left edge of her jaw is a little stepped.

| Xiaoman | Pack | Portrait rest / look / change | Face rest / look / change | Talk rest / look / change | Compose mean / max |
|---|---|---|---|---|---|
| The pipeline | 2.67 MB | 0.42 / 0.84 / 0.86% | 1.19 / 1.62 / 1.59% | 0.59 / 1.19 / 0.97% | 11.1 / 29 ms |

- On the unit (firmware 5cba1570e2ab14ef, her pack): 290 images and her animation read; all 12 expressions match `Board` to the pixel.

## 2026-12-11: Closed

The owner approved ADR-008 and moved on to it. All three girls run through the pipeline, each matching her pack on the unit to the pixel. One flaw of the pipeline's input, not of its steps, goes to ADR-008: Claude-chan's picture was drawn nearly full length, so her face there is 215 px wide (Xiaoman's 402, DeepSeek-chan's 622) and the landscape face layout shows it enlarged 1.4×.
