# ADR-012: Her screen dark while nobody is with her, and how fast she answers in every state

**Status: Built** (2026-12-13): all four steps, on the recommended decisions below (the owner asked for the work to go on without stopping for approval). What was measured, and what is left for the owner's hands and eyes: [progress.md](progress.md). Picks up the parked idea "Burn-in: sleep when nobody is around, dim when idle" (ADR-001).

## What we want

Her screen is dark while nobody is with her, so the AMOLED does not burn in and the panel does not heat the unit. Everything else goes on as if it were on: she stays on the network, her web pages and the remote control work, her sensors report at their rates, every event reaches her, and her agent can answer. When someone comes back, or she has something to show them, the screen lights at once. While the screen is dark and nothing is working, the processor runs slower, only where that costs no speed.

And we know how fast she answers: from anything that happens to her, to her first visible response (a face, a look, words), in every state and while the state changes.

## The owner's direction (2026-12-13)

- Standby by shutting down the screen and slowing down the processor; the policy can follow the Open Weapon Mount Computer's (its ADR-009). While the screen is off, Wi-Fi and the other sensors are unaffected.
- The key to the design is the definition of the low-power state, and the state machine between the states.
- Power saving is not the worry: **screen burn-in and the heat from the screen are.** The states are about the screen first.
- While the screen is blank and her agent is doing nothing, the processor can run slower, if that does not affect performance.
- Account for the web interface.
- Characterize the response across state transitions, and the time from any event to her first response (not only text: her emotion and the rest) as a round trip, in every state and during the transitions.
- Every state transition is told to her agent and to any external agent. The sleep event is truly a sleep event: it must not encourage her to over-react.

## What we know (2026-12-13, measured on the unit and checked in the code)

### The screen today

