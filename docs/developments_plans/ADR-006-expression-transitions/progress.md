# ADR-006 progress

## 2026-12-11: the seeds first

- Most of what looked sharp was in the seeds: asked to look up or down, Qwen had tilted her head, so thinking (both characters) and Claude-chan's sad had their eyes above or below her calm face. Those seeds were made again; `make_layers.py` names a state whose eyes moved (`eyes_moved`).
- DeepSeek-chan's thinking was made again a second time with the raised brow and the upward look back, the owner picking among four candidates the one whose eyes move least (seed 20261231). Claude-chan keeps hers: of ten candidates, hers changes the least of her eye area at the cut (9% against 13 to 14%).

## 2026-12-11: the irises' glide (step 1, irises only)

- `face_layers_iris()` gives where a seed's iris sits on the screen (its middle across, its bottom); the state carries a px offset per iris.
- `face_view.c`: when her expression changes an eye's seed, the offset is set so the new iris shows where the old one was, and eases to nothing each tick by `LOOK_EASE` (as her gaze, about 200 ms). From or to a closed eye, nothing glides.
- On the unit (firmware 3d73dbecd8cedca7), DeepSeek-chan recorded at 50 frames a second from calm to thinking: her irises start where calm's were and settle up and aside within about 150 ms. Composing while she changes expression: 3.5 to 8 ms a frame on average; the longest, 27 to 29 ms, are whole-screen composes as before.
- A simulated side-by-side of the rest of the first plan slid whole eyes between expressions; the owner pointed out that her eyes do not move on her face. The plan was rewritten around her face's physics (Live2D's rig, a real blink), and waits for the owner's approval.

## 2026-12-11: step 1, her eyes fixed on her face (drafted, not applied)

- `make_layers.py` (`anchor_eyes`) moves each state's eye (white, iris, lashes) so its lower lid sits on calm's, measured over the middle 40% of the eye, and the brow on that side by as much. Open eyes are measured by the eye white's lower edge; closed eyes by the lashes' lower edge against calm's lower lid (her eye white, or her lower lashes where drawn below it). Happy, laugh (eye smiles) and dizzy (a drawn sign) are left as drawn. `--draft` writes the set to `logs/layers/<name>/draft`.
- A first try measured closed eyes against calm's lashes: DeepSeek-chan's calm lashes have only part of a lower lash line, so it took her upper lashes for the lid and moved her closed eyes 16 px. Fixed as above.
- Moved, on the portrait screen: DeepSeek-chan's sad 2 to 3 px up, her thinking right eye 2 px down, the rest 1 px or less. Claude-chan's left eye 2 to 4 px up in closed, sleepy, pout, shy, surprised and thinking; her right eye 1 to 3 px.
- The draft differs from the set only in those layers' places: no pixel changed. Sheets and cut animations, before and after: `logs/anchor_<name>.png`, `.gif`.
- The owner picked the anchored eyes for both ("Yes, apply both"). Both layer sets written (only `layers.json` changed) and baked (DeepSeek-chan 2.60 MB, Claude-chan 4.81 MB, as before). DeepSeek-chan's face is on the unit: recorded through calm, thinking, sad, surprised and shy, her lower lids stay on the same rows.
- Next: step 2, her blink.

## 2026-12-11: step 2, her blink

- `face_layers`: the state's `dip` (0 to 1) turns each iris down by 5% of its eye white's width and toward her nose by 2%; `face_view.c` eases it to 1 while a blink is under way (`DIP_EASE`, about as fast as her lids close) and back with `LOOK_EASE` as they open.
- On the unit (firmware c3405f69291114c4), DeepSeek-chan in portrait: her irises sit about 1 px lower under her half-shut lids, and stay 1 px low for 80 ms after her eyes open, then rise. At this size the dip is one pixel; in landscape it is about 1.6 times larger. Her lower lids stay where they are through the blink (her drawings, placed by step 1).
- The owner had the dip doubled (10% of the eye white's width down, 4% in). On the unit (firmware 89b8b259c77950a4): her irises sit 2 px lower under her half-shut lids, and after her eyes open they rise back in two steps over about 140 ms, matching the frame before the blink exactly by 300 ms.
- The owner saw her irises still moving after her eyes had opened: the dip was eased back only once the blink had ended, so it crept up inside an open eye for about 140 ms. A real eye is back before the lid is fully open. The dip now follows her lids: full under the half-shut and shut ones, none the frame they open. On the unit (firmware f42e43c8b6b2e4a1) her eyes match the frame before the blink from the first open frame.

## 2026-12-11: step 3, what moves between expressions

- The owner set out the pipeline after this ADR (seeds, dissection, animation, an optimizing stage kept apart from the design and checked against it, a finite set compiled on the computer); it is step 5 of the plan.
- Built: each brow glides from where the old one was (by its middle; `face_layers_centre`); an eye that opens or shuts with her expression shows her half-shut lids for 50 ms (a wink too); her blush fades over 300 ms (layers carry an opacity; the composer blends by it). Her mouth cuts: its boxes do not follow her lips (8 to 21 px). Her brows leading by a frame was dropped: gliding, they already move after her eyes have cut.
- On the unit (firmware ca368d7f8e9abd10), DeepSeek-chan through surprised, happy, pout and shy, recorded before and after with the same script: her brows move over about 120 ms instead of one frame; to happy her eyes pass through half-shut lids; her blush fades in. Composing: 6 to 9.5 ms a frame on average, the longest 29 ms (whole-screen composes, as before).

## 2026-12-11: step 4, her head with her expressions

- Each expression's head pose is in `make_layers.py` (`turn`), written into `layers.json` and the pack's expression lines (two more numbers; a board without them reads the first seven as before), and `face_view.c` turns her head to it when she is not glancing.
- The first recording showed DeepSeek-chan's face hardly moving (0 to 1 px): a full turn was 16 layer px for every character, and her layers are drawn at more than twice Claude-chan's resolution, so on screen her turn was 2.9% of her face's width against Claude-chan's 4.7%, and her glances had moved her head as little. A full turn is now 4.6% of her face's width (`TURN_SHARE`): Claude-chan's stays 16 px; DeepSeek-chan's is 25 (her pack 2.64 MB, her fit unchanged).
- On the unit (firmware 47224d8fded61b90), recorded before and after with the same script: her nose moves 2 to 3 px with the pose and her face's outline about 1 px, up and right while she thinks, down when sad, down and left when shy. Composing: 6 to 9 ms a frame on average, the longest 29 ms.
- The tilt is left out, on ADR-001's measurement of bending her picture on this board (README, step 4); drawn tilts belong to step 5.

## 2026-12-11: step 5, the pipeline after this ADR

- `tools/face_bake/analyse_pack.py` reads a character's pack as the board loads it and measures, per layout: where its bytes go, the layers no reachable state draws, the pixels always hidden under the layers over them (with a margin for a full turn), how much of each state's parts repeats her calm ones, and the pixels a whole frame visits. Both packs analysed (`logs/pack_<name>.json`): a third of every layer's box is empty, about an eighth of what is drawn is never seen, states share 3 to 5% of their pixels, the landscape face layout is 45% of each pack, a whole frame visits 1.7 to 3.3 times the panel's pixels.
- From it, [ADR-007](../ADR-007-face-pipeline/README.md), the pipeline in stages, is drafted for the owner.
- ADR-006 is Built: steps 1 to 4 were each seen by the owner on the unit.
