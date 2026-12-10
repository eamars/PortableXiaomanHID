# ADR-006: Her face moves from one expression to the next

**Status: Draft** (2026-12-11), for the owner to approve. Follows [ADR-001](../ADR-001-xiaoman-face/README.md), her face as layers.

## What we want

When her expression changes, her face moves into the new one, as a face does, instead of jumping. Her blink already looks natural; a change of expression should feel the same.

## The owner's direction (2026-12-11)

- "I noticed her calm to think transition is sharp, given the difference in two spirits. Can you consider some sort of transition between spirits? Her blink looks good and natural though."
- "Perhaps plan the work first before implementing changes in code."

## What we know (2026-12-11)

- **How an expression changes today** (`face_view.c`, `show_expression`): in one frame, each part (both eyes, the brows, the mouth, the face skin) switches from the old seed's layer to the new one's. Nothing is in between.
- **How a blink works, and why it looks natural:** it is not a fade. It goes through drawings, each held 40 to 70 ms: the sleepy seed's half-shut lids, closed, half-shut, open (`BLINK_LIDS`). The eye passes through in-between drawings, as hand-drawn animation does.
- **A cross-fade shows two faces at once.** Half-way from calm to thinking, both sets of irises show, one through the other (`calm_thinking.png`, second picture). The code says the same of the old sprite blink: "a cross-fade between two drawings of her lids shows both at once".
- **Most of the sharpness was in the seeds, and is fixed.** Asked to look up (thinking) or down (sad), Qwen tilted her head, so those seeds' eyes sat higher or lower on her calm face: DeepSeek-chan's thinking eyes up to 10 px up on the portrait screen, Claude-chan's thinking 10 px up and her sad 13 px down. Those seeds were made again with prompts that keep her eyes in place, and `make_layers.py` now names any open-eyed state whose lower lid moved more than a quarter of her eye's height (`eyes_moved`).
- **What still jumps, measured from the layers' boxes on the portrait screen after the fix:**

  | From calm to | Iris | Eye white | Brows |
  |---|---|---|---|
  | thinking (both) | 2 to 3 px across, 1 px | none | up to 2 px |
  | sad (DeepSeek-chan) | 3 px down | 5 px down (her lids droop) | 10 px down |
  | pout (both) | none | 2 to 3 px | 5 px in, 10 to 12 px down |
  | surprised (Claude-chan) | 1 px | 7 px up | 18 and 23 px up |

  In landscape they are about 1.6 times larger. What is left is mostly her brows moving and her lids changing shape; the owner is to judge on the unit how much of the plan below is still wanted.
- **What the board can already move:** each layer can be drawn anywhere, by whole pixels or less. Her gaze moves her irises, eased each tick (10 ms) about 12% of the way, so they settle in about 200 ms. The composer redraws only what changed: a gaze costs her eye areas, and the face composes in 25 ms when the whole screen changes.
- **Where every layer sits** is in the face pack (each image's box), so the board can tell where an old part was and where the new one is without a new bake.
- **Room in the face partition:** DeepSeek-chan's pack is 2.6 MB of 4.875, but Claude-chan's is 4.8. New drawings per pair of expressions would not fit hers.

## What we do

Only faces of layers (Claude-chan, DeepSeek-chan); the sprite face (Xiaoman's, pack version 2) keeps its cuts.

1. **Parts glide from where the old ones were.** When a part changes seed, its new layer starts at the old layer's place and eases to its own, as her gaze does (about 150 ms):
   - each eye (eye white, lashes and iris together) by its eye white's move;
   - each iris by its own move within the eye;
   - each brow by its own move;
   - the mouth by its own move.

   The new drawing shows at once, but at the old place, then slides there. The jump of place becomes movement, and what is left is a change of shape, which reads like a step of the blink. The board finds each move from the layers' boxes, so no new bake is needed.
2. **Eyes that close pass through the half-shut lids.** Between open eyes and shut ones (calm to happy, laugh, closed or dizzy, and back), the sleepy seed's lids show for one step (about 50 ms), as in a blink.
3. **Her blush fades.** The face skin (the shy blush) is the one part with no second picture to show through it: it fades in and out over about 300 ms.
4. **Her brows lead.** They start a frame or two before her eyes, and her eyes before her mouth: a face does not move all at once.

**Not done, and why:**
- **A cross-fade of the eyes or the mouth:** it shows both at once (above).
- **New in-between drawings from Qwen** for each pair of expressions: 13 states make over a hundred pairs, every one a new edit to check, and they would not fit in Claude-chan's pack.
- **Warping a part into the next one** (moving its pixels along a mesh, as Live2D does): too heavy to compose on this board at this frame rate, and the seeds' parts do not share points to warp between.

## How the unit shows it works

- A recording on the unit (`xh.py record`, frame by frame into a GIF) of calm, thinking, calm, surprised, sad, happy and back, for each character, before and after. The owner judges it on the unit.
- Her blink, her gaze and her talking mouth look as they do now.
- Composing stays under the frame's time: the log's `compose_max_ms` while she changes expression.
