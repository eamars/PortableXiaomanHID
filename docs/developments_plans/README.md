# Development plans

This folder holds the firmware's architecture decision records (ADRs): what was decided, why, and plans not yet built. It is not the authority for current behaviour; that lives in the source and `sdkconfig.defaults*`.

Status: **Draft**, being discussed, not approved. **Decided**, approved and not built. **Open**, partly built, with the part under "Left" still to do. **Built**, built, flashed and verified on the device, nothing left. **Stopped**, tried or measured and given up, with the reason in its README.

How an ADR is written: in plain words. What we want, the owner's direction, what we know (measured facts, checked in the code), what we will do and why, and how the device shows it works; `progress.md` records what was built and measured. Work on an ADR starts when the owner approves it, and one ADR is open at a time. An ADR is closed (Built, in its README, its progress and this index) in its own branch before its PR is opened.

| ADR | Title | Status | Left |
|---|---|---|---|
| [ADR-001](ADR-001-xiaoman-face/README.md) | Xiaoman's face: the look, and how the board draws it | Built | |
| [ADR-002](ADR-002-agent-harness/README.md) | An agent harness in C: Claude-chan, first on the computer | Built | |
| [ADR-003](ADR-003-harness-on-the-unit/README.md) | The harness on the unit, driving her face | Built | |
| [ADR-004](ADR-004-her-body/README.md) | Her body and her moods: motion, knocks, sleep, and feelings that fade | Built | |
| [ADR-005](ADR-005-body-events/README.md) | What happens to her body reaches her as it happens | Built | |
| [ADR-006](ADR-006-expression-transitions/README.md) | Her face moves from one expression to the next | Open | Her eyes fixed on her face in the pipeline; her blink with the irises dipping; brows, mouth, lids and blush moving between expressions; her head moving a little with them |

## Parked

Ideas set aside, each with what brings it back. Pick one up as an ADR.

| Idea | From | Comes back when |
|---|---|---|
| Chinese line breaks: LVGL can start a line with a closing mark (。，！) | ADR-001 | The harness writes Chinese into the bubble on the unit (ADR-002's device stage) |
| Burn-in: sleep when nobody is around, dim when idle, shift her picture by a pixel or two | ADR-001 | Before the unit runs for hours at a time (step 3, on the turret) |
| A gentle idle sway or breathing, through the layout move (about 27 frames a second) | ADR-001 | After the harness runs on the unit, if she looks too still |
| Her pack nearly fills the `face` partition (4.57 of 4.875 MB): the shy face is a second whole skin, where a tint would do | ADR-001 | Before her layer set gains a state that does not fit |
| A head turn composes at 13 to 15 frames a second: compose into LVGL's draw buffer, skip covered pixels, or read the layers from PSRAM | ADR-001 | If her turns look stepped on the unit |
| Layer sets for Xiaoman and DeepSeek-chan (make_seeds.py, make_layers.py); then the sprite engine (`face_part.c`) and the version 2 pack go | ADR-001 | When either of them is wanted on the board again |
