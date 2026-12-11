# ADR-008: More emotions for every girl, and every event as something she feels

**Status: Built** (2026-12-12), closed by the owner once its checks passed: every step built, each girl's 19 faces on the unit identical to her pack, her life cycle without a fault, and each girl asked by her own agent for every face (`progress.md`). Approved by the owner 2026-12-11. Builds on ADR-007's pipeline (new seeds and new lines of her animation) and on ADR-005's events (a touch reaches her as a knock does, and nothing reaches her face but through her).

## What we want

Each girl can show more of what she feels: anger, disgust, sulking at you, and some flirtatious and erotic faces, not only the eleven she has (neutral, smile, happy, laugh, wink, shy, surprised, thinking, sad, pout, sleepy). The same emotions for Xiaoman, Claude-chan and DeepSeek-chan, each drawn in her own picture's style.

What the board does by itself is what a body does without a thought (blinking, glancing about, her bangs swinging, the screen staying upright); whatever needs a thought is her agent's. What happens to her (a touch on her screen, a knock, a shake, being picked up, being lifted from her sleep) is something she answers as she chooses, never a reflex of the face. She is told in words what happened, for a touch where on her and how (a tap on her nose, a stroke down her hair), and her face shows what she makes of it.

The controls her agent has (her expression, where she looks, what she says) and the events she is told of are one interface, offered over the network as today, so that another agent can drive the unit the same way: when her own agent is not running, or when the unit serves as the face and senses of a dedicated agent on a computer (as Claude Code drives it now).

## The owner's direction (2026-12-11)

- "consider if you need to add more emotions and how. For example, 鄙视，生气，不理你 etc. Some erotic emotions are also welcome. Not only Xiaoman, but all girls."
- "I want you to decouple the touch event. The touch event shall be considered as an input event to the agent, not to be responded at real time to the UI. And the touch shall be translated to AI readable text, not a coordinate or such, like a specific location being touched so the agent don't need to perform transform etc."
- "I don't want any direct event to control the UI. Like the pickup event should still be input as a agent input."
- "any reaction that is not controlled by people's mind (for example blink) belongs to the UI, and anything that requires human to 'think', goes to the agent. And the agent will have the interface to control the UI just like what we are using today. And I want the external agent control interface just like today to expose those controls in case the agent is not running, or the same service is repurposed as the HID for the dedicated agent, like you."
- On 嫌弃 (disgust): the first contempt face was not striking enough ("嫌弃脸不够带感"); learn from the look of the girls in 嫌な顔されながらおパンツ見せてもらいたい. Its reference picture is for us to look at only, not fed to Qwen; only her face is taken, the series' framing is not.
- On Claude-chan: her picture was drawn nearly full length, Xiaoman's and DeepSeek-chan's head and shoulders; the board shows almost only her upper body, so redraw hers for finer detail.
- From ADR-007: the pipeline is proven first and the girls follow it unchanged; states and commands are compiled on the computer, not worked out on the board.
- On what see-through is sent: "for seeded image and anything that is fed through the see-through it should be the full head, and upper torso that should not be clipped BEFORE sending to the board. The board can clip of course if the image is larger."
- "Remove the old eye and mouth pipeline and other stale assets before the finish of ADR-008."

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
| disgust (嫌弃), from the owner's reference in words: eyes narrowed in a squint looking down at you, a red blush across cheeks and nose, clenched teeth, mouth corners down | works, but brows as angry's | works, but brows as angry's | works, but brows as angry's |
| disgust edited: "eyebrows much less slanted, only slightly knitted; blush a little lighter" | works | works | works |
| lip bite | fails: a grimace | fails | fails |
| kiss, first prompt: eyes shut, puckered lips | strange | strange | strange |
| kiss, second prompt: a small "3" pucker in her line art, eyes gently closed, light blush | too small | too small | too small |
| kiss, third prompt: her seed and the reference kiss in words, a large rounded pink pucker, eyes gently closed | too big, too vivid | too big, too vivid | too big, too vivid |
| kiss, asked "small, a faint pink" from her seed | too small | too small | too small |
| kiss, the third one edited: "a third smaller, much paler, matte" | works | works | works |
| tease: a wink and her tongue out | works | works | works |

