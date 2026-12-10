# ADR-001 progress

## 2026-12-10: the first build, Xiaoman in landscape

On the owner's test unit (the Open Weapon Mount Computer's board), over Wi-Fi.

**Built:**
- `tools/face_bake/bake_board.py` bakes her face for the board: for each landscape layout (her face alone; her face beside the bubble) the base picture and every part's states, at the panel's pixels, RGB565 and RGB565 with an alpha plane. Each part is cut to the rectangle where it differs from the base picture, so looking aside is a small rectangle around the irises, and the open eyes and the smile are the base picture itself. Xiaoman: 54 pictures, 2.2 MB, in a `face` partition after the two OTA slots (4.9 MB).
- The firmware: the panel, touch and flush from the Open Weapon Mount Computer's firmware; the face pack, copied from flash into PSRAM at start; the parts, each two LVGL images in a fixed order, cross-fading; blinking, glancing, looking at a touch and reacting to it (a tap: happy or laughing; three taps: shy); the ten expressions of the mockup; the bubble, typed out while the mouth talks, with the face's move between the layouts; Wi-Fi with the network already on the unit; the remote control over HTTP.
- `tools/remote/xh.py` drives the unit: the commands, `ota` and `face` uploads, `screen` (the screen as LVGL draws it), `log`, `measure`.

**Measured on the unit** (`xh.py measure`, 90 s, the demo cycling expressions and lines; a refresh redraws every area changed since the one before):

| | Refreshes a second | Average refresh | Longest refresh | Screen redrawn per refresh | Full redraws |
|---|---|---|---|---|---|
| Idle (blinks, glances, expression changes) | 3.9 | 16.9 ms | 29.5 ms | 33% | none |
| Talking | 25.9 | 5.3 ms | 29.1 ms | 9% | none |
| Windows with a move between layouts | 12.4 | 17.0 ms | 71.5 ms | 29% | 75, all during moves |

The pass line (30 frames a second idle and talking, no full redraw except on a layout change) is met. The move itself runs at about 14 frames a second: each of its frames is the whole screen, scaled.

**What made the difference**, each measured on the unit with eight expression changes:

| Change | Average / longest refresh |
|---|---|
| First build: parts read from flash, draw buffers in PSRAM, anti-tearing on, 160 MHz | 57 / 92 ms |
| The face copied into PSRAM | 49 / 83 ms |
| Anti-tearing off | 26 / 39 ms |
| 240 MHz (the Open Weapon Mount Computer's firmware sets it through its power manager, which this firmware does not use) | 25 / 34 ms |
| LVGL's draw buffers a 48-row band in internal RAM, not a full frame in PSRAM | 19 / 30 ms |

- The first build reordered a part's two images to cross-fade, and LVGL redraws the whole screen when the order changes: every blink was a full redraw. The two images now keep their order.
- Anti-tearing (the Open Weapon Mount Computer's ADR-002) waits, before each area it sends, for the panel's scan to pass it: 9 ms on average, up to 17. The face sends two to four small areas a refresh, so the waits were half of each refresh. With anti-tearing on and the band buffers it is worse (70 ms), as there are more areas to wait for. The face runs with it off; `POST /tear_free?on=1` turns it on to compare.
- Internal RAM left: 142 KB free, 108 KB at the lowest. PSRAM: 4.7 MB free.

**Uploads over Wi-Fi:** firmware (1.3 MB) in about 25 s; her face (2.2 MB) in 21 s. Both restart the unit into the new one.

**Left:**
- The owner's look on the unit: whether a tear line ever shows with anti-tearing off, whether the move between the layouts looks smooth enough at 14 frames a second, how touches feel, and her look at the panel's own size.
- Once the bubble did not show in a picture taken while she talked; the same sequence again showed it. Not seen since.
- Portrait.
- The bubble in Chinese (a font with her characters).
- The proposed burn-in measures (sleep when nobody is around, dimming, a shift of a pixel or two).
