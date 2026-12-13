# ADR-014 progress

## Built (2026-12-14)

- `main/board/bsp.c`: the panel's own dimming on in the start-up sequence (`53h = 0x28`); the panel turned on at brightness 0, and the start no longer sets a brightness.
- `main/board/lvgl_display.c`: her first frame drawn lights the panel at her brightness, so she fades in from black onto her face. Waking: sleep-out, brightness 0, the panel on, her brightness.
- `main/ui/views/standby.c`: Dark begins with brightness 0 and `DISPLAY_FADE_MS` (1,500 ms, `main/app/app_cfg.h`) with her face moving and the processor at full speed; then her clock stops and the panel goes off and to sleep as before. Lit during the fade (a touch, a lift, something to show), the brightness only goes back. Laid face down goes the same way.

## Measured on the unit (over Wi-Fi)

- **The new firmware's trial:** kept (its screen drew).
- **The start:** her first frame at 1.49 s of the app's time, as before (1.48 s); the panel dark until then instead of white at full brightness from about 0.4 s.
- **Waking from dark** (`GET /standby`, four lifts after 3 s face down): the panel on 59 to 60 ms after the cause, her first frame at 82 to 84 ms (before: 59 to 60, 81 to 84).
- **Lifted during the fade** (0.8 s after laid face down, twice): the brightness back at once; the panel never went to sleep.
- **Dark on time:** with "Screen off after" at 1 minute, Dimming at 50 s and Dark at 60 s after the last activity (put back to 5 minutes).
- **Her round trip from dark** (`rtt.py run --kinds tap --when dark`, three taps): the first thing shown 3.78 s after the tap (ADR-012: 3.81 s); the board's part, from asked to drawn, 14 to 54 ms (ADR-012: 27 to 80 ms). Her later answers came slower that run: her engine's time, not the board's.
- No crash; the build clean.

**The owner's eye:** the same fades passed the owner's look on the Open Weapon Mount Computer (its ADR-031), and the owner took that for this unit (2026-12-14). What the look covered: the start fading in onto her face with no white; Dimming fading down; the fade to dark with no cut when the panel switches off; the fade in on a wake; her brightness setting fading.
