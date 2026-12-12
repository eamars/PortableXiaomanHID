# ADR-012: Standby: her screen dark and her processor slow while nobody is with her

**Status: Draft** (2026-12-13), proposed to the owner, not approved. Picks up the parked idea "Burn-in: sleep when nobody is around, dim when idle" (ADR-001).

## What we want

While nobody is with her, the unit spends less: her screen goes dark and her processor runs slower. Everything else goes on as if the screen were on: she stays on the network, her agent keeps hearing messages and can answer, her sensors keep reporting at their rates, and every event still reaches her. When someone comes back (a touch, the button, picking her up) or she has something to show, the screen lights at once.

## The owner's direction (2026-12-13)

- The next ADR: standby power saving, by shutting down the screen and slowing down the processor.
- The policy can follow the Open Weapon Mount Computer's (its ADR-009), but while the screen is off, Wi-Fi and the other sensors are unaffected.
- The key to the design is the definition of the low-power state, and the state machine between the states.
- Research first, then propose what fits this project.

## What we know (2026-12-13, measured on the unit and checked in the code)

### How the unit spends power today

- **The processor runs at a fixed 240 MHz.** Power management is not built in (`CONFIG_PM_ENABLE` is off; `CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ_240`).
- **At rest it is mostly idle:** with her face showing and nobody touching her, both cores are idle 94% of the time over 5 s (`/tasks`). The largest users are the sensor's driver (3.1%), LVGL (1.2%) and her body task (0.5%).
- **The screen is never off.** Face down, she "falls asleep" (`body.c`, `sleep_tick`: 1 s face down and still), but that only sets the panel's brightness to 0 (`face_view.c`, `do_sleep`). LVGL keeps refreshing, her face clock keeps running (blinks, glances), and her layers are still composed for a panel showing nothing.
- **Wi-Fi never saves power** (`wifi.c`: `esp_wifi_set_ps(WIFI_PS_NONE)`, since the first commit, "the remote control's answers and uploads come in at once, not at the next beacon"). Its receiver listens all the time.
- **The sensor reports at 100 Hz** (motion and gravity; stillness at 5 Hz, the activity classifier at 1 Hz, the tap and shake detectors), each report read by the driver's task on its interrupt. Her body task ticks every 10 ms.
- **Nothing on the board measures current.** The PMIC (AXP2101) reads the battery's voltage and its charge in %, not the current (as the Open Weapon Mount Computer found, its ADR-009).

### The figures we can rely on

