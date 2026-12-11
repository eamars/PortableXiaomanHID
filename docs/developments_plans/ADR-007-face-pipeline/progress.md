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
