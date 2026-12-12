# ADR-010 progress

## 2026-12-12: Step 1, the probes

- **How soon the screen answers a finger** (`GET /stats`, from `main/board/lvgl_display.c`): each touch is timed from the moment the finger came, the touch chip's interrupt (the probe stands in for esp_lvgl_port's own handler, which it calls), and the remote control's finger now wakes the screen's task as that interrupt does. `touch_wait`: until the screen's task read it. `answer`: a press until the end of the first refresh after it that drew (on a page, the pressed row's page; on her face, whatever drew next, so there it says little). `stretch`: a heartbeat on the screen's task every 10 ms; how long it was kept from it beyond that, and how often over 20 ms.
- **The probe itself, the unit idle** (her agent off, her face still): the longest stretch 9 ms, none over 20 ms.
- **Baseline** (2 minutes each, her face's demo running, her agent sent a message every 8 s plus the touches' events; a tap every 1.2 s):

| | touch_wait mean / max | answer mean / max | stretch max | stretches over 20 ms |
|---|---|---|---|---|
| Taps on her face | 22 / 651 ms | 73 / 621 ms | 698 ms | 823 |
| Taps on the settings pages (a row, then Back) | 12 / 547 ms | 43 / 172 ms | 577 ms | 587 |

- **What makes the long stretches**, one load at a time: her face's demo alone, the longest 52 ms (20 over 20 ms in 30 s); her agent alone (three messages), the longest 451 ms, and her face's compose up to 387 ms where a whole frame takes 24 ms. The screen's task is stopped while her storage writes flash (her composing reads PSRAM, which a flash write switches off, as it does the code): section 6, by far the largest cost, comes first.
- **The flash chip** (the start-up log now names it): `ef4018`, a Winbond W25Q128. ESP-IDF suspends an erase only on the chips it lists, and of Winbond's only `ef4017`; this chip's datasheet has the suspend command, but it is not on ESP-IDF's list.

## 2026-12-12: What her storage writes (section 6)

- **Measured** with ESP-IDF's flash counters (`CONFIG_SPI_FLASH_ENABLE_COUNTERS`, in `/stats`: erases, writes, bytes): one short turn of hers (a message, her answer and her face) erases 54–76 sectors of 4 KB (2.8–3.9 s of erasing) and writes 220–310 KB, for the few KB of her transcript's lines, `state.json` and her feelings; nothing in 10 s without a turn. One 5-byte file put through the remote control (written beside, the old removed, the new renamed) erased 7 sectors.
- **Why:** her storage is FAT on ESP-IDF's wear levelling with 4 KB sectors. Every small write rewrites whole sectors (the file's data, its directory entry, the allocation table) and the wear levelling's own records, and each is an erase of 4 KB (about 50 ms here, both cores' access to flash and PSRAM stopped for it). Her harness's ten or so small writes a turn multiply about a hundred times. The screen is stopped up to 450–560 ms at a time while they run.