- **It is never off.** Face down, she "falls asleep" (`body.c`, `sleep_tick`: 1 s face down and still), but that only sets the panel's brightness to 0 (`face_view.c`, `do_sleep`). LVGL keeps refreshing, her face clock keeps running (blinks, glances), and her layers are still composed for a panel showing nothing.
- **Burn-in:** her face is the same picture for hours, with only her eyes and mouth moving. The panel is an AMOLED: what stays lit longest ages first.
- **The panel** (the Open Weapon Mount Computer's ADR-009, from the DO0164 datasheet, the same panel): about 55 mA showing full white at 350 nits, which is its heat; about 0.6 mA in its sleep-in. Coming back from sleep-in needs sleep-out and at least 50 ms; that project measured its panel on 66 ms after a wake request. In sleep-in **the panel stops its tearing-effect pulses**; our flush already treats the gap as a gap (`display_flush.c`), the fix that project needed.
- **The touch controller** runs whatever the panel does: a touch is read with the screen dark.

### The processor today

- **A fixed 240 MHz.** Power management is not built in (`CONFIG_PM_ENABLE` off).
- **At rest it is mostly idle:** her face showing, nobody touching her, both cores idle 94% over 5 s (`/tasks`). The largest users are the sensor's driver (3.1%), LVGL (1.2%) and her body task (0.5%).
- **What needs speed:** composing her face (18–20 ms a frame at most, ADR-010), the TLS handshake of a cloud engine (about 1.4 s of processor time, ADR-011), the web server's replies. None of these runs while the screen is dark and nothing happens, except a reply to the web.

### Her round trip today, from the code

From an event to her first visible response:

1. The event is put into words and queued (`events.c`): a touch, a knock, a pick-up, a question answered.
2. **Her service gathers events for 3 s** before it starts her turn (`her.c`, `EVENT_GATHER_MS`), so a burst of them is one message. A message from her chat page starts her turn at once.
3. Her turn sends the conversation to her engine; the engine thinks and answers. The local engine's first token came in 0.2–0.6 s in this week's turns, the whole answer in 0.5–2.8 s.
4. Her first visible response: a face or look tool carried out (`ui_face`), or her first words in the bubble (`ui_text`), whichever comes first.
5. The screen draws it: her face moves to the new expression over its own transition (ADR-006), the bubble appears.

Nothing measures this today. The turn's stats give only the engine's part (first token, whole answer).

### The web interface today

- Her chat page (`/chat`), her settings in a browser (`/settings`), and the remote control (`/status`, `/screen`, `/say`, `/touch`, `/press`, `/ui`, `/ota`, `/face`, ...), all served by the unit's web server.
- Her words go both to the chat page and to her bubble (`her.c`, `ui_text`).
- A firmware upload is kept only after 30 s of its screen drawing (ADR-001), so an upload must find the screen on.
- `/touch` and `/press` put a touch in as a real one, and `/event` an event in words: most events can be driven from the computer, for a measurement nobody has to sit through.

### The Open Weapon Mount Computer (its ADR-009, `low_power_mode.c`)

Three states: Active (screen on, 80–240 MHz scaled by load), Idle after no activity for a set time (screen off with the panel in sleep-in, 80 MHz, Wi-Fi off, the sensor down to its stability detector, light sleep), and Off (powered off) after hours. Activity: a touch, the button, the power key, USB, the sensor saying it moved; an update holds idle off; its rule is never to go dark during use. Here its shape carries over and its savings do not: Wi-Fi and the sensor stay as they are, so light sleep cannot happen (the sensor's 100 reports a second wake it), and Off is not wanted (she is reached over the network).

## What we do

### The states: the screen's

| State | Screen | Her face |
|---|---|---|
| **Awake** | on, at her brightness | moving |
| **Dimming** | the lowest brightness (30 %), for the last 10 s before Dark: someone still in front sees it coming | moving |
| **Dark** | the panel in display off and sleep-in: no light, no heat | her clock stopped, LVGL drawing nothing; her expression kept, shown as it stands when she lights |

Wi-Fi, the sensor, her agent, the web interface and touch are the same in every state.

### The processor, apart from the states

The processor runs at 240 MHz as today, and drops to 80 MHz only while **all** of these hold: the screen is Dark, her agent is not in a turn (nor summing up), and the web server is not answering a request. Anything else asks for full speed back, which ESP-IDF gives in microseconds: each of the three (the screen on, her turn, a web request) holds a lock on full speed while it lasts. 80 MHz is the lowest the Wi-Fi driver keeps without power save.

It is a step of its own, and it stays only if the round trip below shows no difference from 240 MHz. If it costs speed anywhere, the processor stays at 240 MHz: the screen is the point of this ADR.

### Between the states

| From | To | When |
|---|---|---|
| Awake | Dimming | No one with her for the "Screen off after" time, less 10 s |
| Dimming | Awake | Someone with her, or something to show |
| Dimming | Dark | 10 s pass |
| Awake, Dimming | Dark, face down | Laid face down and still for 1 s (her sleep today, now with the screen really off) |
| Dark | Awake | Someone with her, or something to show |
| Dark, face down | Awake | Lifted for 300 ms (as today). Nothing else lights a screen facing the table |

**Someone with her:** a touch on her screen; the power button; her body's own events of being picked up, knocked, shaken, tapped or moved to another pose. Raw sensor readings are not: a desk's vibration must not keep her awake.

**Something to show:** she speaks to someone at the unit (her bubble); a question goes up; the power button's menu or her settings open on the device; the remote control shows something (`/say`, `/express`, `/look`, `/ui`, `/ask`, `/demo`, `/touch`, `/press`, a recording); a firmware upload starts (its trial needs the screen drawing).

**Never Dark while** her bubble is up or her words are streaming to it, a question is open, the menu or her settings are open on the device, a firmware upload or its trial runs, or her demo runs. Each holds the state where it is.

**Not someone with her:** her agent changing her expression or look without speaking, her summing up after a quiet spell, her mood fading each minute. She lives her inner life in the dark.

**At start** the unit is Awake. "Screen off after" is a setting and is kept; the state is not.

### The web interface

- **Her chat page works in every state**, at full speed while it waits for her (her turn holds it).
- **A message from her chat page does not light the screen** (recommended): whoever typed it reads her answer in the browser. Her words go to the chat page; the bubble shows them only if the screen is lit, or someone lights it while she is still speaking. A message from the chat page is not someone at the unit either: it does not keep the screen on.
- **Her settings in a browser** change values without lighting the screen, except the Screen page's brightness and turn, which light it so the change is seen.
- **The remote control:** the commands that show something light it (above); `/status`, `/screen` (a picture of what LVGL would draw), `/events`, `/log`, `/files` and the rest do not. `/status` and the settings page say which state the screen is in and why it last changed.
- An agent driving the unit over the network (her own agent off, ADR-008) lights the screen the same way: through what it shows.

### What she is told, and any other agent

Every change of state is an event in her feed (`events.c`), the one feed her own agent and any agent driving the unit over the network read (`/events`, ADR-008). So both learn of it the same way, at the same moment.

**Going dark is quiet:** it goes into the feed but does not start her turn by itself (today every event does, `events_on_add`). She reads it with whatever happens next, as news, so there is nothing to answer when it happens and no turn spent on it. Its words say what happened and that nothing is asked of her: "your screen went dark: nobody has been with you for 5 minutes" (or "you were laid face down, and your screen went dark"). No feeling is put into it.

**Lighting starts her turn,** because someone is there: "you were lifted after 12 minutes dark, and your screen lit". The lift, the knock or the button that lit it is the event she answers; the screen lighting is said beside it, once.

**A touch on a dark screen only lights it** (changed by the owner after closing, 2026-12-14, from the Open Weapon Mount Computer's ADR-005 B3): from the moment the finger comes down until it lifts, it reaches nothing, neither her face nor her agent, and she is told quietly "your screen lit: someone touched it", which starts no turn. The next touch is an ordinary one. The button and her body still wake her with their own event. Every touch input passes the same rule (`standby_waking_touch`), the remote control's `/touch` and `/press` too, so a test from the computer meets what a finger meets.

Whether the screen goes dark is the board's (ADR-008: what happens without a thought); what it means to her is hers.

### The setting

"Screen off after" on the Screen page, on the device and in a browser (one line in `settings.c`): Never, 1, 2, 5, 10, 30 minutes, 1 hour. Default 5 minutes. The same on battery and on USB: burn-in and heat come from the panel, whatever powers it.

### Measuring her round trip

The unit times each stage of her answer, so the numbers come from the unit itself, not from a stopwatch on the computer:

- when the event happened (the touch read, the body's event, the chat message received), and the screen's state then;
- when her turn started, and when her engine's first token came;
- her first visible response, and what it was (a face, a look, words);
- the first frame on the panel that shows it; for a wake, also when the panel lit.

One line per answer, readable over the network (`/rtt`). A script on the computer drives the events (`/touch`, `/press`, `/event`, the chat page) and gathers the lines into a table: per kind of event and per state, the median and the slowest of each stage. The physical ones it cannot drive (a knock, lifting her from face down) are done by hand a few times each.

It runs:

- in each state: Awake, Dimming, Dark, Dark face down;
- **across the transitions:** an event during Dimming; an event in the same moment the screen goes Dark; a second event while the screen is still lighting from the first; an event while her previous answer is still on its way;
- before and after each step below, so each step's cost or gain is a number.

The transitions themselves are timed too: from the cause to the panel lit and the first frame; from the last activity to Dimming and to Dark (should be the setting's time, to within the body task's tick).

### Steps

One at a time, each built and checked on the unit before the next.

1. **Her round trip, measured** (the timing and the script), on today's firmware, before anything changes. This is the baseline every later number is compared with.
2. **Dark, on her sleep face down:** the panel's display off and sleep-in, LVGL and her face clock stopped while dark, back on lifting. The state in `/status`.
3. **Dark when nobody is with her:** the rules above, Dimming, the setting, the holds, the web interface, the events.
4. **The slower processor while Dark and idle,** kept only if the round trip shows no cost.

## How the unit shows it works

- **The screen:** with "Screen off after" at 1 minute, it dims at 50 s and goes dark at 60 s; the panel stops its refresh pulses while dark (the flush's counter), which is the panel asleep, not just black.
- **Each way of lighting it works,** with its time from cause to first frame: a touch, the button, picking her up, lifting her from face down, her speaking, a question, the menu, the remote control.
- **Never dark during use:** a question left open, the menu left open and a long answer streaming each keep the screen on past the minute.
- **Nothing else is affected:** the web server's reply time (`/status`, 20 times), her chat page answered while Dark, a firmware upload while Dark lighting the screen and passing its trial, the sensor's reports per second the same Awake and Dark, a knock, a pick-up and a tap while Dark each reaching her.
- **Her round trip:** the table, per event and state, against step 1's baseline. The goal: no state and no transition makes her answer later, beyond the panel's own wake when the screen was dark.
- **No wake without a cause** over 10 minutes Dark on a desk.
- **The owner's eye:** the picture after a wake, the dimming, and whether the screen goes dark at the right moments in daily use.

## Decisions for the owner

1. **A message from the chat page does not light the screen (recommended).** The other way: every answer lights it, which is simpler to explain, but lights an empty room whenever she is talked to from another one.
2. **"Screen off after" 5 minutes by default, dimming for its last 10 s (recommended).** Shorter: the screen goes dark on someone sitting with her but not touching her. Longer: more hours of one picture on the AMOLED.
3. **The round trip measured first, on today's firmware (recommended).** It makes the 3 s her service waits to gather events visible next to the engine's own time; whether to shorten that wait is a decision for after the numbers, not part of this ADR.
