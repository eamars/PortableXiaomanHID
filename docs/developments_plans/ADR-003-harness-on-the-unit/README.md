# ADR-003: The harness on the unit, driving her face

**Status: Built** (2026-12-10). Built and measured on the unit; see [progress.md](progress.md). Asked for by the owner on 2026-12-10 ("load it to ESP32 and connect the frontend to the LLM"). Follows [ADR-002](../ADR-002-agent-harness/README.md), the harness on the computer.

## What we want

Claude-chan's harness running on the unit itself, talking to the local engine over Wi-Fi, with her real face: her expressions and looks from her `face` tool, her words in the speech bubble. The owner talks to her from a browser.

## The owner's direction

- **The harness on the ESP32, connected to her face** (2026-12-10).
- From ADR-002: the whole of the unit's flash and PSRAM may be used; pictures need no permission in this project.
- From ADR-001: tests go over Wi-Fi first; USB for a new partition table.

## What we know (2026-12-10)

- **The engine is reachable from the network:** it listens on all addresses (0.0.0.0:1919). The computer's firewall already has an inbound rule that allows that Python, on the Public profile this network has.
- **The flash** has 2.9 MB free between the crash dump (ends at 0x32000) and the first firmware slot (0x320000). Both firmware slots and the face partition stay as they are.
- **The face code** takes an expression, a look with a hold time, and a text to type into the bubble. Any task may call it.
- **On the computer, the harness used at most 32 KB of memory,** and 18 KB to send a 600 KB conversation (ADR-002).

## What we do

- **Her storage:** a FAT file system (ESP-IDF's, with wear levelling) in the free 2.9 MB, as `harness`, mounted at `/h`.
  - `/h/settings.json` and her character, uploaded over Wi-Fi.
  - `/h/data`: her transcripts, memory files and state, as on the computer.
  - Only the partition table changes, once over USB. The firmware goes over Wi-Fi as before.
  - 2.9 MB holds roughly 800K tokens of transcript, more than the local engine's 262K window. A larger store for Claude's 1M is the Claude ADR's question.
- **The harness:**
  - The same core, built as a component (`components/harness/`).
  - Its ESP-IDF layer (`harness/platform/esp/`): lwIP sockets, the FAT files, PSRAM for its memory (capped at 1 MB), and the clock from NTP, with the time zone from its settings.
- **A service, `her`** (`main/services/her.c`), owns the harness in its own task:
  - It runs one message at a time and compacts after a quiet time.
  - It keeps a log of the chat for the browser.
  - **Her face during a turn:** "thinking" while she thinks; her `face` tool sets her expression and where she looks. When the turn ends she says her words in the bubble, and her face goes back to the expression she chose.
- **The remote control adds:**
  - `GET /chat`: a chat page.
  - `POST /chat`: send her a message, or `/compact`, `/status`, `/reload`.
  - `GET /chat/log?from=N`: the chat as it happens: her thinking, tools and words.
  - `GET` and `PUT /file?path=…`: files under `/h`, for her settings and for reading her transcripts.
- **`xh.py harness-setup`:**
  - Writes the unit's settings from `harness/settings/local.json`, with this computer's address on the network in place of 127.0.0.1, and a time zone given on its command line.
  - Uploads them with her character.
  - The address and the time zone never go into the repository.
- **`xh.py chat "text"`:** sends a message and prints the chat as it streams.

## How the unit shows it works

1. A message from the chat page gets her answer in the bubble, with her face changing as she chooses.
2. Memory and recall work on the unit, and her memory survives a restart of the unit.
3. Both kinds of compaction run on the unit.
4. The face stays smooth while she works: the display's numbers are no worse than without the harness, apart from the moments it writes to flash.
5. The harness's memory, its request sizes and its time per turn are recorded in `progress.md`.