- Every edit stayed on her face (2–4% of the picture for Xiaoman, 6–10% for the others, as their earlier seeds).
- The lip bite fails on all three, so the prompt is at fault, not the girl.
- The kiss took three prompts. The first two drew the pucker too small to see at the board's size (the owner: "the mouth was rendered too small"; the second, asked for line art only, was smaller still). Qwen's text-to-image model, asked for the classic anime kiss face, showed what reads (`logs/emotion_probe/kiss_ref/sheet.png`): a filled, rounded pink pucker, taller than wide, about a sixth of the face's width, under gently closed eyes. That kiss described in words, on her own seed picture (the owner's direction: her seed, and text for the expression; the reference pictures are in another style), draws a pucker that reads at the board's size on all three (`logs/emotion_probe/kiss_try3.png`); on Claude-chan it comes out larger than the references'.
- The third kiss's lips stood out too much and looked aggressive (the owner). Asked from her seed for a small, faint pucker, Qwen drew it too small again: it jumps between extremes and does not follow a size given as a share of her face. Asked instead to change the large kiss relatively ("a third smaller, much paler, matte"), it lands between them (`logs/emotion_probe/kiss_try5.png`).
- The lesson for every new face: at the board's size her face is about 126 px wide, so a feature must be judged there, not on the seed. A text-to-image reference shows what the expression should look like; her own seed and a description of it keep her style; a feature that comes out too strong is toned down by a second, relative edit of that seed, not by a new description.

**Touch today** (`face_view.c`, `her.c`):
- The face answers a touch by itself, at once: a finger down, she looks toward it; a tap, she is happy (laughing one time in three); three quick taps are a pat, and she is shy. Her agent decides none of it.
- Her agent hears of touches only as counts, added to her next turn when someone sends her a message: "Since your last message, someone touched your screen: 2 taps and 1 pat; the last one just now." A touch never starts her turn by itself, and nothing says where it was.
- Her body's events already take the path a touch needs (ADR-005): an event marks her inbox, she waits 3 s for what follows, and the turn starts with one line in words ("[device] Something happened to the device you live on: at 01:31 you were picked up off the table").
- **Every other event that reaches the screen without her** (`body.c`, the only caller of the face besides her and the remote tools):
  - a knock: surprised; a shake: dizzy; picked up: surprised, then happy (`face_view_react`), each as well as reaching her as an event;
  - laid face down and still: the screen goes dark; lifted: it lights, with a scripted sleepy face and a blink (`face_view_sleep`), as well as the event;
  - the unit turned: the screen turns to stay upright (`face_view_rotate`);
  - the unit moving: her bangs swing as a spring (`face_view_motion`).
  A touch does not wake her: her sleep follows how the unit is held.

**The interface today** (`remote_http.c`, `GET /` lists it): an outside agent can already set her expression (`/express`), where she looks (`/look`), and what the bubble says (`/say`), through the same face functions her own agent's face tool calls. It cannot learn what she can show (`/express` names a fixed list in its help text), and it is not told what happens to her: `/touches` gives raw coordinates, and her body's events (knocks, pickups, waking) reach only her own agent. Her own agent cannot be switched off but by taking away her settings.

**Where on her a touch is, in words** (`logs/touch_map_probe.png`): from her design layers, each spot of the screen is the part drawn on top there at rest, and her face skin is divided by its features (forehead above her brows; her cheeks beside her nose, down to her mouth; her chin below it). Probed in portrait on all three, the screen reads as forehead, her left or right eye and eyebrow, cheeks, nose, lips, chin, ears, bangs, hair, headdress, neck, chest, shoulders, and beside her. Her left is the viewer's right. Two faults to fix in the build: the edges of her nose and lips have gaps that read as "beside her", and the chest and shoulders are split by a straight line, not her clothes.

