# ADR-004: Her body and her moods: motion, knocks, sleep, and feelings that fade

**Status: Built** (2026-12-11): the owner moved and handled the unit, and closed it with "I think she is good" (progress.md). Approved by the owner on 2026-12-10, with her moods modelled on Xiaoman's in the Asuna project. Follows [ADR-001](../ADR-001-xiaoman-face/README.md), her face drawn from layers, and [ADR-003](../ADR-003-harness-on-the-unit/README.md), the harness driving it.

## What we want

Her face behaves as if the device were her body:
- her hair and face follow its motion;
- she feels a knock, a shake, being picked up;
- she sleeps when laid face down;
- her screen turns the way the device is held.

And her face moves as a person's does: a brief emotion fades back to her mood, which lasts.

## The owner's direction

- The IMU ideas 1 to 4 (2026-12-10, "1-4 seems feasible"):
  1. Her hair and face follow real motion.
  2. She feels knocks, shakes and pickups: her face reacts, and she hears of them in her next message.
  3. She sleeps face down.
  4. Her screen turns with gravity.
- "Also I see her emotion stays, instead fading back to her mood?" (2026-12-10).
- "You could implement the mood system similar to what Xiaoman does from Asuna project." (2026-12-10)
- "when she smile, she never blink ... the state diagram needed to be designed so she will never stuck in a emotion that realistically not possible." (2026-12-11)
- "can you add a tool for her to read hardware data, including IMU and PMIC?" (2026-12-11)

## What we know (2026-12-10)

- **The IMU is a BNO085** on the second I2C bus: SDA GPIO 7, SCL GPIO 6, interrupt 5, reset 8, boot 1 (`main/board/board_cfg.h`). This firmware does not start that bus yet.
- **The Open Weapon Mount Computer drives it on the same board**, with its `bno08x` component.
  - The component wraps the chip's rotation vectors (one with the angular rate, up to 1000 reports a second), the acceleration without gravity, and the stability classifier.
  - The chip also has its own tap, shake and pickup detectors and a gravity report (SH-2 sensors 0x10, 0x19, 0x1B, 0x06). They are in the component's SH-2 library but not wrapped.
- **The sensor's axes on this board** (the OWMC's `sensor_frame.c`): gravity along +Y with the screen upright at rotation 0; Z along the screen's normal.
- **Her face** (ADR-001):
  - Each layer has a depth, and a turn moves each by its depth.
  - Composing the whole face costs 30 to 50 ms, and LVGL's redraw 16 to 31 ms.
  - Her pack is 4.57 MB of the 4.875 MB `face` partition.
- **The screen's brightness** can be set (`set_display_brightness`, `main/board/bsp.c`).
- **Her expressions today:**
  - Her face tool sets one expression, which stays until she sets another and survives a restart (`state.json`).
  - A touch's reaction lasts 1.6 s, then her expression returns.
  - Touches reach her in her next device note.
- **Xiaoman's moods in the Asuna project** (`asuna_cognition_core_v2`, its ADR-086, `src/asuna/affect.py`, her `persona-model.json`):
  - She records a feeling herself, with her `feel` tool: its kind, how strong (slight, clear or strong: 8, 20, 40), its cause. Each kind brings an arousal word and a half-life: joy 6 h, curiosity 4 h, satisfaction 8 h, calm 12 h, unease 12 h, sadness 12 h, irritation 6 h.
  - Her mood is never stored: it is the sum of her feelings, each decayed by its half-life (arousal by 2 h), clamped to -100..100 and 0..100.
  - The sum falls into a band: excited, happy, fine, agitated, low, a bit down, calm. "Fine" and "calm" are quiet.
  - Each turn she reads her mood as one paragraph: the band, up to two causes with their age, and the pull of the strongest kind ("you would rather share now"), never as a rule. At a quiet band she reads nothing: there, even a neutral paragraph changed what she did.
  - The program never judges what she feels; only she records it.
  - Feelings about a person live with that person, apart from the mood: summed in, they had pinned her mood high for two weeks.
- **On the turret,** the IMU also feels the turret's own moves. Telling those from a knock needs the turret's commands, which come with step 3 of the plan.

## What we do

