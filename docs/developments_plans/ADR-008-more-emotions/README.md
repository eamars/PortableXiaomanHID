# ADR-008: More emotions, for every girl

**Status: Draft** (2026-12-11), for the owner to approve. Starts once ADR-007 is closed (one ADR open at a time). Builds on ADR-007's pipeline: no new engine, new seeds and new lines of her animation.

## What we want

Each girl can show more of what she feels: anger, contempt, sulking at you, and some flirtatious and erotic faces, not only the eleven she has (neutral, smile, happy, laugh, wink, shy, surprised, thinking, sad, pout, sleepy). The same emotions for Xiaoman, Claude-chan and DeepSeek-chan, each drawn in her own picture's style.

## The owner's direction (2026-12-11)

- "consider if you need to add more emotions and how. For example, 鄙视，生气，不理你 etc. Some erotic emotions are also welcome. Not only Xiaoman, but all girls."
- From ADR-007: the pipeline is proven first and the girls follow it unchanged; states and commands are compiled on the computer, not worked out on the board.

## What we know (2026-12-11)

**How an emotion reaches her face.**
- Her face's expressions are data: the shared `tools/face_bake/animation.json`, compiled into each girl's pack (ADR-007).
- She chooses one with the face tool. Its list of eleven is written into the harness (`harness/core/tools.c`, the tool's enum and its check) and named again in each character file (`harness/characters/*.md`). A face in her pack that the list does not name never shows.
- Her mood picks the face she rests on. The "agitated" band falls back on pout, the strongest negative face she has.

**What existing layers already make (no new picture)**, drawn by her design renderer on all three (`logs/emotion_probe/composed.png`):
- 不理你 (sulking, ignoring you): her eyes shut, pout brows and mouth, her head turned away with her chin up. It reads clearly on all three. With her eyes glancing aside instead of shut, it reads as an annoyed look aside.
- Contempt from existing parts (half-shut lids, eyes down, chin up) reads as bored, not disdain: it lacks a lopsided, sneering mouth.
- An eye roll reads as "unimpressed", but her irises barely rise under half-shut lids.
- Her head's turn away is small, as the no-full-turn rule keeps it.

**What Qwen draws (a new seed each)**, probed on each girl's calm seed (`logs/emotion_probe/<name>_sheet.png`):

| Probe | Xiaoman | Claude-chan | DeepSeek-chan |
|---|---|---|---|
| angry (生气): V-shaped brows, glare, clenched teeth | works | works | works |
| contempt (鄙视): half-lidded, one brow up, a smirk | works, subtle | works | works |
| sultry: half-lidded, parted smile, light blush | works | works | works |
| flushed: deep blush, moist eyes, open breathless mouth | works (tears) | works | works (tears) |
| lip bite | fails: a grimace | fails | fails |
| kiss, first prompt: eyes shut, puckered lips | strange | strange | strange |
| kiss, second prompt: a small "3" pucker in her line art, eyes gently closed, light blush | works | works | works, small |
| tease: a wink and her tongue out | works | works | works |

- Every edit stayed on her face (2–4% of the picture for Xiaoman, 6–10% for the others, as their earlier seeds).
- The lip bite fails on all three, so the prompt is at fault, not the girl.
- The first kiss looked strange on all three (the owner): Qwen drew the lips as small glossy, shaded ones, a sticker on her line-drawn face, under the smiling arcs of her happy eyes, so she was smiling and pouting at once. Asked for a "3"-shaped pucker in the same line art as her other mouths, no gloss, eyes gently closed, it draws her own kind of mouth (`logs/emotion_probe/kiss_reprobe.png`). Shrunk to the board's size (her face about 126 px wide), it reads as a kiss on Xiaoman and Claude-chan; on DeepSeek-chan the pucker is a couple of pixels, and her blush is what makes it read as a kiss, not sleep (`logs/emotion_probe/kiss_board_scale.png`).

**What it costs in her pack**, measured from each state in the current packs (all three layouts together):
- A state with eyes, brows and a mouth of its own: 90–130 KB. Shut eyes or a mouth only: 10–50 KB. A skin of its own (a blush, like shy's): about 300 KB.
- Claude-chan's pack, the largest, is 3.36 MB in a 5.11 MB partition: about 1.75 MB free. The six new seeds above would take about 1.1 MB at most; less where a blush can reuse shy's skin. Composing costs the same: a frame draws the same number of layers whatever the state.

## What we do

1. **The emotions** (one shared list, each girl's own pictures):
   - **New seeds:** angry, contempt, sultry, flushed, kiss (the second prompt; its eyes, mouth and blush all from its seed), tease (prompts in `make_seeds.py`, what each gives the set in `make_layers.py`). The lip bite is left out unless a new prompt draws it.
   - **Composed from layers, no seed:** sulk (不理你), with her head turned away and her chin up. It is held until she changes it, not a moment.
   - **In her animation** (`animation.json`): each new expression's head pose (angry a little down, contempt and sulk chin up and aside); kiss and tease are moments that settle into a smile.
   - A blushing state reuses shy's skin where the comparison shows its blush is close enough, and has its own skin (flushed's tears) where not.
2. **Her list of faces from her pack.** The face tool's list and a line on when to show each come from her compiled animation, not from the harness's code. On the unit, the harness reads them from her pack at start (the tool's bytes stay fixed for one pack, so its cache holds); on the computer, from the compiled animation. The character files stop naming faces. Her "agitated" mood rests on angry, not pout.
3. **Each girl through the pipeline:** her seeds, the split, the bake, `compare.py` against her design, `check_board.py` on the unit, her recording.

**Not in this ADR:** a feeling kind for desire, so her mood could rest on a sultry face. That changes how she behaves, not only what her face can show; it comes back if the owner wants it once she has the faces.

## How the unit shows it works

- Each girl's new faces, on the unit, match her pack as the board's copy draws them, pixel for pixel (`check_board.py`); `compare.py` keeps her within about 1% of her design.
- Asked in chat to be angry, sulk, or flirt, she shows the face, and the owner judges how each looks on each girl.

## Decisions for the owner

- **Which emotions.** Recommended: the six seeds that worked and the sulk. Cost of more: another 90–300 KB a face per girl, and a probe first.
- **Her list of faces from her pack** (step 2). Recommended: one list, made once, cannot drift from what her pack holds. Cost of keeping it in the harness's code: every new face is a firmware change and two character files, and a list that names a face her pack lacks fails only when she uses it.
