# ADR-007: Her face, from her pictures to the board, in stages

**Status: Closed** (2026-12-11). The owner approved ADR-008 and started it; their judging of the three girls on the unit goes on there, with Claude-chan drawn again closer up (ADR-008). Was approved by the owner on 2026-12-11. Proven on DeepSeek-chan first, end to end; the other girls follow once it works. Follows [ADR-006](../ADR-006-expression-transitions/README.md), whose last step drafted it, and takes up two ideas parked in ADR-001 (her pack filling the partition; a head turn composing at 13 to 15 frames a second).

## What we want

One pipeline that takes a character from her pictures to the board in stages, each with its own output that can be looked at:

1. **Seeds:** her pictures, edited by Qwen into each state of her face.
2. **Layers:** the seeds dissected by see-through into parts.
3. **Animation:** her face built from the parts as Live2D builds one: her expressions, her blink, her gaze, her head's poses, how she moves between expressions, what the agent can tell her to do.
4. **Optimized pack:** the assets simplified and combined so the board draws them cheaply.
5. **On the board:** the pack loaded onto the unit.

The design (stages 1 to 3) stays whole. Optimizing is a stage of its own, after it, and every state she can show and every frame of her moving between them is drawn from both and compared, so it is known that optimizing did not make her look worse.

## The owner's direction (2026-12-11)

- "Given multiple assets may overlap with each other, I want you to run the analysis of layers, and design the pipeline to simplify, combine or do other optimization to keep the assets rendered efficiently on the device."
- The workflow: "Seed image with qwen image etc → dissection with see-through → build animation like live2d → optimize, simplify and combine assets → load to the embedded devices."
- "Most importantly the optimization should not run in the design stage, so all assets, and assembled animation can be compared with the optimized ones, so you can make sure the optimization doesn't degrade the quality."
- "This runs on the basis that only finite combination is pre-rendered, so the ESP32 won't need to support all combinations on the fly. State machines, agent abstraction commands should be compiled on the host, before loading to the device."
- On approving it: "I want the workflow to be proven work first before working on other girls."

## What we know (2026-12-11)

