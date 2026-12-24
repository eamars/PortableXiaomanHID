# ADR-013: Her clothes and her makeup, changed by her

**Status: Built** (2026-12-14): all five steps; what was measured, and what is left for the owner's hands and eyes: [progress.md](progress.md). History (2026-12-13): approved with the recommended decisions below. After step 1 (2026-12-13) the owner decided: the face partition grows by 1 MB (the firmware slots 3.5 MB each, one USB flash), and makeup is drawn: a set of her mouths per look, not a colour laid on her own. Step 1 is a probe on Xiaoman that builds nothing on the board; it decides what the rest costs. After step 2 the owner decided (2026-12-13): only the layouts of her orientation are kept in PSRAM, to make room for her wardrobe.

## What we want

**Changed by the owner on 2026-12-24 (ADR-015):** she alone chooses what she wears. The rows on her settings pages are gone, and the network dresses her only while her own agent is off, for another agent that drives her.

Each girl can wear more than one outfit and more than one look of makeup, and change them while she runs: not often, but when she chooses. She changes them herself, through her agent; the owner can change them on her settings pages, and any other agent over the network, the same way. What she wears is kept across a restart, and she and any agent driving her are told when it changes.

Her look stays hers: every outfit and every look of makeup is made from her own pictures, as her face is (ADR-001).

## The owner's direction (2026-12-13)

- "I'd like to see if we can dynamically change the clothing and make up, perhaps not often, but it should be adjustable at least by the girl themselves."
- Ideas raised: a facial makeup layer; different clothing.

## What we know (2026-12-13, measured on the unit and checked in the code)

### What the screen shows of her clothes

From her calm face as the board draws it (`bake_board.py --preview`), all three girls:

