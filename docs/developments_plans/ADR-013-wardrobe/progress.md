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