**The stages as they are now:**
- **Seeds:** `make_seeds.py`, into `characters/<name>/seeds/`. Each state is checked on a sheet and picked by the owner.
- **Layers:** `make_layers.py`, into `characters/<name>/layers/` with `layers.json`: where each part sits (each state's eyes fixed on her face, ADR-006), the order, each part's depth, her expressions as settings of the parts, with their head poses. Its sheet (`logs/layers_<name>.png`) is drawn by `compose()`, a renderer of the design.
- **Animation:** split between `layers.json` (expressions, poses) and constants in `face_view.c`: the blink (`BLINK_LIDS`, `BLINK_MS`), the looks (`LOOKS`), the expressions that settle into others (`MOMENTS`), the talking mouths, the glides and their ease (`LOOK_EASE`), the half-shut pass (`PASS_MS`), the blush's fade (`BLUSH_S`), the blink's dip (`DIP_DOWN`, `DIP_IN`, in `face_layers.c`). Changing any of them means building the firmware.
- **Optimizing:** inside `bake_board.py`, with nothing to compare against. Per layout it scales each layer to the panel, fits her to the screen, merges everything behind her face into one opaque picture (`back`), and keeps her blush only where it differs from her calm skin.
- **On the board:** `xh.py face` uploads the pack. `face_layers.c` composes the layers of a state, row by row, redrawing only what changed.

**Her packs, analysed** (`tools/face_bake/analyse_pack.py`, on the packs the unit loads; `logs/pack_<name>.json`):
- **What she can reach:** 226 states per layout, each of 12 expressions with its own eyes, a blink's lids, or one eye half-shut, and with its own mouth or a talking one, and her calm skin under a fading blush. Gaze, head turn, her hair's sway, the glides and the blink's dip move layers continuously on top of those.

| | DeepSeek-chan | Claude-chan |
|---|---|---|
| Pack, of the 5.11 MB `face` partition | 2.77 MB | 5.04 MB (67 KB left) |
| Per layout: landscape face, talk, portrait | 1.26, 0.75, 0.75 MB | 2.28, 1.33, 1.41 MB |
| Box pixels with nothing in them (stored all the same) | 28 to 35% | 33 to 38% |
| Drawn pixels always hidden under the layers over them, even with a full turn | 11 to 12% | 11 to 16% |
| A state's eyes, brows and mouth the same as her calm ones | 5% | 3% |
| Pixels a whole calm frame visits, against the panel's | 1.7 to 2.4 times | 2.4 to 3.3 times |
| Layers no state ever draws | 4 (the shut and sleepy brows), 5 to 17 KB a layout | the same |

- **What that says:**
  - The largest waste is storage shape. A third of each layer's box is empty, stored as transparent pixels, and the composer visits every one of them.
  - About an eighth of what is drawn is never seen: mostly her back under her face (12 to 35% of it) and her skin under her hair (up to 30%).
  - Her states do not repeat each other. Each is its own drawing, so sharing pixels between states would save almost nothing.
  - Each layout is a whole set of pictures at its own scale. The landscape face layout alone is 45% of each pack.
- **What merging can and cannot do:** layers can be merged into one picture only if they always show together and move together. A turn moves each layer by its depth: her nose 1.0, her skin 0.3, her front hair 0.55, her headwear 0.1, her back hair −0.35. In the landscape face layout a full turn moves Claude-chan's nose 10 px further than her skin, so merging layers of different depths would lose the turn's parallax. `back` is merged because its parts move by under 2 px against each other.
- **Whole frames are too big to pre-render:** one is 255 KB, so the partition holds about 20.
- **Costs measured on the board:** a whole frame composes in 25 to 29 ms (DeepSeek-chan, portrait). Composing while she changes expression averages 6 to 9.5 ms a frame. ADR-001 measured a head turn at 13 to 15 frames a second, and bending her picture for a tilt at 51 ms a frame, about 400 ns a pixel, the price of PSRAM traffic.

## What we do

**The stages, each with its own output:**
1. **Seeds**, as now.
2. **Layers**, as now: the design's parts, at the resolution see-through gives them.
3. **Animation**, new as a stage: one file per character (`characters/<name>/animation.json`), from defaults shared by all characters.
   - It holds her expressions (each part's seed, her head's pose), her blink (its lids, their times, the dip), her looks, her talking mouths, what moves between expressions and how fast, and what each command the agent gives does (`express`, `look`, `say`, a blink).
   - From it, a compiler on the computer lists every state she can reach and every transition. A renderer of the design draws any state, or any frame of a transition, from her layers. That renderer is `compose()`, grown to do what the board does: irises clipped by their eye whites, layers moved and faded.
   - The compiled tables go into the pack. `face_view.c` reads them instead of its constants, so a change to her animation needs a new pack, not new firmware.
4. **Optimizing**, a stage of its own (`bake_board.py` split from the rest). It reads the layers and the compiled animation and never writes to them. Per layout it:
   - scales and fits her as now, and merges what moves together (`back`, as now);
   - drops the layers no state draws;
   - drops the pixels no state shows, with a margin for the furthest a turn can move what covers them;
   - stores each layer's rows as runs of pixels, without the empty ends, so the board neither stores nor visits them.

   Each of these is built and measured on its own, one at a time.
5. **On the board:** `xh.py face`, as now. The pack's version tells the board which format it holds.

**How optimizing is checked:**
- A copy of the board's composer in Python (`face_layers.c`'s rules: the order, the clip, the turn by depth, the blend) draws every state and sample frames of every transition from the optimized pack.
- The design's renderer draws the same frames from the layers and scales them to the panel.
- They are compared pixel by pixel. Scaling to the panel already makes them differ a little, so the first measurement is the pack as it is today, and that is the baseline. An optimization passes when no frame differs from the design more than it did at the baseline.
- A sheet shows the frames that differ most, design and pack side by side.
- A few states are also checked against the unit's own screen (`xh.py screen`), to keep the copy of the composer true to the board.

**Pre-rendered, finite:** what the board draws is a finite set of pieces and a table of which pieces each state uses. The continuous motions stay a few layers the board moves: gaze, head turn, hair, glides, the blink's dip. A tilt of her head can come back this way, as her head drawn at one or two small angles, as extra pieces. It costs flash instead of time: room DeepSeek-chan has, and Claude-chan will have once her pack is trimmed.

**Not done, and why:**
- **Sharing pixels between states:** they are 3 to 5% the same.
- **Merging layers of different depths:** it loses the head turn's parallax.
- **Pre-rendering whole frames:** 255 KB each.
- **Deriving the talk layout from the face layout on the board:** scaling every frame costs time, and trimming the stored pictures frees more flash than dropping a layout would.

**The order of work,** on DeepSeek-chan alone until step 4:
1. The design's renderer, the copy of the board's composer, and the comparison, run on her pack as it is today: the baseline.
2. Her animation as data, compiled into the pack. The board reads it, and she looks and moves as now (recorded on the unit, before and after).
3. Each optimization in turn, with its bytes, the board's compose time and the comparison.
4. She runs on the unit from the pipeline's pack, and the owner judges her. Then Claude-chan goes through the same pipeline, unchanged.

## How the unit shows it works

- DeepSeek-chan, then Claude-chan, run on the unit from packs the pipeline made. Each pack comes with a comparison report: every state and transition frame within the baseline.
- Her flash use and her compose times (the log's `compose_mean_ms` and `compose_max_ms`, a whole frame, a head turn), before and after.
- She looks and moves as before, recorded on the unit, design and pack side by side. The owner judges on the unit.
- Closed when both run from the pipeline's packs and the owner has judged them.