- **Landscape, her face** (the layout she is in most): almost none of her clothes; at most the edge of a collar.
- **Landscape, talking**: her collar and shoulders.
- **Portrait**: her top, from the collar to the bottom of the screen.
- **What she wears on her head** (Claude-chan's ribbons and flower, the `headwear` layer) shows in every layout, as does her face, where makeup would be.

So a new outfit is a change mostly seen in portrait. Her makeup is seen in every layout. An accessory is seen in every layout only near her face (by her ear, glasses, a choker): in landscape her face fills the screen and what sits high on her head is off it (step 1).

### How her picture is made of layers

- see-through splits her picture into named layers; Xiaoman's set has 147 (`characters/xiaoman/layers/layers.json`), her top among them as `topwear`.
- The bake merges `rest`, `neck`, `topwear`, `neckwear` and `objects` into one still layer, `body`, behind her face (`bake_board.py`, `BODY`); her back hair and ears into `back`; `headwear` stays a layer of its own, drawn last. So her clothes are not a layer the board can swap today.
- Each layer is stored once per layout (landscape face, talking, portrait), each at its size and place on the panel, as runs of each row, without what is never seen.
- Her blush is already a second skin: `face_shy`, drawn over her calm skin at an opacity the board fades (`face_layers.c`, `items_of`; 300 ms, `animation.json`). Something laid over her skin at a chosen strength has a working pattern.

### Room

- **Flash**: the `face` partition is 4,980,736 bytes (`partitions.csv`). Xiaoman's pack is 4,471,432 (509 KB left); Claude-chan's 4,087,628 (893 KB left); DeepSeek-chan's 4,143,560 (837 KB left).
- **PSRAM**: the pack is copied into PSRAM when it fits with 768 KB kept for the rest (`FACE_PSRAM_LEFT`, ADR-011's fix), else drawn from flash. With Xiaoman's pack, the least PSRAM ever free on the unit was 53 KB (`/status`, `min_psram`). There is no room for a second copy of anything large.
- **What an outfit weighs**: DeepSeek-chan's `body` layer, her top with her neck and what is below it, is 77 + 74 + 146 KB over the three layouts (the last pack analysis, `analyse_pack.py`). An outfit is of that order: about 0.3 MB of flash each, to be measured on Xiaoman's own.
- **The firmware's slots**: two of 4 MB each (`ota_0`, `ota_1`); the firmware is 2.9 MB. Smaller slots would give the face partition about 2 MB more, with a new partition table, which only a USB flash writes.

### Not known yet

- Whether Qwen dresses her in a new outfit with her neck, shoulders and hair where they were, so the clothes meet her neck on the board without a seam.
- Whether see-through separates a new outfit as cleanly as her own top.
- How much lip colour shows: most of her mouths are a line, and only the open ones show lips.
- Whether eyeshadow laid over her skin stays right in every expression: her lower lids are fixed on her face (ADR-001), but her upper lids and brows move with her expression, and some states shut her eyes.

## What we do

### Clothes: a wardrobe in flash, the one she wears in PSRAM

- **Her clothes become a layer of their own**: the bake keeps `topwear` and `neckwear` apart from `body` as `outfit`, drawn over her neck. Her own top is her first outfit.
- **Each further outfit** is her calm picture dressed differently by Qwen, split by see-through, of which only the outfit layer is kept, at each layout's place and size.
- **Her accessories** (a hairpin, a ribbon, glasses, a hat) are made the same way and are worn over `headwear` or in its place. They are small and show in every layout.
- **The pack holds her whole wardrobe**, read from flash. **Only what she wears is in PSRAM**: a slot the size of her largest outfit, filled from flash when she changes. A change is rare, so it may take a moment, behind a short fade between the two; nothing else is drawn from flash.
- **How many** fit is what flash allows: today 1 or 2 more for Xiaoman, 2 or 3 for the others. More needs the partition change (decisions below).

### Makeup: colours the board lays on her face

- **Lips**: a colour laid over the lip pixels of every mouth she has. Which pixels are lips is found at the bake, once per mouth, and stored as a small mask; the board lays the chosen colour over it, keeping the shading under it.
- **Eyeshadow**: one soft layer over each eye (where it sits, made from a Qwen picture of her calm face made up), shown in the chosen colour at the chosen strength, under her lashes.
- **Blush**: her blush skin at a resting strength, under the strength her expressions give it.
- **Each from a short named list** ("none", "rose", "coral", "plum", ...), the same for the owner's pages and for an agent: a model picks a name more surely than a number, and every name on the list has been seen to look right on her.

Drawing each look of makeup into her picture with Qwen instead would mean every mouth and eye of hers drawn again per look, about twenty layers each time: too much flash, and too much for the owner to look over.

### Who changes it

- **She does, through her agent**: one tool, `dress`, with what she can wear listed in it (her outfits and accessories by name, the colours for her lips and eyeshadow, her blush). Her character says nothing about how often; that is hers.
- **The owner**, on her settings pages (on the device and in a browser, one line each in `settings.c`): her outfit, her accessory, her lips, her eyeshadow, her blush.
- **Any other agent**, over the network, as her own (ADR-008: one interface for any agent).
- **It is kept** across a restart (NVS), per character: each girl has her own wardrobe and keeps her own choice.
- **Each change is an event in her feed**: "you changed into your sailor uniform", "you put on coral lipstick", so she and any agent driving her know what she wears; a change she made herself is said as hers.
- **Whether to change is a thought, so it is her agent's** (ADR-008); the board only draws what is chosen. The board never changes her clothes by itself (not by the time of day, not by a sensor).

### Steps

One at a time, each checked before the next.

1. **The probe, on Xiaoman, nothing on the board.** Qwen makes candidates from her calm picture: three outfits, one accessory, and her calm face made up. The owner picks (as for every new picture of hers). see-through splits the picks; the bake stores them as layers. Measured: the bytes of each outfit, accessory and makeup layer per layout; whether each outfit meets her neck without a seam in every layout (`bake_board.py --preview`); how much lip colour shows across all her mouths, and whether the eyeshadow is right in every expression (`render.py`, `lifecycle.py`). Its outcome: how many outfits fit, and whether the partition change is needed.
2. **Her clothes as a layer, and her wardrobe on the board**: the bake's `outfit` and her picked outfits and accessory in her pack; the PSRAM slot; the change and its fade; `/status` says what she wears; changing by the remote control.
3. **Makeup on the board**: the lip masks and the colour laid on them, the eyeshadow, the resting blush; the lists of colours, picked by the owner from sheets of each.
4. **She changes it herself**: her `dress` tool, the settings rows, the network interface, the events, kept across a restart.
5. **The other girls**: Claude-chan's and DeepSeek-chan's wardrobes and makeup, made the same way from their own pictures.

## How the unit shows it works

- **Each outfit, accessory and look of makeup on the unit** in every layout, as its preview shows it (`check_board.py`): no seam at her neck, nothing of the old outfit left after a change.
- **A change**: from the remote control and from her own tool, the fade between, and the time it takes from asking to the new outfit drawn.
- **Nothing slower**: her composing under the fixed workload (`bench_board.py`) the same within its spread, with makeup on and off; her round trip (`rtt.py`) the same.
- **Memory**: the least PSRAM free (`min_psram`) after an hour of use with changes, not below today's; her pack read from PSRAM, not flash, after every change.
- **Kept**: what she wears the same after a restart, per character.
- **Her own choice**: she changes something by herself, unasked for the change, at least once over a day of normal use, and says why in her own words; and an external agent changes it over the network with her agent off.
- **The owner's eye**: each outfit and each colour on her, before it goes in her list.

## Decisions for the owner

1. **Makeup as colours from a short list, laid on by the board (recommended).** The other way, each look drawn by Qwen into her picture, looks richer but costs about twenty layers per look in flash and in the owner's review.
2. **Accessories in this ADR (recommended):** they are small, made the same way as outfits, and are the change seen in every layout, where an outfit is seen mostly in portrait.
3. **How many outfits per girl, and with them the partition.** Recommended: decide after step 1's measurement. If three or more per girl are wanted, shrink the firmware slots to give the face partition about 2 MB more, written once by USB; the cost is less room for the firmware to grow (today 2.9 MB in each 4 MB slot).
4. **Xiaoman first, through step 4, then the others (recommended):** one girl proves the whole path before three wardrobes are made.
