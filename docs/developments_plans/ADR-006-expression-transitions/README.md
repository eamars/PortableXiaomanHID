# ADR-006: Her face moves from one expression to the next

**Status: Open** (2026-12-11). The irises' glide is built and on the unit. The plan below was rewritten after the owner pointed out that her eyes must stay where they are on her face, and is for the owner to approve before any more is built. Follows [ADR-001](../ADR-001-xiaoman-face/README.md), her face as layers.

## What we want

When her expression changes, her face moves into the new one, as a face does, instead of jumping. Her blink already looks natural; a change of expression should feel the same.

## The owner's direction (2026-12-11)

- "I noticed her calm to think transition is sharp, given the difference in two spirits. Can you consider some sort of transition between spirits? Her blink looks good and natural though."
- "Perhaps plan the work first before implementing changes in code."
- "I care more about transition, i.e., lesser sharp transition." The irises' glide was then approved: "Yes, go ahead".
- On a demo in which whole eyes slid between expressions: "Normally, even with live2d, the coordinate of the eye, nose doesn't move unless the head tilt. The mouth is different." "One eye move down and another moves up looks strange, especially her face didn't move." "I think you should introduce some physics when building those images, so the actual facial expression changes doesn't violate the physics."
- "I'm open to the motion of the entire face, with eyes anchors to the fix coordinate on the face. The ADR-001 rule stays no entire turning of the face, but I think the minor turning, tilting, looking up and down should be ok, and that will make her look natural."
- "When she closes the eyes, the lower eye lid shouldn't move, and her iris should move down a bit? Just like how human works."
- "We are doing the detailed polishing now so we can build the full pipeline in the future."
- On the pipeline, after this ADR: "Given multiple assets may overlap with each other, I want you to run the analysis of layers, and design the pipeline to simplify, combine or do other optimization to keep the assets rendered efficiently on the device." The workflow: seed pictures (Qwen) → dissection (see-through) → animation built as Live2D does → optimize, simplify and combine the assets → load them onto the device. "Most importantly the optimization should not run in the design stage, so all assets, and assembled animation can be compared with the optimized ones, so you can make sure the optimization doesn't degrade the quality." "Only finite combination is pre-rendered, so the ESP32 won't need to support all combinations on the fly. State machines, agent abstraction commands should be compiled on the host, before loading to the device."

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
- **How Live2D rigs a face** ([its standard parameters](https://docs.live2d.com/en/cubism-editor-manual/standard-parameter-list/), [its expression tutorial](https://docs.live2d.com/en/cubism-editor-tutorials/expression/), [its head movement tutorial](https://docs.live2d.com/en/cubism-editor-tutorials/xy/)):
  - One drawing per part, changed by parameters that move continuously: each eye's opening (0 shut, 1 open) and its smile (the lower lid pushed up into an arc), the eyeball across and up, each brow up and down, in and out, its angle and its shape, the mouth's shape and opening, the cheek's blush, the head's turn, nod and tilt (±30° each), the body's.
  - Every expression is a setting of those parameters, so going from one to the next passes through the settings in between: nothing jumps.
  - A shut eye is the same eye with its upper lashes moved down to where the lower ones are. The eyeball is clipped by the eye white, which closes with the lids, so it disappears behind them.
  - A turn or nod moves each part by its own deformer, the face's outline, each eye (lashes, white and eyeball together), the nose, the mouth, each brow, the ears, the hair: parts at the front shift more than those behind. Inside one eye, its parts move together.
- **What a real eye does in a blink:**
  - The upper lid does the closing. The lower lid hardly moves up or down; it slides a little toward the nose, 3 to 5 mm ([a review citing Doane, 1980](https://www.frontiersin.org/articles/10.3389/fnsys.2023.1242654)).
  - The eyeball turns down and toward the nose by 1 to 5° during a blink, then comes back ([Collewijn and others, 1985](https://scilit.com/publications/9459805b6ac2b76ff8c5d1cb335d5492)).
  - In a smile the cheeks push the lower lid up: that is the eye smile, a different thing from a blink.
- **Her drawings measured against this** (each eye white's lower lid at its middle, against calm's, on the portrait screen):
  - DeepSeek-chan's half-shut (sleepy) lids keep the lower lid in place (under 1 px) and drop the upper one; her shut eyes are drawn on calm's lower lid. Her iris sits 1 px lower in the half-shut drawing. Her sad eyes sit 2 to 3 px low; in thinking her right eye sits 2 px high and her left does not move.
  - Claude-chan's left eye sits 2 to 4 px low in sleepy, shy, pout, thinking and surprised, her right eye mostly in place: Qwen rolled her head a little in each edit. Her left shut eye is drawn 2 to 3 px below calm's lower lid.
  - So, besides the eyes that move as wholes, the drawings themselves keep the physics fairly well.
- **The board already turns and nods her head:** each layer moves by its depth (`turn_x`, `turn_y`), as Live2D's deformers do. It cannot tilt her head: a tilt rotates the whole head, and what that costs to compose on this board is not known.
- **Room in the face partition:** DeepSeek-chan's pack is 2.6 MB of 4.875, but Claude-chan's is 4.8. New drawings per pair of expressions would not fit hers.

## What we do

Only faces of layers (Claude-chan, DeepSeek-chan); the sprite face (Xiaoman's, pack version 2) keeps its cuts.

**Her face's physics.** Every rule below follows from these:
- **Fixed on her face:** her eye sockets (each eye's corners and lower lid), her nose, her skin, her ears. They move only all together, when her whole head turns, nods or tilts.
- **What moves on her face:** her upper lids open and shut; her lower lids rise only in an eye smile (happy, laugh); her irises turn within their eye whites; her brows rise, fall and draw together; her mouth changes its shape and place freely; her blush comes and goes.
- **Her head may move a little** (the owner, 2026-12-11): turn, nod and tilt by a few degrees, never a full turn (ADR-001).

1. **Her eyes are fixed on her face, in the pipeline.** `make_layers.py` moves each state's eye (lashes, white and iris together) so that its lower lid sits where calm's does, and moves the brow on that side by the same amount: what Qwen's edit moved there was her head, not her expression. Shut eyes (closed, dizzy) sit on calm's lower lid; eyes that smile shut (happy, laugh) are checked at their ends against calm's corners only. The check that now names a state whose eyes moved becomes this correction, and still names any state that needs more than a few pixels. Drafted into `logs/` for both characters, shown before and after, and applied only when the owner picks.
2. **Her blink, as a real one.** Her upper lid comes down to her lower lid, which stays (her drawings already do this, once step 1 has placed them). Her irises dip down and toward her nose by 1 to 2 px while her lids are half-shut, and come back as they open, by the iris offset the irises' glide already uses.
3. **Only what moves glides.** When her expression changes:
   - each iris glides from where the old one was (built);
   - each brow glides from where the old one was (by its middle): her brows move up to 25 px between expressions (Claude-chan's surprised), the largest jump left;
   - between open and shut eyes, that eye passes through the half-shut lids for one step (50 ms), as in a blink; a wink too;
   - her blush fades in and out over 300 ms;
   - her mouth cuts: its drawings are cut differently around her lips (an open jaw, her cheeks in a smile), so the middle or top of its box moves 8 to 21 px where her lips do not, and gliding it would slide her whole mouth;
   - an eye as a whole never moves: there is nothing to glide.

   Her brows leading her eyes by a frame was dropped: gliding, her brows already move over 200 ms while her eyes cut, so her face does not change all at once, and one frame of lead would not show.
4. **Her head moves with her expressions,** a little, by the turn and nod the board already has: up and toward where her eyes look while she thinks, down when she is sad or shy, back when surprised, drooping when sleepy, turned away in a pout, her chin up as she laughs. Each expression's pose is design data (`make_layers.py`, `turn`), compiled into the pack. A full turn is a share of her face's width, so every character turns alike.

   **No tilt.** A tilt rotates her head over her still body. ADR-001's test of bending her picture about her neck on this board measured 51 ms a whole frame (nearest pixel; 97 ms smooth), about 400 ns a pixel spent on PSRAM traffic. Her head is about two thirds of the screen, so every frame that redraws it while tilted (the tilt's own motion, then every glance and sway of her hair) would cost about 34 ms on top of composing: over the frame's time. Her back hair is also baked into one picture with her body, which a tilt would have to separate. Her head drawn at one or two small tilts as extra pieces, a finite set paid in flash rather than time, belongs to step 5's pipeline.

5. **The pipeline after this ADR: analysed here, drafted as its own ADR.** Once steps 1 to 4 are on the unit, the layer sets are analysed: how much of each layer is hidden under others in every state she can reach, how much is the same from one state to another, which layers always show and move together, what each costs to compose. From that, a new ADR drafts the pipeline in stages, each with its own output: her seeds, her layers (the design), her animation (expressions, transitions, blink, gaze, the state machine and the commands the agent gives, compiled on the computer), then the optimized pack for the board. The optimizing stage is a separate step that never changes the design: every state and every transition frame is drawn from the design and from the optimized pack (by a copy of the board's composer, checked against the unit's screen), and compared. What she can show is finite: pieces merged where they always show and move together, a table of which pieces each state uses; what moves continuously (her gaze, her head's turn, her hair, the glides) stays a few layers the board moves.

Each step is shown to the owner on the unit (recorded) before the next is built.

**Not done, and why:**
- **A cross-fade of the eyes or the mouth:** it shows both at once (above).
- **Sliding a whole eye between expressions:** her eyes do not move on her face (the owner, above); a demo that did this looked wrong.
- **New in-between drawings from Qwen** for each pair of expressions: 13 states make over a hundred pairs, every one a new edit to check, and they would not fit in Claude-chan's pack.
- **Warping a part into the next one** (moving its pixels along a mesh, as Live2D does): too heavy to compose on this board at this frame rate, and the seeds' parts do not share points to warp between.

**Built: the irises' glide.** When her eyes change seed, each new iris starts where the old one was on the screen (its middle across, its bottom: the board knows both from the layers' boxes) and eases to its own place as her gaze does. A closed eye has no iris: from one, or to one, there is nothing to glide.

## How the unit shows it works

- Step 1: a sheet of every state's eyes on her calm face, before and after, for each character: both eyes sit on calm's lower lids, and nothing else of the expression changed.
- Steps 2 to 4: a recording on the unit (`xh.py record`, frame by frame into a GIF) of calm, thinking, calm, surprised, sad, happy and back, and of a blink slowed down, for each character, before and after. The owner judges it on the unit.
- Her blink, her gaze and her talking mouth look as they do now.
- Composing stays under the frame's time: the log's `compose_max_ms` while she changes expression.
