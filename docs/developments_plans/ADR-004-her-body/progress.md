# ADR-004 progress

## Her moods (2026-12-11)

Built after Xiaoman's in the Asuna project: the `feel` tool and `harness/core/mood.c` (her feelings in `feelings.jsonl`, her mood summed from them with Xiaoman's half-lives and bands), the mood paragraph in her device note, and her face resting on her mood (`face_view_mood`, `face_view_settle`; an emotion lasts 20 s, or while she speaks and 20 s after).

On the unit (firmware f1089c9fe55d5364, the local engine):

- Told the cat Mochi needed surgery, she showed sad while she spoke and recorded no feeling. Her face went back to neutral about 20 s after her words left the bubble.
- Told the surgery went well, she recorded it herself: joy, strong, "Vet called: Mochi's surgery went perfectly, caught early, she's home purring". Her mood went to happy and her face showed laugh, then rested on happy.
- Her next device note read: "You are in a happy mood. Mainly because: joy (strong, just now): Vet called: ... Right now your attention is open and you would like to share."
- A strong joy (40, half-life 6 h) falls below the happy band (25) after about 4 h. Then the band is "fine", which is quiet: her face rests on neutral again and her note says nothing of her mood.

Seen: she recorded the good news and not the bad, as Xiaoman did before Asuna's ADR-086 changed her recording words. Ours already uses the changed words ("good or bad, record it"). Whether she leans positive is hers to show over days of use, not something to correct from one exchange.

## Her body (2026-12-11)

Built: `services/body.c` (the BNO085 through the OWMC's `bno08x` component, copied into `components/`), the springs and reactions in `face_view.c`, the dizzy seed, `/body`, `/nudge` and `/rotate?auto=1` on the remote control, and `nudge` in `xh.py record`.

- **The sensor's axes on this board:** standing on the desk at rotation 270, leaning back, gravity read (-6.1, -0.1, -7.8) m/s². So its +Z points into the screen, and her up at 270 is its -X. These two signs are in `body.c`.
- **The detectors report all the time.**
  - Counting every report counted 1,700 "shakes" in 17 s.
  - A detector's first report carries its old flags, which counted a knock at start.
  - An event is now the flags going up from one report to the next.
- **Dizzy:** a dazed wince with her eyes shut (a spiral-eyed one would fight the iris fill). It came out of Qwen and see-through on the first try.
- **Her forehead:** see-through's face skin kept bits of her bangs under them, and moving the bangs showed them.
  - `make_layers.py` now paints the skin under the front hair from the skin around it.
  - Her bangs also swing far sideways but rise only a little, as hanging hair does: 3 px up or down against 14 px across.
- **The springs, recorded** with pushes from the remote control (`logs/claude_body.gif`): the front hair swings across and settles in about a second; the head lags a little.
- **The pack:** 4.82 MB of the 4.875 MB partition after dizzy and smile. The next new face needs the pack room parked under ADR-001.
- **Found on the way:** the remote control's upload loop waited forever on a sender gone without closing. A dropped face upload held the web server until a restart (the unit caught the half-written pack as damaged). It now gives up after 30 s without data.

## Faces she can hold (2026-12-11)

- Recorded on the unit (`logs/claude_body.gif`): a laugh settles into the open-eyed smile after 2 s, a surprise back to the smile after 1.5 s, and she blinks in the smile.
- Her happy mood rests on the smile.

## Her hardware tool (2026-12-11)

`services/power.cpp` reads the AXP2101 through XPowersLib, read only. Her `device` tool's `op: sensors` joins it with her body.

On the unit, asked how she was held and how her battery was, she called it and answered: upright, tilted back about 52 degrees, still on the desk, 96% battery, charging on USB. That matches `/body` and the unit on the desk.

## The hand checks (done by the owner, 2026-12-11)

- Turn and move it by hand: her hair swings and settles. The hair's direction follows the axes measured above, but no real motion has been seen yet.
- Knock on the case: surprised. A finger tap on the screen must not count as a knock: taps within 300 ms of a touch are left out.
- Shake it: dizzy. Pick it up: surprised, then a smile. Her next message hears of each.
- Lay it face down: dark within about a second. Lift it: she wakes with heavy eyes, and her next message says how long she slept.
- Turn it to portrait: the screen follows in about a second. A tilt under 60 degrees leaves it.

## Her head in one piece (2026-12-11)

The owner, moving the unit: first "a bit too spongy", then "her face is moving away from the head".

- **The cause:**
  - Her head lagged on a spring of its own, but her ears and back hair are in the back layer with her body (merged for room), so the face slid off them.
  - Her front hair moved as one sheet, roots and all, with the flower and bow.
- **Now:**
  - The head does not move.
  - The bangs bend from their roots: each row moves by a share of the swing, none at the top and all of it from her eyes down, by parts of a pixel (whole-pixel rows showed steps on the strands).
  - The spring is across only, and settles after one swing (damping 0.45).
- **Recorded** (`logs/push_side.gif`): roots and flower still, the ends swing and settle, the strands smooth. Composing while they swing: 15 ms mean, 42 ms at most.

## Closed (2026-12-11)

The owner handled the unit through the evening: the screen turned with them, the head was "a bit too spongy" and then came apart from the face (both fixed above). After the fix: "I think she is good."