1. **The IMU, as a service** (`services/body.c`):
   - The `bno08x` component comes over from the OWMC firmware into `components/`, and the second I2C bus starts.
   - Reports: the angular rate and the acceleration without gravity (about 100 a second, for motion), gravity (10 a second), and the chip's own tap, shake and pickup detectors and stability classifier. The component gains wrappers for the three detectors.
   - The chip's detectors judge the events; we write no thresholds of our own where it has one.
   - The component gains one call to start any SH-2 sensor and one to take its newest report, rather than a wrapper per detector.
   - A detector reports all the time; an event is its flags going up from one report to the next.
2. **Her bangs follow motion:**
   - Her head is one piece with her body (the device) and does not move. Her bangs hang from her scalp: a spring pushed by the acceleration across the screen and by gravity swings their ends.
   - Each row of the front hair moves by a share of the swing: none at its top, growing as a hanging strand bends, all of it from her eyes down, by a part of a pixel where it falls between two. The flower and bow stay on her head.
   - The face is composed only while something moves, as with the turn.
3. **Body events:**
   - **Her face reacts at once:** a knock (the chip's tap) makes her surprised; a shake makes her dizzy (a new seed, from Qwen and see-through as the others); being picked up makes her surprised, then happy.
   - **She hears of them** in her next device note, counted as touches are ("since your last message: knocked twice, picked up once").
4. **Asleep face down:**
   - Laid face down (gravity along the screen's normal, still), her screen goes dark and her face sleepy.
   - Lifted, it lights again and she blinks awake.
   - Her next note says how long she slept.
5. **The screen turns with gravity:**
   - Portrait or landscape follows the device once it has been held more than 60 degrees from the current way for about a second. That leaves a turret's tilt alone.
   - The remote control's `/rotate?deg=` fixes a rotation; `/rotate?auto=1` gives it back to gravity.
6. **Her moods, as Xiaoman's:**
   - **The `feel` tool,** in the harness core: she records a feeling, with its kind (joy, curiosity, satisfaction, calm, unease, sadness, irritation), how strong, and why.
     - It goes into `feelings.jsonl` in her data folder, which a compaction does not touch.
     - The receipt says what her mood is now.
     - A feeling too old to count, past ten half-lives, is dropped when the next is written.
     - Feelings about a person are not taken: she has one.
   - **Her mood** is computed when needed, as Xiaoman's, with the same bands and numbers.
     - When it is not quiet, her device note carries it each turn: the band, up to two causes with their age, and the pull of the strongest kind.
     - That note comes at the end of the conversation, so her cache holds.
   - **Her face rests on her mood:** excited or happy, her happy face; fine or calm, her neutral one; a bit down or low, sad; agitated, pout.
     - Her face tool's expression becomes an emotion. It shows while she speaks and about 20 s after her words leave the bubble, then fades back to her mood's face.
     - Touch and body reactions fade back to it too.
     - As her feelings decay over hours, her resting face drifts back with them.
   - **The program never records a feeling for her:** a pat makes her face react, and whether it moves her mood is hers to say with `feel`.
   - **The tool list changes once** (the new tool, and the face tool's wording), so her cache restarts once.

7. **Faces she can hold, and moments:**
   - A closed-eye smile, a laugh, a wink, a surprise and a dizzy wince are moments. Each shows for a second or two, then settles: the first three into an open-eyed smile (a new seed), the others back to the face before.
   - What her face rests on, an emotion or her mood, is always a face she can hold. A happy or excited mood rests on the open-eyed smile, which blinks.
   - The face engine enforces this, so no caller can leave her in a face nobody holds.
8. **Her hardware, as a tool:** her `device` tool's `op: sensors` reads how the device is held and what has happened to it (the IMU), and its power (the AXP2101: battery, charging, USB, the system supply). The PMIC is read only: start-up turns on its voltage measurements and writes nothing else.

**The pack's room:** the dizzy seed adds layers to a pack that nearly fills its partition. If it does not fit, the shy face's second skin becomes a tint first (ADR-001's limits).

## How the unit shows it works

- **Motion:** turn the unit by hand. Her hair swings and her face lags, then settles: a recording, and the composing numbers while it moves.
- **Body events:** knock on the case, shake it, pick it up. Her face reacts each time, and her next answer knows what happened.
- **Sleep:** lay it face down and the screen is dark within about a second; lift it and she wakes.
- **Turning:** turn the unit to portrait and the screen follows within about a second. A tilt under 60 degrees leaves it.
- **Moods:**
  - Told something sad, she records a feeling; her face rests on sad after her words fade, and her next note shows her mood with its cause.
  - Hours later her face is back to neutral by itself.
  - Her feelings survive a restart.
