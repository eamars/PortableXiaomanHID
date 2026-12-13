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
| [ADR-006](ADR-006-expression-transitions/README.md) | Her face moves from one expression to the next | Built | |
| [ADR-007](ADR-007-face-pipeline/README.md) | Her face, from her pictures to the board, in stages | Closed | |
| [ADR-008](ADR-008-more-emotions/README.md) | More emotions for every girl; every event something she feels; one interface for any agent | Built | |
| [ADR-009](ADR-009-setup-and-settings/README.md) | Setting up a new unit, and her settings on the device | Built | |
| [ADR-010](ADR-010-planes-tasks-questions/README.md) | Her face and the pages over it as two planes; one owner of the screen; tasks by how soon they must answer; questions she can ask | Built | |
| [ADR-011](ADR-011-engine-anywhere/README.md) | Her engine anywhere, and the settings a user is missing | Built | |
| [ADR-012](ADR-012-standby/README.md) | Her screen dark while nobody is with her, and how fast she answers in every state | Built | |
| [ADR-013](ADR-013-wardrobe/README.md) | Her clothes and her makeup, changed by her | Built | |
| [ADR-014](ADR-014-screen-fade/README.md) | Her screen fades in and out, and never shows white | Draft | All of it |

## Parked

Ideas set aside, each with what brings it back. Pick one up as an ADR.

| Idea | From | Comes back when |
|---|---|---|
| Chinese line breaks: LVGL can start a line with a closing mark (。，！) | ADR-001 | The harness writes Chinese into the bubble on the unit (ADR-002's device stage) |
| Burn-in: shift her picture by a pixel or two (sleeping when nobody is around and dimming are ADR-012) | ADR-001 | Before the unit runs for hours at a time (step 3, on the turret) |
| A gentle idle sway or breathing, through the layout move (about 27 frames a second) | ADR-001 | After the harness runs on the unit, if she looks too still |
| The sprite engine (`face_part.c`) and the version 2 pack go: every girl now has a layer set (ADR-007) | ADR-001 | When the firmware is next trimmed, or a change to the face engine would have to keep both |
