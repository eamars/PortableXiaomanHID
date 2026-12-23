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
| [ADR-014](ADR-014-screen-fade/README.md) | Her screen fades in and out, and never shows white | Built | |
| [ADR-015](ADR-015-tab5/README.md) | Her on the Tab5, a visual novel you type to | Open | Steps 4 to 7: her on the Tab5 |

## Parked

Ideas set aside, each with what brings it back. Pick one up as an ADR.

| Idea | From | Comes back when |
|---|---|---|
| Chinese line breaks: LVGL can start a line with a closing mark (。，！) | ADR-001 | The harness writes Chinese into the bubble on the unit (ADR-002's device stage) |
| Burn-in: shift her picture by a pixel or two (sleeping when nobody is around and dimming are ADR-012) | ADR-001 | Before the unit runs for hours at a time (step 3, on the turret) |
| A gentle idle sway or breathing, through the layout move (about 27 frames a second) | ADR-001 | After the harness runs on the unit, if she looks too still |
| Her bangs stored as runs: `front_hair` is stored whole, so whatever is composed inside its box (a blink, a mouth) reads its empty middle a pixel at a time. It needs the bake, `render.py` and the board together: a row of runs shifted by the bend | The review of 2026-12-14 | Composing has to get faster again, or the pack's format changes for another reason |
| Her words in the bubble as each step of her turn ends, not when the whole turn does: a turn that speaks and then calls a tool shows them one request sooner (1 to 2 s on the local engine). Open: what a later `stay_silent` does to words already shown, and how the bubble takes more words | The review of 2026-12-14 | Her words still feel late after the shorter wait for events (0.7 s) |
| On a cloud engine: the TLS session kept between requests (each one pays a whole handshake, 1.4 s of her CPU: ADR-011), a larger TCP send buffer than 11.5 KB (it caps how fast a long conversation is sent), and her quiet time against the cache's 5 minutes (a summing up after 10 quiet minutes reads the whole conversation uncached). None can be measured on the local engine | The review of 2026-12-14 | She runs on a cloud engine day to day |
| Her glides (gaze, irises, brows) ease by a share a tick, not by the time passed: when a tick is late they are slower on the unit than `animate.py` draws them | The review of 2026-12-14 | Her glides look slower on the unit than in a recording |
| A whole strip as one transfer to the panel (`LCD_QSPI_MAX_TRANSFER_SIZE` 16384, not 4091): the write measured 156 ns a pixel against 164. Not kept: what the panel itself shows was not looked at | The review of 2026-12-14 | Someone can watch the panel while it is tried; the same on the Open Weapon Mount Computer |
| Her voice and her hearing on the Tab5: its speaker and microphones | ADR-015 | ADR-015 is built |
| A change of settings on the Tab5, as a real galgame has: she is in another place as the talk goes on | ADR-015 (the owner) | ADR-015 is built |
| Her sight on the Tab5: its camera (M5Stack's demo reports it failing at start with ESP-IDF 6 on chips below revision 3.0: try that first) | ADR-015 | ADR-015 is built |