- **ESP-IDF's guide** ("Low Power Mode in Wi-Fi Scenarios", v6.1.1, ESP32-S3, station, 160 MHz): with modem sleep (`WIFI_PS_MIN_MODEM`), 38–40 mA with a fixed clock and 20–21 mA with the clock scaled; with automatic light sleep, 1–2.5 mA. It gives no figure for `WIFI_PS_NONE`, and no figure for how much later a packet arrives in modem sleep. Its own words: a longer interval means "slower response times".
- **The panel** (the Open Weapon Mount Computer's ADR-009, from the DO0164 datasheet, the same panel): about 55 mA showing full white at 350 nits; about 0.6 mA in its sleep-in. Display off alone is not given. Coming back from sleep-in needs sleep-out and at least 50 ms; that project measured its panel on 66 ms after a wake request.
- **The touch controller** (FT3168): 1.5 mA scanning, 30 µA in its monitor mode, and it runs whatever the panel does.
- The ESP32-S3 datasheet's own current tables could not be read for this ADR (the PDF did not render here). No figure from it is quoted.

### What the Open Weapon Mount Computer does (its ADR-009, `low_power_mode.c`)

- Three states: **Active** (screen on, 80–240 MHz scaled by load), **Idle** after no activity for a set time (screen off and the panel in sleep-in, 80 MHz, **Wi-Fi off**, the sensor down to its stability detector, automatic light sleep), and **Off** (the PMIC powers off) after hours of idle.
- Activity: a touch, the button, the power key, USB in or out, and the sensor saying it moved. Work that must not be interrupted (an update, a calibration) holds idle off. Its rule: never go dark during use.
- Lessons it paid for: in sleep-in **the panel stops its tearing-effect pulses**, and the flush once took the 10 s gap for the panel's refresh period and stalled. Our flush has that fix (`display_flush.c`, a rise-to-rise over 1.5 periods is a gap). Light sleep needed every pin held and the wake lines set up level-triggered.

### What does not carry over

Its Idle switches off Wi-Fi and most of the sensor; here they stay as they are, so its light sleep cannot carry over either. Light sleep needs Wi-Fi in power save and a processor with nothing to do for a while; the 100 Hz reports wake it a hundred times a second. Its Off is not wanted here: she is reached over the network.

## What we do

### The states

| State | Screen | Processor | Wi-Fi, sensor, her agent |
|---|---|---|---|
| **Awake** | on, at her brightness, her face moving | 240 MHz, as today | as today |
| **Dimming** | at the lowest brightness (30 %), her face moving | 240 MHz | as today |
| **Dark** | panel in display off and sleep-in; LVGL draws nothing; her face clock stopped (her expression kept, shown as it stands when she wakes) | 80 MHz | as today: Wi-Fi without power save, the sensor at its rates, her agent hearing messages and events, touch read |

Dimming is the last 10 s before Dark: a person still in front sees it coming, and any touch or movement keeps the screen on.

The processor's speed comes from ESP-IDF's power management: built in, one configuration while Awake or Dimming (240 MHz fixed, as today) and another while Dark (80 MHz fixed), as the Open Weapon Mount Computer switches its own. No light sleep in any state. 80 MHz is the lowest the Wi-Fi driver keeps while it is running without power save.

### Between them

| From | To | When |
|---|---|---|
| Awake | Dimming | No activity for the "Screen off after" time, less 10 s |
| Dimming | Awake | Any activity |
| Dimming | Dark | 10 s pass |
| Awake, Dimming | Dark, face down | Laid face down and still for 1 s (her sleep today, now with the screen really off) |
| Dark | Awake | Activity, or something to show (below) |
| Dark, face down | Awake | Lifted for 300 ms (as today). Nothing else lights a screen facing the table |

**Activity** is someone with her: a touch on her screen; the power button; her body's own events of being picked up, knocked, shaken, tapped, or moved to another pose; the remote control's commands that show something (`say`, her face, a question, `record`). Raw sensor readings are not activity: a desk's vibration must not keep her awake.

**Something to show** lights the screen and counts as activity: she speaks (her bubble), a question goes up, the power button's menu or her settings open, a firmware upload starts (its trial needs the screen drawing for 30 s, ADR-001).

**Never Dark while** her bubble is up or her words are streaming, a question is open, the menu or her settings are open, or a firmware upload or its trial is running. Each holds the state where it is, as the Open Weapon Mount Computer's update holds idle off.

**Not activity:** her agent changing her expression or her look without speaking, her summing up after a quiet spell, a message from the network that she answers silently. She can live her inner life in the dark.

**At start** the unit is Awake. Nothing about the state is kept across a restart; "Screen off after" is a setting and is kept.

### What she is told

The screen going dark and lighting reach her agent as events, as her sleep face down does today:

- "Nobody has touched or moved you for 5 minutes, so your screen went dark. You still hear messages, and speaking lights it."
- "Your screen lit: someone touched your left cheek." The touch that lights the screen is also the touch she is told of, as now.
- Face down and lifted: as today ("laid face down, and you fell asleep", "lifted after 12 minutes asleep, and you woke").

Whether to go to sleep is the board's (ADR-008: what happens without a thought). She is told, and decides what it means to her.

### The setting

"Screen off after" on the Screen page, on the device and in a browser (one line in `settings.c`): Never, 1, 2, 5, 10, 30 minutes, 1 hour. Default 5 minutes. The same on battery and on USB: an AMOLED showing one face for hours burns in, whatever powers it.

### Steps

One at a time, each built and checked on the unit before the next.

1. **Dark, on her sleep face down.** The panel's display off and sleep-in, LVGL's refresh and her face clock stopped while dark, and back on lifting. The state shown in `/status`: the state, the processor's speed, time in each state since start, the last wake and its cause.
2. **The processor's speed.** Power management built in; 240 MHz Awake as today, 80 MHz Dark. ADR-010's responsiveness measured again Awake, against its numbers (a tap answered on the panel within 21 ms; the longest stretch without reading a touch 39 ms on the pages and 83 ms on her face).
3. **Standby when nobody is with her.** The activity rules, Dimming, the setting, the holds, the events.

## How the unit shows it works

- **Wi-Fi unaffected:** the remote control's reply time (`/status`, 20 times) and ping, Awake and Dark, the same within their spread. A chat message answered while Dark. A firmware upload while Dark lights the screen and passes its trial.
- **Sensors unaffected:** the reports counted per second, Awake and Dark, the same. A knock, a pick-up and a tap while Dark each reach her as events.
- **Dark costs nothing on the screen's side:** in `/tasks` while Dark, LVGL and her face's composing near zero; `/status` says 80 MHz.
- **Each wake works**, with the time from its cause to the first frame (expected near 70 ms, the panel's sleep-out): a touch, the button, picking her up, lifting her from face down, her speaking, a question, the menu.
- **Never dark during use**, with "Screen off after" at 1 minute: a question left open, the menu left open, and a long answer streaming each keep the screen on past the minute.
- **No wake without a cause** over 10 minutes Dark on a desk.
- **The owner's eye:** the picture after a wake, no garbage or black panel; the dimming before dark.
- **What it saves:** without a current meter on the board, one hour on battery Awake and one hour Dark, the battery's % before and after each. Coarse, but it shows the direction.

## Decisions for the owner

1. **Wi-Fi while Dark stays as it is now (recommended, your direction).** The other way is modem sleep while Dark: the connection kept, her answers still go out at once, but whatever comes in waits for the next beacon (ESP-IDF gives no number; typically a tenth to a third of a second). The receiver is probably the largest draw left once the screen is dark, but with no current meter that is a guess. If the battery check shows Dark saving too little, modem sleep is the next thing to measure, in its own ADR.
2. **"Screen off after" 5 minutes by default, dimming for its last 10 s (recommended).** The cost of a shorter time: the screen goes dark on someone sitting with her but not touching her. Longer: more hours of one picture on the AMOLED.
3. **The proof of what it saves:** if you have a USB power meter, it reads the unit's current Awake and Dark directly and replaces the battery's coarse %. Without one, the battery check above.
