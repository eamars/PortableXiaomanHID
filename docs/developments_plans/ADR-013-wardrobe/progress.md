# ADR-013 progress

## Step 1: the probe, on Xiaoman (2026-12-13)

**Made:** `tools/face_bake/make_wardrobe.py` asks Qwen for each item as an edit of her calm picture, moved back onto it, three candidates each, with a sheet that shows where each changed her. Five outfits (a sailor uniform, a cream sweater, a pale blue hoodie, and the other girls' clothes as the owner asked: Claude-chan's ruffled blouse with its daisy brooch, DeepSeek-chan's maid dress), three accessories (a small flower clip, Claude-chan's daisy pin with its ribbon and tassel, DeepSeek-chan's maid headband) and one look of makeup (pink eyeshadow, coral lips). The owner left the picks to the agent (`characters/xiaoman/wardrobe/`, `wardrobe.json`).

In every candidate her face and hair stayed where they were: only the clothes or the accessory changed (her hair's outline moved by a pixel at most). The maid dress has short sleeves, so it redrew her arms too.

**Measured** by putting each pick through her whole path as the calm picture of a copy of her (see-through, `make_layers.py`, `bake_board.py --preview`, `analyse_pack.py`), against her own pack (KB per layout):

| | layer | landscape face | talking | portrait | all three |
|---|---|---|---|---|---|
| her own shirt | body | 19 | 30 | 110 | 159 |
| sailor | body | 20 | 37 | 110 | 167 |
| sweater | body | 16 | 20 | 83 | 120 |
| hoodie | body | 26 | 45 | 123 | 194 |
| Claude-chan's blouse | body | 18 | 28 | 108 | 155 |
| maid dress | body | 18 | 35 | 111 | 164 |
| flower clip | headwear | 0 | 3 | 3 | 6 |
| daisy pin | headwear | 10 | 13 | 18 | 42 |
| maid headband | headwear | 1 | 6 | 16 | 24 |
| her 18 mouths | mouth_* | 119 | 53 | 47 | 219 |

(The `body` layer is her top with her neck and what is below it, so these are an outfit's whole cost. The rest of each copy's pack differs from hers by see-through splitting her calm face a little differently each time; only the outfit layer would be stored per outfit.)

What it says:

- **An outfit costs 120–195 KB of flash**, less than the 0.3 MB estimated. Her face partition has 509 KB left: two outfits fit, not five. The five picked, the three accessories and a set of made-up mouths come to about 1.1 MB: **the partition change is needed for this wardrobe** (decision 3).
- **PSRAM is the tighter limit.** Only what she wears would be there, but a slot sized for her largest outfit is 35 KB more than her own shirt, and an accessory up to 42 KB more, against the least ever free with her pack, 53 KB. Step 2 must find room (her pack baked again, or the rest of the firmware's peaks) before adding a slot.
- **Clean seams** in every layout for the sailor uniform, the hoodie, Claude-chan's blouse and the maid dress.
- **The sweater shows a hole** where its wide neckline leaves her collarbones bare: see-through puts that skin in no layer (not her neck, not the sweater), and the bake keeps her uncut picture's skin there only where it is a part of her body. To fix in step 2: keep her skin wherever her uncut picture shows her and nothing of her head is over it.
- **The sailor uniform's split fell short of the check on her body below her chin** (0.73 of her face's height, against 0.75); the probe lowered the check to 0.7. To settle in step 2: an outfit takes the line from her own calm split, or its picture is extended as hers was.
- **Accessories high on her head are off the screen in landscape**, where her face fills it: the flower clip does not show at all, the maid headband hardly, the daisy pin only by its tassel. In portrait the clip and the pin show; the headband is cut by the top of the screen. The draft said accessories show in every layout: that is true only of one near her face (by her ear, glasses, a choker). A headband needs her placed by the top of her head (or a smaller one).
- **Makeup as a colour on her mouths would hardly show**: most of her mouths are a line, and Qwen's made-up face has a different mouth (parted, full coral lips) where hers is a line. A set of made-up mouths drawn by Qwen from each of her seeds costs about what one outfit does (her 18 mouths are 219 KB), so drawing them is affordable after all; it costs the owner one sheet of her expressions to look over per look. The eyeshadow is faint and sits on her skin around her eyes: a small layer over her skin, a few KB.

**Verdict:** clothes work as planned, at about 160 KB an outfit, with two fixes to the bake. For this wardrobe the face partition must grow, and PSRAM needs room found first. Makeup changes course: drawn mouths per look, not a colour laid on her line mouths.

**The owner's decisions on it** (2026-12-13): grow the face partition by 1 MB, the firmware slots from 4 MB to 3.5 MB each; makeup as a set of mouths drawn per look.

## Step 2: her clothes and accessories on the board, on Xiaoman (2026-12-13)

**Made:**

- `make_layers.py <name> --wardrobe` splits each item's picture (cut to the crop, and whole) and builds `characters/<name>/wardrobe/<item>/`: an outfit as her body's parts and her picture's rest, an accessory as what is on her head. The sweater's hole is gone: her picture's skin is kept where it is in no part and below her head. A wardrobe split must give her face, both hair layers and the item, or it is split again from the next seed: see-through dropped her back hair in six of the sixteen splits, and with it missing her hair went into the outfit (her pack grew to 6.2 MB). The sailor uniform's chin check is no longer asked of a wardrobe picture: its split is lined up with her calm one, which passed it.
- `bake_board.py`: pack version 4. Each outfit is `body@<item>` (her own shirt `body@shirt`), each accessory `headwear@<item>`, stored after everything she always uses, with a `wardrobe` text (each item's kind and what it is in words). Her pack: 5.15 MB of the 5.9 MB partition.
- `render.py`, `animate.py`: what she wears and a change. A change takes `wear` ms (800, `animation.json`): the new item fades in over the old in the first half, the old fades out under it in the second, so nothing behind shows through. `animate.py` and `xh.py record` take `wear`.
- The board: her worn items are copied into PSRAM; a change fades as on the computer; what she wears is kept per character in NVS; `GET /wardrobe`, `POST /wear?item=`, the settings `wardrobe.outfit` and `wardrobe.accessory`, and what she wears in `/status`.
- `partitions.csv`: firmware slots 3.5 MB, the face partition 5.9 MB; written by USB.

**What went wrong on the way, and the fixes:**

- **A boot loop.** Copying an item out of flash (and keeping it in NVS) ran on the screen's task, whose stack is in PSRAM: ESP-IDF stops the chip for flash work from such a task. The rule was already the firmware's (settings.c); the wardrobe broke it. Now that work is done at start on `app_main`'s task, and by the settings' task through the two new settings; the screen's task only shows the change and lets items go.
- **No crash was ever written down.** `MINIMAL_BUILD` left `espcoredump` out of the build, and its settings with it, though `sdkconfig.defaults` asked for core dumps and the partition table has their partition. It is in the build now, and `/status` says the last crash's task, PC and backtrace, so a crash can be read over Wi-Fi.
- **PSRAM.** With all three layouts in PSRAM, 333 KB was free; an outfit needs up to 195 KB, two during a change, and PSRAM broke into pieces (its largest free block fell to 112 KB after a few changes, under the hoodie's 123 KB portrait image). `/screen` took 255 KB for its picture: it now draws a band of rows at a time (18 KB). **The owner's decision** (2026-12-13): only the layouts of her orientation are in PSRAM. Each image is copied on its own; a turn between portrait and landscape copies the new orientation's layouts on the caller's task, rebuilds her, then lets the old go.

**Measured on the unit:**

| | before | now |
|---|---|---|
| PSRAM free, portrait | 333 KB | 3,550 KB (largest block 2.5 MB or more) |
| PSRAM free, landscape | 333 KB | 1,466 KB |
| a turn between portrait and landscape | about 130 ms | 400–540 ms (copying her layers from flash) |
| a turn within an orientation | about 130 ms | 130–140 ms |
| 40 random wardrobe changes in a row | some refused | none refused |
| a change (the request to the fade starting) | | 60–150 ms |

What she wears is put on again after a restart.

**The computer against the unit** (`animate.py xiaoman animate_wardrobe.json --unit`, portrait, 11.5 s: five outfit changes, two accessories, one taken off, two expressions): every frame identical, pixel for pixel (after the fix below; before it, within 8 of 255). The first comparison found two faults, one on each side, now fixed: the computer faded the accessory she wore along with an outfit change, and the board put an accessory on over nothing at once instead of fading it in; both now take the kind of item changing from the frame.

**A recording ran each command 10 ms late** (found here; since ADR-010). With her clock stopped, `/clock?step` moves it on 10 ms at a time and runs LVGL's timers after each; the screen's commands (ADR-010) wait in a queue that is one of those timers, so what the script asked (an expression, a change of clothes) ran 10 ms into the step, where `animate.py` runs it at the step's start, as ADR-008's board did. It showed as her `happy` eyes' passing lids one frame longer on the board, and as each fade on the board about 6 of 255 behind. Now a step first runs the commands waiting (`screen_run_waiting`). Both checks, the expressions (`animate_check.json`, 12 s) and the wardrobe (11.5 s), are identical on the unit and the computer, every frame, pixel for pixel.

## Step 3: makeup on the board (done)

A look of makeup is all her mouths drawn made up, by Qwen, from each of her seeds: Xiaoman's first look, `coral` (coral pink lipstick), worn over any outfit and accessory, in every expression.

**Made:**

- `make_wardrobe.py <name> <look> --states` has Qwen make up each of her expressions' seeds (two candidates each, one sheet, `logs/wardrobe/<name>/<look>_states.png`); `take <look> <state> N` keeps them in `characters/<name>/wardrobe/<look>/seeds/`. Asked only to keep "her mouth", Qwen closed every mouth into neat painted lips (her clenched teeth, her open dizzy mouth gone); told what each mouth is (`MOUTHS`), it keeps them. The picks: one candidate an expression, the mouth closest to her own and her blush kept where she has one.
- `make_layers.py <name> --wardrobe` splits each made-up seed and keeps its mouth as her own mouths are kept; `bake_board.py` stores them as `mouth_<state>@<look>` (her pack: 5.38 MB of 5.9 MB; a look about 0.2 MB).
- The board, `render.py` and `animate.py`: makeup is a third kind beside outfit and accessory. With a look on, each mouth is the look's (her own where the look has none); a change fades as clothes do. NVS keeps it per character; settings row `wardrobe.makeup` ("Makeup"); `POST /wear?item=coral`, and `item=none&kind=makeup` takes it off; `/status` and `/wardrobe` say it.

**No eyeshadow.** Laid over her skin as one layer at her calm lids, it showed a pink line over every other eye (above her shut eyes in `happy`, a second crease over open ones), and at the panel's size it cannot be seen at all. Right would mean an eyeshadow layer for every eye state, moved with each eye: work for nothing visible. A look is her lips.

**The computer against the unit** (`animate_makeup.json`, portrait, 11.5 s: the look put on, five expressions, an outfit change over it, the look taken off): every frame identical, pixel for pixel; `animate_wardrobe.json` and `animate_check.json` still identical. Her look is put on again after a restart.

**Two flaws the owner saw on the unit** (her `flushed`, with and without coral), and their fixes:

- **A mark by her mole**: "moist eyes" had Qwen draw tear and sweat drops on her cheek in her `flushed` seed (ADR-008), and the board drew them. Qwen took them out (`make_seeds.py`, `THEN`), three candidates; the owner picked the third, which keeps her eyes moist.
- **Her mouth's colour stood out**: each mouth was its seed's pixels within see-through's mouth, grown, so it carried a patch of its seed's skin (up to 4,500 px for `flushed`). Its tone was moved to calm's skin, except for a state with a skin of its own, on the belief that its mouth lies on that skin; but the board draws a state's skin only where it differs clearly from calm's, which is not round her mouth, so those mouths (`flushed`, `shy`, `sultry`, `kiss`, `disgust`, and every look's `calm`) were 10 to 20 levels pinker than the skin under them. Now a mouth keeps only what is not skin (its lines, lips, teeth, what is inside, holes filled) with a soft edge, and nothing is toned, since moving its tone moved its lips' colour too. The owner chose it from a sheet of every mouth before and after; her pack is 0.17 MB smaller.

Rebuilt with both: `lifecycle.py` finds no fault in 342 changes; on the unit, a script of her skins' states with coral put on and taken off (`flushed`, `kiss`, `sultry`, `disgust`), `animate_makeup.json` and `animate_check.json` are identical to the computer, every frame. Her own set's `rest` is rebuilt with step 2's gap fill too (the first rebuild of her own set since); her shirt is unchanged on the screen.

## Step 4: she changes it herself (done)

**Made:**

- Her agent's `dress` tool (`harness/core/tools.c`), made from her face pack's wardrobe as `face` is from her faces: one outfit, one accessory and one look of makeup of hers, each by name with what it is in words, `none` to take off an accessory or makeup; only what she changes is given. Whether and when is hers; the tool says so and nothing more. What she wears is in `device` status and in the tool's answer. The tool is there only where a face has a wardrobe (`hx_ui_t`: `wardrobe`, `dress`, `worn`); `harness.exe chat --wardrobe FILE` gives the computer's harness one, for trying her on it.
- On the unit she dresses through her settings, as the owner's pages and the network do (the settings' task reads flash), so there is one way to change what she wears. A change says who made it (`settings_set_by`), and becomes an event in her feed: her own quietly ("you changed into ...", "you put on ...", "you took off ..."), anyone else's told to her ("the remote control changed you into ...", "someone on your settings page took ... off you"). An item's words are said to her: her shirt is "your own white shirt".

**On the unit**, her own agent, unprompted about what to wear: asked whether she would like to dress up for a summer festival, she put on her sailor uniform, Claude-chan's daisy pin and coral lipstick, and said there was no yukata, so the sailor uniform it was. The remote control then changed her into the hoodie: she was told, and answered that the hoodie suits a summer night, her pin and lipstick still on. The events read as above; what she chose is kept across a restart (step 3's check, the same path).

Left: step 5, the other girls.

## Step 5: the other girls (done)

Claude-chan and DeepSeek-chan each have a wardrobe made the same way from their own pictures, picked by the agent on the owner's word ("take your picks"), every item seen on the owner's sheet (`logs/girls_picks.png`):

| | her own | outfits | accessories (over the one of her own, which stays) | makeup | pack |
|---|---|---|---|---|---|
| Claude-chan | `claude_blouse` | sailor, sweater, hoodie, DeepSeek-chan's maid dress | white flower clip, DeepSeek-chan's maid headband | coral | 4.82 MB |
| DeepSeek-chan | `maid` | sailor, sweater, hoodie, Claude-chan's blouse | white flower clip, Claude-chan's daisy pin | coral | 4.94 MB |

Their own layer sets were rebuilt first with the new mouth cut (the owner's choice from a sheet of every mouth, before and after: Claude-chan's disgust, flushed, sultry and kiss carried a patch of skin). An item keeps its name across girls (`maid` is DeepSeek-chan's dress, worn by Claude-chan or her own). see-through counts DeepSeek-chan's ears, bows and headband as her headwear, so each accessory of hers carries a copy of them, drawn over her own in the same place. Claude-chan's maid dress gave a `handwear` layer (its sleeves); her layer order has no place for it, and the sleeves are in the dress's rest too: 92 of its 185,401 pixels are under nothing else.

**A fault found on the way:** the bake's previews drew her bangs over her accessories (each layer was placed by the first word of its name, and `front_hair` read as "front", which has no place), so a clip in her bangs did not show in the preview. The board's order is its own and was never wrong; the previews now are right.

**A fault the owner found in the animations:** Claude-chan's sailor collar cut through her hair. An outfit's rest (its picture below the crop) left a hole wherever its own split put something of her head over her body, for the board to draw her own over it; but the sailor's split called her strands over the collar front hair where her calm split calls them back hair, and her own front hair does not reach there, so the collar showed through. The hole now follows her calm split's head, which is what the board draws over the rest. Her own rests are unchanged, byte for byte; Claude-chan's sailor gets 26,704 pixels of her hair back, and DeepSeek-chan's sweater, hoodie and blouse lose the faded tips of her hair over them (the same fault, milder); everything else moves by under 60 pixels on the panel (`logs/rest_fix_sheet.png`).

**Checked on the computer:** `compare.py` (her design against the board, every state and change, every layout): Claude-chan 0.9 to 1.7% of pixels clearly different on average, DeepSeek-chan 0.6 to 1.3% (ADR-008: 0.5 to 1.7%); `lifecycle.py`: no fault in 342 changes, each.

## How the unit shows it works

- **Every item on the unit, in portrait and landscape:** a script of each girl's changes (her outfits, accessories and coral, put on, over each other and taken off, between expressions), recorded on the unit and drawn on the computer: every frame identical, pixel for pixel, for all three girls in both orientations (Xiaoman 230 frames, the others 250, each way).
- **A change:** from the remote control, her settings pages and her own tool; it starts 60 to 150 ms after it is asked and fades over 0.8 s.
- **Nothing slower:** composing under the fixed workload (`bench_board.py`), Xiaoman 9.2 ms a frame with nothing on and 9.6 ms in the maid dress, daisy pin and coral, against 11.0 ms before this ADR; her round trip (`rtt.py`, taps), the board's part from asked to drawn 18 to 34 ms (median), against 0 to 39 ms before. Her engine was slower that night (the computer's GPU shared with another agent): not the board's.
- **Memory:** an hour of use (an expression every 10 s, a change of wardrobe every 30 s, a turn every 5 minutes, a screen grab every 2): the least PSRAM ever free 164 KB (53 KB before this ADR), its largest free block never below 1.06 MB, none of the 120 changes refused, no crash; her pack read from PSRAM throughout.
- **Kept:** what she wears is put on again after a restart; each girl keeps her own (Claude-chan's sailor uniform and clip were on her again after DeepSeek-chan's face had been on the unit, and Xiaoman came back in her own shirt).
- **Her own choice:** she dresses herself when the moment invites it (asked whether she would like to dress up for a summer festival, she chose the sailor uniform, daisy pin and coral and said why). In five conversations that never mention clothes (a cold night with the heater broken, going to bed, a sunny morning, friends coming to a party, a photo together; the computer's harness, a scratch data folder, not her own memory) she changed nothing: whether and when is hers, and the tool's words do not push her. She sees what she wears only by asking for her status; telling her at the start of each conversation would let it come to mind as it does to a person: the owner's call. An external agent dresses her over the network with her agent off (`/wear`).
- **The owner's eye:** every item on her sheet before it went in; on the unit, left to the owner (below).

**Left for the owner's hands and eyes:**

1. Look at each girl's items on the unit's own screen: `POST /wear?item=<name>` or her settings page (Her: Outfit, On her head, Makeup).
2. Whether she should be told what she wears when each conversation starts (above), or left to ask.
