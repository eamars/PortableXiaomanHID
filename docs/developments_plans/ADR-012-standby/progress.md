# ADR-012 progress

## Step 1: her round trip, measured (2026-12-13)

**Built:** the unit times each turn of hers (`main/tools/rtt.c`, `GET /rtt`): when what started it happened (an event's time in the feed, a chat message's arrival), when her turn began, her engine's first token, and for each thing she shows (the thinking face, her own face, her words in the bubble) when she asked for it, when the screen's task applied it, and the first refresh after that which drew anything. `tools/remote/rtt.py run` drives events (`/touch` for a tap, a stroke and a hold; `/event` for a knock and a pick-up; the chat page), waits for each turn to end and 15 s more, and tabulates; `rtt.py table` compares runs.

**Baseline, today's firmware** (screen lit; Claude-chan on the local engine; `logs/rtt_baseline.jsonl`, `logs/rtt_baseline_overlap.jsonl`), ms from the event, median / max over 5 of each:

| Kind | Turn begins | First token | Thinking face drawn | Her own face drawn | Words drawn | Turn ends |
|---|---|---|---|---|---|---|
| tap | 2999 / 2999 | 3597 / 3702 | 3641 / 3728 | 6331 / 6936 | 5181 (once) | 6950 / 7846 |
| stroke | 3000 / 3000 | 3663 / 3709 | 3690 / 3741 | 6019 / 7161 | 8120 (once) | 6691 / 8046 |
| hold | 2999 / 3000 | 3735 / 3777 | 3773 / 3813 | 6596 / 7033 | 7369 / 7636 | 7014 / 7700 |
| knock | 3000 / 3001 | 3735 / 3783 | 3768 / 3841 | 6067 / 6220 | 6994 / 7307 | 6926 / 7224 |
| pick-up | 3000 / 3000 | 3694 / 3824 | 3731 / 6142 | 6124 / 6406 | 6951 / 7332 | 7013 / 7259 |
| chat message | 1 / 1 | 684 / 847 | 715 / 1237 | none | 1237 / 1365 | 1161 / 1293 |
| a tap while her answer to the one before is on its way (5 s after it) | 4873 / 14973 | 5433 / 17117 | 5445 / 17144 | 8993 / 31140 | 36001 (once) | 7427 / 35933 |

What it says:

- **Her first visible response to an event comes at 3.6–3.8 s, and 3.0 s of it is her service gathering events** (`EVENT_GATHER_MS`) before her turn begins. Her engine's first token takes 0.68 s from there (at most 0.82 s), and the thinking face is on the panel 25–40 ms after that. A chat message has no gathering: her thinking face shows at 0.72 s.
- **Her own face comes 2.4 s after the first token** (median): her engine thinks, then calls her face tool. She showed one in 20 of the 25 event turns, and words in 11.
- **Her words reach the bubble only when her whole turn ends** (`her.c`, `turn`), after any tool calls and their second request: at about 7 s for an event.
- **The board's own part is small:** from her asking to the screen's task applying it, 21–42 ms (median); from applied to drawn, 10–35 ms (median). The bubble is the slowest (42 + 35 ms), as it is laid out.
- **An event during her answer waits for that answer to end**, which can be long: once her first turn took 17 s (a memory write and her words), and the second event's first response came at 17.1 s.
- **Found on the way:** in 3 of 30 turns the thinking face was applied but nothing was drawn until her own face came, 2.0–2.4 s later: the thinking face did not show. All three followed a turn that ended on a strong face (surprised, dizzy). Not looked into yet.

Not measured yet: the screen dark (face down) is done by hand, and the transitions come with steps 2 and 3; each step is measured against this table.

## Step 2: dark, face down (2026-12-13)

