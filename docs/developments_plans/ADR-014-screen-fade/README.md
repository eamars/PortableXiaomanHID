# ADR-014: Her screen fades in and out, and never shows white

**Status: Built** (2026-12-14): approved by the owner ("Approve ADR-014"); built and measured on the unit; the owner's look taken from the same fades on the Open Weapon Mount Computer: [progress.md](progress.md).

## What we want

Her screen fades: to dark when nobody is with her, back in when she wakes, and in when the unit starts, onto her face, never a white screen first. Common phones do this; it is for comfort. The same as the Open Weapon Mount Computer's ADR-031, on the same board.

## The owner's direction (2026-12-14)

- "Look into the recent new changes from OWMC. I'd seek the opportunity to migrate some of the changes from that project, including the fade in/out of the screen brightness, and the boot screen (only if the boot time is long)."

## What we know (2026-12-14, measured on the unit and checked in the code)

### From the Open Weapon Mount Computer (its ADR-031 and ADR-032, the same board and panel)

- **The panel fades by itself:** its chip's dimming switch (bit 3 of command 53h: `0x28` on, `0x20` off) makes every brightness change fade instead of jump. The datasheet gives no speed for it; the owner there found it a little slow and acceptable, about 1.5 s. A fade done by the firmware, step by step, was tried there and was uneven while the screen draws.
- **Going dark there:** brightness 0, then 1.5 s with the screen live while it fades, then the panel off and asleep; anything during the wait brings the brightness back. **Waking:** sleep-out, the panel on at brightness 0, then the setting: it fades in while the first frame is drawn, and the first frame came no later than before.
- **The panel's empty memory shows white** while it is on and nothing is drawn yet. Their fix: the panel turned on dark, lit once the first frame is drawn.
- **Their boot screen** answered a start of 11 s (now 7.7 s) with a white screen for most of it.

### Ours

- **The panel's dimming is off** (`53h = 0x20` in `main/board/bsp.c`'s start-up sequence), as theirs was.
- **The start:** the start-up sequence turns the panel on at full brightness (`0x29`, then `51h = 0xFF`) at about 0.4 s of the app's time; her first frame is drawn at 1.48 s. **For about a second the panel is on with nothing drawn: white**, as on theirs. Times from the unit's own log after a restart (the bootloader adds about 0.6 s before them): her face pack in PSRAM 0.3 s, the display ready 0.77 s, her face up 0.83 s, her first frame 1.48 s; Wi-Fi's driver starts from 1.7 to 4.3 s, while her face already moves; on the network at 8.0 s.
- **So her face shows about 2 s after a restart:** a boot screen would be on for under a second. Not worth one.
- **The screen's states today** (ADR-012): Awake at her brightness; Dimming, 30 % for the last 10 s before Dark, which jumps to it; Dark, the panel off and asleep, which it is switched to at once; back to Awake, the panel on at her brightness at once (`display_dark()`, `main/board/lvgl_display.c`; `main/ui/views/standby.c`).
- **Waking from dark today** (`GET /standby`, four lifts after lying face down): the panel on 59 to 60 ms after the cause, her first frame at 81 to 84 ms.

## What we do

1. **The panel's dimming on** from the start: `53h = 0x28`. Every brightness change fades: the step to Dimming, her brightness setting.
2. **The start, onto her face:** the start-up sequence turns the panel on at brightness 0; her brightness is set once her first frame is drawn, so she fades in from black. No boot screen.
3. **Going dark:** Dark begins with brightness 0 and 1.5 s with her face still moving while it fades, then the panel off and asleep as today. Anyone with her, or something to show, during the fade lights her again at her brightness, as during Dimming. Laid face down goes the same way.
4. **Waking:** sleep-out, the panel on at brightness 0, then her brightness: she fades in while the first frame is drawn.
5. **The fade's length once** (1.5 s, beside the other screen times), and the brightness written in one place, as today.

Nothing stored changes, and no task is added. The Dimming state stays (ADR-012: someone still in front sees it coming).

## How the unit shows it works

- **The owner's eye:** the start fading in onto her face, no white; Dimming fading down; the fade to dark with no cut when the panel switches off; the fade in on a wake, from dark; her brightness setting fading.
- **The wake:** her first frame no later than today (81 to 84 ms from the cause, `GET /standby`).
- **Dark on time:** Dark at the "Screen off after" time, the panel off 1.5 s after it; a touch during the fade lights her again.
- **Her round trip from dark** (`rtt.py run --when dark`) no slower than ADR-012's.
- The build clean.

## Not in this ADR

- A boot screen: her face is up 2 s after a restart.
- Why Wi-Fi's driver takes 2.6 s to start: it starts after her face and shows nowhere.
- A fade done by the firmware at a chosen speed.
