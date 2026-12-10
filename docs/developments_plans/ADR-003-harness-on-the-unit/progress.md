# ADR-003: progress

## Built (2026-12-10)

- **Her storage:**
  - The `harness` partition (FAT with wear levelling, 0x32000, 2.9 MB) in `partitions.csv`, written once over USB.
  - It formats itself at the first start, and is mounted at `/h`.
  - Her storage holds no more than the volume, whatever her settings say: `plat_volume_bytes`, 2,812 KB.
- **The harness on the unit:**
  - `components/harness/` builds the core from `harness/core/` with `harness/platform/esp/plat_esp.c`.
  - The service is `main/services/her.c`: her task, with 32 KB of stack in internal RAM, since it writes to flash. It owns her inbox, the chat log for the page (48 KB in PSRAM), and her face during a turn.
  - The clock comes from NTP, started again each time the unit gets its address.
- **The remote control:**
  - `GET /chat` (the page, `main/tools/chat_page.html`), `POST /chat`, `GET /chat/log`, and `GET` / `PUT /file`.
  - `xh.py harness-setup` and `xh.py chat`, and `xh.py file`.
- **Settings:** `sdkconfig.defaults.esp32s3` has long FAT names, 16 sockets, and FreeRTOS run-time statistics (for her CPU time per request).

## Measured (2026-12-10, the owner's test unit, against the engine on the computer over Wi-Fi)

| Check | Result |
|---|---|
| 1. Chat and face | From `xh.py chat` and the chat page: her thinking showed "thinking"; her `face` calls set surprised, happy, wink and shy, and her looks; her words were typed into the bubble with her mouth talking (screenshots `logs/her_chat_1.png`, `_2.png`). Chinese in the bubble: "晚安呀…". |
| 2. Memory and recall | She wrote "Mochi" to `/memories/owner.md`. After a firmware restart she listed and read it in a new conversation. `recall` found her own fun fact from a compacted conversation, with its time. |
| 3. Compaction | By size: three on the unit, with a test budget of 3,300 tokens. By quiet time: one at start, after the unit was quiet past `quiet_s` (60 s for the test) while restarting. One asked for. |
| 4. The face stays smooth | `xh.py measure`, the demo with the harness idle, against her answering three messages. The slowest refresh is the same: talking 18.0 ms against 17.8 ms, moving 43 ms against 42 ms. The averages rose only with the area redrawn (her longer replies): about 40 ms for a whole screen's worth either way. |
| 5. Numbers | Below. |

| | On the unit |
|---|---|
| The harness's memory, at most | 30 KB (PSRAM; cap 1 MB) |
| The harness's CPU per request | 6 to 25 ms; 43 to 60 ms for a compaction (it reads the transcript for the last exchange) |
| Request | 5 to 17 KB |
| First token | 0.1 to 0.7 s with the engine's cache warm; 1.4 to 1.6 s for a new conversation |
| Clock | set about 1 s after the unit has its address |
| Internal RAM | 105 KB free, 67 KB at the lowest since start (142 KB and 108 KB before her task) |
| Firmware | 2.67 MB, 33% of its slot free |

**Faults found and fixed on the unit:**
- **The clock stayed at 1970:** NTP started before the unit had an address and didn't try again. Now NTP starts again when the unit gets its address, and logs "Clock set".
- **`memory view /memories`, the folder itself, was refused:** the path check took the empty rest of the path for an empty name. The computer's tests never viewed the folder itself.
- **A quiet compaction that failed was tried again every 50 ms:** its condition stayed true. Now a failure starts another quiet time, in the core, so the computer's harness has the fix too. At start the unit also waits for Wi-Fi before the first one.
- **The chat page showed her thinking's later lines as her words:** each line of thinking is now marked.
- **Her storage reported the computer's 8 MB cap:** it now takes the volume's size.

**Seen, not changed:**
- **The test script, not the unit:** Git Bash turns "/status" into a Windows path; send commands from it with `MSYS_NO_PATHCONV=1`.
- **The engine and the bubble's limits:**
  - On this engine, a new conversation still starts with nothing from the cache (ADR-002).
  - She put an emoji in one reply, though her prompt says the bubble can't show them.
  - A reply longer than the bubble is typed past what it shows.

## Closed

The owner used her on the unit and called the proof of concept achieved (2026-12-10). The limits under "Seen, not changed" go to whichever ADR takes the harness further.
