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

## 2026-12-12: Her storage on LittleFS (section 6; the owner's choice)

- **The choice** (the owner, from three): LittleFS for her storage, over turning on flash suspend for a chip ESP-IDF does not list, or fewer writes on FAT. LittleFS adds what is written and commits small changes into its metadata; it erases a block only to start a new one. `joltwallet/littlefs` 1.23.4 from Espressif's component registry; the `harness` partition keeps its place and size (its type is `littlefs` in `partitions.csv`; this unit's table, flashed before, still says `fat`, and LittleFS finds it by its name).
- **Her files moved:** `xh.py backup` read all 24 files out over Wi-Fi (`GET /files` lists them; each checked by its size), the new firmware found no LittleFS and formatted the partition, and `xh.py restore` put 23 back (not a test file of mine), each read back the same; uploads now make their folders and take up to 2 MB. Claude-chan came back on her conversation 16 and named her sister from her memory.
- **Measured** (the same three short turns as before): 4–8 sectors erased a turn (54–76 on FAT), 11–20 KB written (220–310 KB); the screen's longest stretch 57–121 ms (460–560 ms). Restoring her 237 KB took 72 erases.
- **The tap measure again** (as the baseline: 2 minutes each, her face's demo, her agent talking):

| | touch_wait mean / max | answer mean / max | stretch max | stretches over 20 ms |
|---|---|---|---|---|
| Taps on her face | 7 / 232 ms (22 / 651) | 70 / 341 ms (73 / 621) | 317 ms (698) | 833 (823) |
| Taps on the settings pages | 4 / 114 ms (12 / 547) | 12 / 120 ms (43 / 172) | 155 ms (577) | 228 (587) |

- **Left for the steps after:** on her face, the long stretches are her composing and the screen's refresh (a refresh up to 246 ms); a flash erase (about 50 ms) still stops the screen, now a few times a turn.

## 2026-12-12: Step 2, one owner of the screen

- **Commands** (`main/ui/core/screen.h`): every task but the screen's asks it by a command, a function and a copied argument on one queue, run by the screen's task within 10 ms in the order sent; the sender returns at once. A sender that must know it is done, or what it found, waits for it (`screen_run_wait`: her face taken off the screen before its flash is rewritten, the remote control's page and finger).
- **Her face's functions are commands:** her expression, mood, settling, look, speech, sleep, demo, a touch from the remote control, her bangs' nudge, the turn of the screen (its saving to flash stays on the caller's task: the screen's must not write flash). Each checks what it is given before it is queued, so a wrong name is still refused at once. Her state for `/status` is a copy the screen's task takes at each tick of her clock.
- **The rest:** the power button's menu, the start-up building the views and offering the Wi-Fi set-up, the firmware's trial watching the screen, the remote control's pages and finger: all commands.
- **The check:** every call to LVGL's lock outside esp_lvgl_port goes through a wrapper (`-Wl,--wrap=lvgl_port_lock`) that names a task other than the screen's; `/status` lists them (`screen_lock_takers`). The remote control's screen picture and its stopped clock (recording) stand in for the screen and pass. After expressions, looks, speech, touches, the menu, the pages, a turn of the screen, an agent turn and both tap runs: none.
- **The tap measure** (the screen fixed in portrait for it: the unit lay on its side, and a tap meant for a portrait row missed in landscape):

| | touch_wait mean / max | answer mean / max | stretch max | stretches over 20 ms |
|---|---|---|---|---|
| Taps on the settings pages | 3 / 70 ms (4 / 114) | 11 / 67 ms (12 / 120) | 221 ms (155) | 230 (228) |
| Taps on her face | 5 / 148 ms (7 / 232) | 59 / 315 ms (70 / 341) | 160 ms (317) | 851 (833) |

- **What is left on her face:** each 10 s window's longest stretch follows its longest refresh (85–150 ms): the screen's own drawing (her move to and from the talk layout, a whole-screen scaled picture each frame), not another task. Flash: 10–21 erases in 10 s while she answers every tap, about 50 ms each. One stretch of 566 ms once, not seen again (her compaction writing, likely).

## 2026-12-12: Step 3, priorities and cores

- **In one table** (`main/app/app_cfg.h`), the ADR's order kept, its numbers scaled: LVGL's drawing tasks cannot go above 4 (`CONFIG_LV_DRAW_THREAD_PRIO`, LVGL's highest), and they run with the screen, so the screen is 4 too. The IMU's poller 8; FreeRTOS's timer task 5 (the ADR missed it: a touch's interrupt reaches the screen's task through it, and it was at 1, under every task); the screen 4 on core 1 and LVGL's two drawing tasks 4 (not pinned: LVGL creates them); her body and the power button 3; the remote control 2; her agent 1 on core 0, the settings task and the firmware's trial 1. Read back from `/tasks` on the unit.
- **The tap measure** barely moves, as the ADR said it would while the CPU is mostly idle: pages 4 / 113 ms to read a touch (3 / 70), answered 14 / 135 ms (11 / 67); her face 5 / 154 ms (5 / 148), answered 55 / 320 ms (59 / 315). The longest stretches are the screen's own refreshes, now up to 150 ms on her face and 290 ms on a page change: what steps 4 and 5 are for.

## 2026-12-12: Step 4, the planes and what each covers

- **The planes** (`main/ui/core/planes.h`): the power button's menu, her settings and her speech bubble each say where they cover her opaquely: the menu and the settings the whole screen however it is turned, her bubble its rectangle less its rounded corners. Her compositor (`face_layers_show`) composes what changed only outside them and asks LVGL to redraw only what it composed; what it skipped it keeps as left behind. Where a plane stops covering her she is composed there, once, at the screen's next pass (`face_layers_reveal`), when a page that replaces another (the menu's Settings) already covers it.
- **Her clock runs under a page:** her blinks, glances, expressions and her agent's changes go on and compose nothing; what she says waits for the page to go (her speech's typing and its bubble's time stop), and a move to or from the talk layout goes straight to its end. ADR-009's pause is gone.
- **The pages' own redraws:** their status corner was set every half second and redrawn each time: now only when it changes (a page left open, 20 refreshes in 10 s before, 1 after).
- **On the unit:** a page open while her face's demo ran and her agent answered: nothing of her composed; closed, she was whole at once, and her speech went on from where it had waited. The screen turned to landscape under an open page, then closed: whole. Her bubble shown and gone: whole under it.
- **The tap measure:** pages 4 / 179 ms to read a touch, answered 15 / 139 ms, 1046 refreshes in 2 minutes (1294); her face as before (answered 61 / 338 ms). The long stretches left are the screen's own drawing: a page change redraws the whole screen in 100–230 ms, and her move to and from the talk layout draws a scaled picture of all of her up to 330 ms a frame.

## 2026-12-12: Flash erases no longer stop the screen (section 6)

- **Measured first** (her agent off, nothing written): her move to and from the talk layout drew at most 34 ms a frame, a page change at most 55 ms (drawing; sending to the panel 2–3 ms a piece). Under load the same refreshes took 100–330 ms: the erases landing in them.
- **Why an erase stopped the screen:** with code and constants in PSRAM (`SPIRAM_FETCH_INSTRUCTIONS`, `SPIRAM_RODATA`), ESP-IDF keeps the cache on during a flash write or erase unless some flash is still mapped (`spi1_start`, `flash_mmap_remain()`). Her face pack was read straight from flash through a mapping of its partition, so every erase switched the cache off, and PSRAM with it: her composing, LVGL's drawing and the screen's task stopped for each one, about 45 ms.
- **Done:** her face pack (3.8 MB) is copied into PSRAM at start and its flash mapping let go (`main/common/face_pack.c`); a pack too large for PSRAM stays mapped, and the log says erases then stop the screen. PSRAM left free with everything running: 569–586 KB.
- **On the unit:** three short turns, 9–13 erases each: the longest stretch 38–62 ms (57–121 ms before). Her composing is faster from PSRAM too: at most 18–20 ms a frame, 4–5 ms on average (26–31 and 8–10 from flash).
- **The tap measure:**

| | touch_wait mean / max | answer mean / max | stretch max | stretches over 20 ms |
|---|---|---|---|---|
| Taps on the settings pages | 3 / 25 ms (baseline 12 / 547) | 11 / 22 ms (43 / 172) | 75 ms (577) | 139 (587) |
| Taps on her face | 4 / 96 ms (22 / 651) | 55 / 385 ms (73 / 621) | 95 ms (698) | 708 (823) |

- **Against the ADR's marks:** a tap on a page is answered on the panel within 22 ms at worst (the mark: 50 ms). The screen's longest stretch without reading a touch is 75–95 ms (the mark: 20 ms): a page change draws the whole screen in one refresh (up to 55–80 ms), her move to the talk layout draws a scaled picture of her each frame (up to 34–60 ms), and her composing takes up to 20 ms. On her face, `answer` measures her next redraw, not an answer: a touch there changes nothing on the board (ADR-008).

## 2026-12-12: Step 5, the panel's flush (changed with the owner)

- **The owner's question:** a core for drawing and another for her agent and the rest? Measured: the screen is on core 1 and her agent and Wi-Fi on core 0 already, and both cores were mostly idle at the worst moments (12 page changes in 5 s: core 1 89 % idle, core 0 99 %; her talking with the demo running: 65 % and 76 %). A page change used about 7.5 ms of CPU and took up to 54 ms: the screen's task was waiting, not working, so a core of its own would not shorten it. Step 5 became the flush (the README's section 3 says so).
- **Where a page change's 55 ms went** (her agent off, 10 page changes, from LVGL's flush events now counted in `/stats`): about 33 ms inside the flush callback, in 17 pieces (each piece copied into the staging buffers and sent, the callback returning only once the bus had all but its last strip; the panel's bus measured at 159–183 ns a pixel, about 22 ms for the whole screen at 40 MHz), about 22 ms drawing, and drawing and sending took turns. LVGL had no wait callback: it would have spun while a piece was sent.
- **Done** (`main/board/display_flush.c`): the flush runs on its own task on core 0, at the screen's priority; LVGL hands it a piece and draws the next into its other buffer meanwhile, and before it reuses a buffer it waits blocked (`lv_display_set_flush_wait_cb`) until the panel has it. 3 KB of internal RAM (1.3 KB used); the least internal RAM free since start 41 KB.
- **On the unit:** a page change at most 36 ms (56), the screen's longest stretch 29 ms (49); LVGL waits 4.6 ms a page change for the panel, so the bus is no longer the limit and its clock stays at 40 MHz (a faster one is untried on this panel and unneeded). The tap measure: pages 2 / 56 ms to read a touch, answered 9 / 21 ms, the longest stretch 58 ms under load; her face 3 / 59 ms to read a touch, the longest stretch 73 ms (95), refreshes at most 45 ms (61), 524 stretches over 20 ms (708).

## 2026-12-12: Step 6, her storage's gate

- **Done:** her storage counts its changes in progress (`plat_writing`, in `harness/platform/esp/plat_esp.c`): each of the harness's appends, writes, removals and renames (`harness/core/util.c`), her settings' write (`her.c`), and an upload's last step (`PUT /file`, putting the file in its place). Going down, `plat_writes_stop` holds any new change and waits for those in progress, at most 2 s. Every restart goes through it by itself (an ESP-IDF shutdown handler, registered when her storage is mounted): the restart page, the menu's Restart, a firmware upload, Forget network, the firmware check's fallback. Power off, by the menu or a low battery, calls it on the power task before the chip cuts the power (`power_before_off`, wired in `app.c`).
- **A file replaced in one step:** a whole-file write was "write it beside, remove the old, rename the new", which left no file between the removal and the rename. LittleFS renames over a file in one step (`lfs_rename`), so the removal is gone, here and in her settings' write and in an upload (on the computer, `MoveFileEx` with replace).
- **The last restart's wait is told at the next start** (kept in RTC memory, which a restart keeps): "The last restart waited N ms for her storage".
- **On the unit:** 17 restarts at random moments of her turns came back, each having waited 0–49 ms: a change on LittleFS takes milliseconds, so a restart rarely meets one. A test build (not kept) made each change last 1.5 s: four restarts the moment her reply showed waited 959–1099 ms each, then restarted; afterwards every JSON file on her storage (her transcripts, state, settings) read whole.
- **The flash chip (section 6):** decided earlier in this ADR: auto-suspend does not support this chip (`ef4018`); her storage moved to LittleFS (4–8 erases a turn, from 54–76) and her face pack into PSRAM, so an erase no longer stops the screen. Her compaction runs on her task, already the lowest priority.
- **Power off during her turn** (pressed on the menu through the remote control's finger while she was thinking; the owner started the unit again): it started from power-on with her storage mounted as it was, every JSON file read whole, and she went on, reading her memory to answer. The wait itself was not seen (the log went with the power; it logs "Her storage is still after N ms" now); it is the same as a restart's.
- **`DELETE /file?path=`** on the remote control (behind the same gate), to remove a file from her storage: with the owner's word it removed `claude_chan/memories/rounds.md`, notes Claude-chan kept of the load tests' "Round N" messages (26 KB, read into every turn of hers).

## 2026-12-12: Step 7, questions she asks

- **Done:** a questions service (`main/services/questions.c`, its own small task, its stack in PSRAM): up to four open, one on the screen at a time in the order asked, each 10–600 s (60 if not said). With answers to choose, her own choice among them is needed (the owner's addition): it is marked (orange, the others grey), and stands if nobody answers in time. Asking returns at once; an answer or the end of its time is an event in her feed: "someone answered your question "…" on the screen: …" (or "in a browser", "over the network"), "no answer to your question "…" in 30 s: your own choice stands, tea", with "(the menu or your settings were on the screen the whole time)" when it never showed. The first answer wins; a later one, or one that is not among its answers, is refused.
- **On the screen** (`main/ui/views/question_card.c`): a white card at the bottom, on its own plane over her face (her face composes nothing under it but its rounded corners), her question in her speech's font, its answers as buttons (two a row in landscape), a bar along its foot counting down; for a typed answer, where to give it (`<unit>.local/chat`). It waits behind the menu and her settings, and shows when they close.
- **Over the network** (`main/tools/remote_http.c`): `POST /ask` (another agent asks the same way, the answer in `/events`), `GET /questions`, `POST /answer?id=`; the chat page shows the open questions with their buttons, her choice marked, or a box for a typed answer, and the bar.
- **Her tool `ask`** (`harness/core/tools.c`, only where the device has a screen: `ui.ask`): question, answers, default, seconds. She is told when her settings open and close on the screen (section 5).
- **Found on the way:** her task did not start on the first build of this step ("Can't start her task"): her 32 KB stack was taken from the heap at start and needs one free block that large, and this step's new allocations at start left none. Her stack is now kept for her when the firmware is built (`xTaskCreateStaticPinnedToCore`), so nothing at start can take it; the questions task and the new web buffers are in PSRAM. Events showed UTC times while she was not running (her time zone is set when she starts): for the audit before closing.
- **On the unit:** she asked by herself when asked to (in Chinese, three answers, tea hers); while the card was up she answered another message ("56"); the owner tapped an answer on the screen and she heard it and answered it. Over the network: an answer in a browser (Chinese), a wrong answer and a second answer refused, a fifth question refused, 10 s with no answer ("your own choice stands"), a question asked with her settings open shown when they closed, one never shown so told, a typed answer, four answers in landscape, taps on each button of a three-answer card landing on it. Her face composed 3 % of the screen a frame with a four-answer card up, 5 % without, the demo running.
- **Seen, not changed:** in landscape a card with four answers covers most of her face, and a card covers her speech bubble while both show.

## 2026-12-12: Audit, what is fixed that a user should be able to set (the owner's request)

Searched: the settings table (`main/app/settings.c`), her harness's settings (`harness/core/util.c`, `settings_load`), the connection (`harness/core/http.c`, `harness/platform/esp/plat_esp.c`), every name, address and number in `main/` that reaches the outside or the user.

| What is fixed | Where | What it costs a user | Proposed |
|---|---|---|---|
| Her engine is reached by plain HTTP only, at a host and port; the path (`/v1/messages`) and an API key are read from her settings file but are on no page, and there is no TLS | `http.c` (`plat_tcp_connect`), settings table: host, port, model | Only an engine on the local network: no Anthropic, no DeepSeek, nothing behind HTTPS or a key | One "Engine URL" setting (`http://…` or `https://…`, host, port and path together) and an "API key" (written, never shown back: "set" or "not set"); TLS on the unit through ESP-IDF's esp-tls with its certificate bundle (mbedTLS is already in PSRAM, the bundle already built in). The engine must speak Anthropic's Messages API, as now (Anthropic's own, DeepSeek's Anthropic endpoint, the local one). Her "context window" on the page too: a cloud model's differs from the local one's (200 k against 262 k), and compaction is sized from it |
| The unit's time zone is in her engine's settings file and set only when her task starts | `her.c`, `read_settings` | When she does not start (seen in step 7), every clock on the unit is UTC: events, the log | A unit setting in NVS, set at start before anything reads the clock; the page's choice unchanged |
| The screen's brightness, 70 % | `app_cfg.h`, `DISPLAY_BRIGHTNESS_PCT` | Too bright at night, too dim in sun, and no way to change it | A Screen setting, stored in NVS |
| The time server, `pool.ntp.org` | `her.c` | A network that blocks it leaves her without the time | The network's own time server first (DHCP gives it), the pool after; no setting |
| Her face does not follow her character: choosing DeepSeek-chan on the page keeps Claude-chan's face until a face is uploaded from a computer; the `face` partition holds one pack (4.9 MB, a pack 3.8 MB) | settings table, `her.character` | The page offers a change it only half makes | The page says so when the face on the unit is another girl's; two faces on the unit would need a new partition layout, not proposed |

Rightly fixed, not proposed: her engine's tuning (`max_tokens`, `budget`, `compact_ratio`, `quiet_s`, `tool_steps`, her memory and storage caps: per model, for whoever tunes her, in her settings file); her built-in characters (a new one is a file uploaded to her storage); the unit's network name and its set-up code (made from the chip and new at each set-up); the power and screen-turning choices (already settings).

Not a string but fixed, for the owner to know: the remote control has no password. Anyone on the network can read her memory and transcripts, change her settings and upload firmware.

## 2026-12-12: Closing checks

Against "How the unit shows it works", on the unit with her agent on and Claude-chan's face, portrait:

| Mark | Measured | |
|---|---|---|
| A tap answered on the panel within 50 ms every time over 5 minutes | Pages: 340 taps, all answered, at most 20 ms (9 on average). Her face: a touch read within 69 ms at most (3 on average); a touch there changes nothing on the board (ADR-008), it reaches her agent as an event | Met |
| The screen's task never more than 20 ms without reading input | 39 ms at most on the pages (341 stretches over 20 ms in 5 minutes, about one a page change); 83 ms on her face (1,809), her move to and from the talk layout and her composing | Not met |
| With a page open, her agent's changes compose nothing; she is whole the moment it closes | Step 4: nothing composed with a page open; screenshots whole after it closes, the screen turned under it included | Met |
| A card: she is composed only outside it | 3 % of the screen a frame with a four-answer card up, 5 % without (step 7) | Met |
| No task but the screen's takes LVGL's lock | `screen_lock_takers` empty after every check, these runs included | Met |
| Her questions: answered on the screen, in a browser, unanswered, asked behind the menu, a message answered meanwhile | Step 7, each on the unit | Met |
| Power off during her compaction: she waits, then powers off; her files whole | Done during her turn rather than her compaction (step 6): her files whole after | Met (her turn) |

What keeps the screen's task busy past 20 ms is LVGL drawing a whole page in one refresh (36–40 ms, the panel no longer the limit, step 5), the scaled picture of her each frame of her move to the talk layout (up to 34–60 ms), and her composing (up to 20 ms). Splitting a full-screen draw over several refreshes would show half a page for a frame; worth looking at again only if a tap is felt late.