**Claude-chan's picture** (its LoRA job, `logs/see_through/claude/lora/job0.json`): drawn on a tall canvas (960 × 1472) with "standing straight, arms at sides", her LoRA drew her nearly full length though asked for her upper body. Her face is 215 px wide in her seed against Xiaoman's 402 and DeepSeek-chan's 622, and the landscape face layout shows it 306 px wide: enlarged 1.4×, where the others are shrunk. With her face small in the picture, Qwen's edits of her also changed more of it (12–18%, against 3–10% for the others).

**What it costs in her pack**, measured from each state in the current packs (all three layouts together):
- A state with eyes, brows and a mouth of its own: 90–130 KB. Shut eyes or a mouth only: 10–50 KB. A skin of its own (a blush, like shy's): about 300 KB.
- Claude-chan's pack, the largest, is 3.36 MB in a 5.11 MB partition: about 1.75 MB free. The six new seeds above would take about 1.1 MB at most; less where a blush can reuse shy's skin. Composing costs the same: a frame draws the same number of layers whatever the state.

## What we do

0. **Claude-chan drawn closer:** her LoRA route again, on a square canvas, head and shoulders; a few candidates for the owner to pick from; Qwen straightens the one picked into her calm picture, as before. Every seed of hers, the old states and the new, is made again from it.
1. **The emotions** (one shared list, each girl's own pictures):
   - **New seeds:** angry, disgust (the reference in words at seed 20261816, then the softer edit of it at seed 20261916, the try the owner picked for all three), sultry, flushed, kiss (the third prompt at seed 20261416, then the relative edit of it at seed 20261716, the try the owner picked for all three; its eyes, mouth and blush all from its seed), tease. Each is judged at the board's size before it is taken. (prompts in `make_seeds.py`, what each gives the set in `make_layers.py`). The lip bite is left out unless a new prompt draws it.
   - **Composed from layers, no seed:** sulk (不理你), with her head turned away and her chin up. It is held until she changes it, not a moment.
   - **In her animation** (`animation.json`): each new expression's head pose (angry a little down; disgust chin up, so she looks down at you; sulk chin up and aside); kiss and tease are moments that settle into a smile.
   - A blushing state reuses shy's skin where the comparison shows its blush is close enough, and has its own skin (flushed's tears) where not.
2. **Her list of faces from her pack.** The face tool's list and a line on when to show each come from her compiled animation, not from the harness's code. On the unit, the harness reads them from her pack at start (the tool's bytes stay fixed for one pack, so its cache holds); on the computer, from the compiled animation. The character files stop naming faces. Her "agitated" mood rests on angry, not pout.
3. **Touch as something she feels:**
   - **Her touch map, compiled on the computer** (`bake_board.py`, from her design layers, as the probe): for each layout, the part of her at each spot of the screen, at half the panel's resolution, and the part's name in words ("your left cheek", "your hair"). Into her pack, so the board needs no knowledge of her parts; about 15 KB a girl.
   - **The board turns a touch into words** (`face_view.c`): a tap; taps again in a moment on the same part ("tapped your head three times"); a stroke, a finger moving across her, from where to where ("stroked your hair, from the top of your head down to your left shoulder"); a hold, and how long. Her head's small turn is left out: the map is her face at rest.
   - **It reaches her as an event** (`her.c`, ADR-005's path): one line in her turn, "[device] Someone touched you: at 14:02 you were stroked …; at 14:02 your nose was tapped twice." Touches gather until 3 s after the last one. The counts in her next message's note go.
   - **The face no longer answers a touch by itself:** no look toward the finger, no happy, laugh or shy. Her face shows "thinking" while her turn runs, as for any message, then what she chooses, or nothing (stay silent).
4. **No event drives her face** (`body.c`, `face_view.c`): a knock, a shake, being picked up reach her only as events, with no face of their own; on waking, the screen lights with the face she had, and her waking expression is hers (the event already tells her she woke). What her face shows is only what she chooses, her mood, and her own life (blinks, glances). Three things stay on the board, none of them a reaction in her place:
   - the screen turning to stay upright: it keeps her picture the right way up, and waiting for her turn would leave her upside down for seconds;
   - her bangs swinging with the motion: physics, as her blinking is;
   - the screen dark while she lies face down: it darkens a screen nobody can see, and saves its power.
5. **One interface, for her agent and any other** (`face_view.c`, `her.c`, `remote_http.c`):
   - **What she can show** comes from her pack: her faces and looks, each with its line on when to show it. Her face tool takes them (step 2), and `GET /faces` gives the same list, so an outside agent reads it instead of a list in the help text.
   - **The controls** stay as today (`/express`, `/look`, `/say`), the same calls her face tool makes; the last command wins, whoever sends it.
   - **What happens to her, in words:** every event (a touch where on her and how, a knock, a shake, a pickup, falling asleep, waking) goes into one feed, in the words her agent gets. Her own agent reads it; `GET /events?from=N` gives it to anyone else, as `/log` does its lines (the next position in a header; `wait=SECONDS` to hold the request until there is one). `/touches` (coordinates) goes; `/touch` and `/event` stay, to test the path, and now produce events like real ones.
   - **Her own agent can be switched off** (`POST /her?on=0`, kept across restarts): events then go only to the feed, and nothing on the unit answers them, for an agent on a computer to drive her. `xh.py` gets `events` and `her on|off`.
6. **Each girl through the pipeline:** her seeds, the split, the bake, `compare.py` against her design, `check_board.py` on the unit, her recording.
7. **The old eye and mouth pipeline goes**, now that every girl has a layer set: on the computer `make_parts.py`'s per-state edits, `bake.py`, `check_parts.py`, the sprite bake in `bake_board.py` and the mockup that draws its parts (`tools/face_mockup/`), with each girl's edits, `face.json` and the base pictures no calm picture comes from; on the board the sprite face (`face_part.c`) and its branches in `face_view.c`. What the layered pipeline still takes from them stays, moved where it belongs: the image service's calls, and where Xiaoman's eyes set every girl's place on the screen (two numbers). AGENTS.md follows. The ADR does not close with any of it left.

**Not in this ADR:**
- A feeling kind for desire, so her mood could rest on a sultry face. That changes how she behaves, not only what her face can show; it comes back if the owner wants it once she has the faces.

## How the unit shows it works

- A touch on her nose, a stroke down her hair, three taps on her head each reach her as a line saying where and how (her chat log shows it), and her face changes only when she answers. A knock, a shake, a pickup, a wake likewise: recorded on the unit, her face does not change before her turn.
- With her own agent off, an agent on the computer reads her events (`xh.py events`), and drives her face and bubble through the same controls; its touches arrive in the same words. The time from the finger to her face is measured on the unit (her turn on the local engine; not measured before).

- Each girl's new faces, on the unit, match her pack as the board's copy draws them, pixel for pixel (`check_board.py`); `compare.py` keeps her within about 1% of her design.
- Asked in chat to be angry, sulk, or flirt, she shows the face, and the owner judges how each looks on each girl.

## Decisions for the owner

- **Which emotions.** Recommended: the six seeds that worked and the sulk. Cost of more: another 90–300 KB a face per girl, and a probe first.
- **No event drives her face** (steps 3 and 4), as the owner directs. Its cost: her face answers a touch, a knock or a pickup only after her turn starts (3 s of gathering, then the engine's time to her face), where today it answers at once; while the computer's engine is off, she shows nothing of them.
- **Her own agent off, by a switch** (step 5). Recommended: a dedicated agent should not have her answering beside it. Cost of not having it: both answer every event, the last command wins, and her settings must be removed to stop her.
- **What stays on the board** (step 4): the screen turning upright, her bangs' swing, the screen dark face down. Recommended, for the reasons there. The cost of giving them to her too: a turn's delay before her picture is the right way up, bangs that hang still while she is carried, and a tool for her to put the screen out.
- **Her list of faces from her pack** (step 2). Recommended: one list, made once, cannot drift from what her pack holds. Cost of keeping it in the harness's code: every new face is a firmware change and two character files, and a list that names a face her pack lacks fails only when she uses it.