**Built:** `main/ui/views/standby.c` owns the screen's state, changed only on the screen's task. Dark: nothing may mark the screen to be drawn (`lv_display_enable_invalidation`), display off, then the panel's sleep-in (`display_dark`, `lvgl_display.c`); her face's clock stops (`face_view_set_dark`). Lit: sleep-out (60 ms), display on at her brightness, the whole screen drawn again. Her body asks for it (`standby_face_down`) where it used to dim the panel to 0; its sleep words moved to standby: "you were laid face down, and your screen went dark" is a quiet event (in the feed, starting no turn: `events_add_quiet`), "you were lifted again, and your screen lit" starts her turn. `/status` gives the screen's state; `GET /standby` each change with its timing; `POST /standby?face_down=1|0` stands in for her body, to test without hands.

**Found on the way:** pausing LVGL's refresh timer does not hold: LVGL 9 resumes it whenever anything is marked to be drawn, and with her agent on, frames went on being sent to the sleeping panel. Disabling invalidation is what holds.

**On the unit:**

- Dark: no refresh in 82 s across six turns of hers (`/stats`); both cores 94.8% idle (5.2% busy: the sensor's driver at its full rate, 3.2%).
- Lighting: the panel on 59–60 ms after the cause, the first frame 81–88 ms, in each of 17 wakes; 20 dark/light cycles in a row, some 50 ms apart, without a stall or a restart.
- The picture after a wake drawn whole, with what she said while she was being lifted.
- Her round trip while dark, against the lit baseline (median / max, `logs/rtt_step2_dark.jsonl`): a knock's turn begins at 3000 / 5417 ms, first token 3629 / 6207; a chat message's first token 724 / 737. Nothing is drawn while dark (no frames), as it should be.

## Step 3: dark when nobody is with her (2026-12-13)

**Built:** standby has three states (Awake, Dimming, Dark) and a tick on the screen's task every 200 ms.
- **Someone with her** (`standby_activity`): a touch (pressed and released), the power button (pressed or held: its short press is now reported by the power chip too), and each of her body's events (`body.c`, the one funnel her events go through).
- **Something to show** (`standby_show`): the remote control's show commands (`/say`, `/express`, `/look`, `/demo`, `/rotate`, `/nudge`, `/touch`, `/clock`, `/press`, `/ui`, `/ota`, `/face`); her words, unless her turn came from the chat page; the Screen page's brightness and turn changed.
- **Holds**, polled each tick: her words or her demo on the screen, a question open, the menu or her settings open, an upload coming in. Each lights the screen from Dark and starts the time again when it ends.
- **"Screen off after"** on the Screen page (Never, 1, 2, 5, 10, 30 minutes, 1 hour; default 5 minutes; kept in NVS under `screen`). Resetting the settings puts it back to 5 minutes.
- Going dark from nobody is a quiet event ("your screen went dark: nobody has been with you for 1 minute"); lighting from dark is a quiet one too ("your screen lit: someone touched it"), beside the touch or pick-up that lit it, which starts her turn.
- With her turn from the chat page and the screen dark, her words go to the chat page only; the bubble keeps what it showed.
- `/status` gives the setting, the seconds left before dark and the last activity; `GET /standby` records Dimming too.

**Found on the way:** her round trip from dark was timed from the quiet "your screen went dark" event, the first in the batch her turn read, so a tap after a minute dark looked 69 s late. Her turn is now timed from the first event that started it (`events_told_at_us`); the step 3 runs below are measured that way (step 4's table).

**On the unit,** "Screen off after" at 1 minute, her agent on:

- **Dims at 50 s, dark at 60 s** from the last activity; Dimming to Dark 9.8–10.1 s in each of 20 (the time is counted in whole seconds on a 200 ms tick).
- **Lights:** a touch (16 times), her speaking after an event (6), a question (`/ask`) from dark, the menu (`/ui`), words put in the bubble (`/say`). From the cause: the panel lit 59–102 ms, the first frame 81–124 ms (22 wakes; the slow ones are a touch arriving while the screen's task was busy). The button, a pick-up and lifting her from face down need hands: the owner's check.
- **Never dark during use:** a question open kept the screen on 74 s, past the minute, and it went dark 60 s after the question ended; the menu open 70 s kept it on.
- **A chat message while dark** is answered on the chat page and does not light the screen (6 times).
- **No wake without a cause:** dark 24 minutes on the desk (the heat run below), no change until the setting was changed.
- **Nothing else affected:** `/status` answers in 65 ms median, 95 ms at most, lit, and 65 / 74 ms dark (20 each). A firmware upload started while dark lit the screen ("a firmware upload began") and passed its trial.

## Step 4: 80 MHz when dark and idle (2026-12-13)

**Built:** ESP-IDF's power management on (`CONFIG_PM_ENABLE`, no light sleep), 240 MHz at most and 80 MHz at least. `main/services/speed.c` holds full speed for three reasons, each with its own lock: the screen not dark (standby), her agent in a turn or summing up (`her.c`, where it marks itself busy), and a web request being answered (every handler of the remote control runs through one wrapper). With none held, the processor may slow. `POST /speed?slow=0` keeps it at full speed until the next restart, to compare on the same firmware; `GET /pm` shows ESP-IDF's locks and the time at each speed; `/status` gives which reasons hold.

**Found on the way:**
- Holding a lock for each open web connection kept it at full speed forever: a browser or a client keeps its connection open long after its last request. The hold is per request now.
- ESP-IDF also holds full speed whenever a core is not idle (its own locks per core), so 80 MHz is the speed between pieces of work: in a quiet dark minute, about half the time (52 s of 111 s).

**Her round trip, slowed and not** (`logs/rtt_s4_*.jsonl`, 3 each, median / max, ms from the event; the same firmware, `/speed?slow=0` for the full-speed runs):

| When | | begin | first token | first shown | turn ended |
|---|---|---|---|---|---|
| a tap, lit | slow allowed | 2999 / 2999 | 3578 / 4424 | 4461 / 5642 | 6315 / 8883 |
| | full speed | 2999 / 2999 | 3641 / 3691 | 3669 / 3707 | 5750 / 6211 |
| a tap while dimming | slow allowed | 2999 / 3000 | 3653 / 3709 | 3681 / 3736 | 6941 / 7672 |
| | full speed | 2999 / 3000 | 3722 / 3745 | 3747 / 3779 | 6203 / 6391 |
| a tap the moment it goes dark | slow allowed | 3000 / 3000 | 3758 / 3917 | 3790 / 3942 | 6503 / 6721 |
| | full speed | 2999 / 3000 | 3747 / 3786 | 3786 / 3819 | 6358 / 6458 |
| a tap while dark | slow allowed | 3000 / 3000 | 3661 / 3770 | 3692 / 3807 | 5893 / 6031 |
| | full speed | 3000 / 3000 | 3786 / 3788 | 3813 / 3815 | 6918 / 7054 |
| two taps 50 ms apart while dark | slow allowed | 2999 / 2999 | 3687 / 3721 | 3713 / 3747 | 6375 / 7025 |
| | full speed | 3000 / 3000 | 3734 / 3753 | 3766 / 3781 | 5921 / 6558 |
| an event told while dark (`/event`) | slow allowed | 3001 / 3001 | 3634 / 3784 | 11721 (once) | 5330 / 11587 |
| | full speed | 3000 / 3001 | 3734 / 3793 | 5310 / 5786 | 5175 / 5643 |
| a chat message while dark | slow allowed | 0 / 1 | 577 / 666 | not shown | 1981 / 2386 |
| | full speed | 0 / 1 | 652 / 1049 | not shown | 2434 / 2913 |

What it says:

- **The processor's speed costs nothing measurable.** With the screen lit, both rows run at 240 MHz (the screen holds it), so their difference, up to 0.8 s in the first frame, is her engine's own spread. Dark, where the slow speed applies, the slowed rows are no later than the full-speed ones.
- **Each transition answers as the lit screen does:** her thinking face 3.7–3.8 s after a tap, whether the tap came while dimming, at the moment of going dark, while dark, or as a second tap while the screen was still lighting from the first (one turn for both).
- **The wake itself is inside that:** the panel lit 59–92 ms after the touch, its first frame 81–116 ms (11 wakes), while her turn begins 3 s after the touch in any case.
- **An event told by another agent (`/event`) does not light the screen** (it is not someone with her); her answer does, when she speaks: so its first frame is her words, after her whole turn. A real knock comes through her body and lights it at once; that needs hands (the owner's check).
- **The thinking face not drawn** (step 1's finding) did not happen in any of 66 turns here.

**Heat:** the board's temperature (the power chip's), the unit on its stand, 12 minutes each, read every 30 s (`logs/heat_s4.jsonl`): dark and slowed, falling from 40.6 to settle at 39.0 °C; dark at full speed, 39.2 °C; lit, 39.3 rising to 39.8 °C and still rising. So the slower processor is worth about 0.2 °C there, the panel lit at least 0.6 °C. The power chip is not on the panel: the panel's own heat, which is the point of the ADR, is not measured by this.

**Kept:** no cost found, and a small gain.

## Closed (2026-12-13)

Built as planned, in four steps. For the owner's hands and eyes:

- the power button, a pick-up, a knock and lifting her from face down each light the screen from dark;
- the dimming and the picture after a wake;
- whether 5 minutes is the right default in daily use, and whether the screen goes dark at the right moments.

## After closing: the screen stopped drawing after a wake (2026-12-13)

**Seen by the owner:** after a pick-up lit the screen, nothing was drawn. The record showed the wake with no first frame, one more frame handed to the panel than finished, the flush task and LVGL's task both idle, and the SPI bus free.

**Cause:** two tasks sent to the panel's one SPI device: the flush task (each frame's strips) and the screen's task (brightness, display on and off, sleep in and out). ESP-IDF's SPI driver does not share one device between tasks: when the second asks for the bus while the first holds it, it waits for a hand-over that never comes. Going dark sent the sleep commands while a frame was still going out, the flush task was left waiting for good, and LVGL waited on that frame at the next wake. The fault was there before this ADR (brightness changes came from the screen's task), but going dark, lighting and dimming made it frequent.

**Fix:** one lock for the panel's link (`bsp.c`), taken for each transfer by whichever task makes it: the commands, and each strip of a frame.

**On the unit:** her face moving (demo), the brightness changed, laid face down and lifted, 0.15 to 0.9 s apart, each cycle checked for its first frame: the firmware before hung at cycle 21; with the lock, all 300 cycles drew.

## After closing: a touch on a dark screen only lights it (2026-12-14)

**The owner's direction:** while the screen is dark, the first touch triggers nothing; the button and the sensor's wakes stay as they are. Taken from the Open Weapon Mount Computer (`low_power_mode_swallow_wake_press`, its ADR-005 B3).

**Built:** `standby_waking_touch` (`standby.c`): a press that starts while the screen is dark (its fade to dark included) lights it, and until it lifts LVGL sees the finger lifted. It sits on every timed input through the board's gate (`display_input_gate`, `lvgl_display.c`): the touch screen and the remote control's finger (`/press`); `/touch` passes it whole. `/touch` and `/press` no longer light the screen before the touch. Laid face down, the screen stays dark, so every touch there reaches nothing. `rtt.py` refuses single touches with `--when dark|edge`: they start no turn.

**On the unit** ("Screen off after" 1 minute for the test, then 5 again), from dark, a touch at her cheek, then a second:

| Through | First touch | Second touch |
|---|---|---|
| `/touch` | screen lit; feed: "your screen lit: someone touched it" | "someone tapped your right cheek", her turn |
| `/press` (LVGL's touch input) | the same | the same |

Laid face down, a touch added nothing to her feed; lifted, "you were lifted again, and your screen lit" started her turn. Three turns in all, none from a waking touch (`/rtt`).

**By the owner's hand** (2026-12-14): a finger on the dark screen lit it with no event; the next touch worked as usual.
