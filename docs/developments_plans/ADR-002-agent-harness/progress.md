# ADR-002: progress

## Built (2026-12-10)

The harness, in plain C11, in `harness/`:

- **The core** (`harness/core/`), which reaches the system only through `harness/platform/plat.h` and the C library's file functions:
  - `agent.c`: her turns, the transcript, the requests, compaction.
  - `http.c`: one request per connection, the body sent in pieces.
  - `tools.c`: the fixed list of tools.
  - `memory.c`: Anthropic's memory commands on `/memories`.
  - `recall.c`: the keyword search.
  - `util.c`: counted memory, buffers, a JSON reader, storage, settings.
- **The computer's layer** (`harness/platform/host/`): Windows sockets and files.
- **The chat** (`harness/host/main.c`): `harness chat`, typed or piped, with `/compact`, `/status`, `/wait SECONDS` and `/quit`.
- **Her character** (`harness/characters/claude_chan.md`) and **the engine's settings** (`harness/settings/local.json`).
- **The build:** `harness/build.ps1` builds `harness/build/harness.exe` with MSVC, and ESP-IDF's CMake and Ninja.

How it works, as built:

- **The transcript** is `conv/NNNNNN.jsonl` in the data folder: one message per line, as sent, each line after the first starting with `,`.
  - A request is the fixed front, then the file, then the messages not yet in it, then `]}`, streamed from storage.
  - A reply is stored only once it is complete, so the file never holds half an exchange.
- **The fixed front:** the model and settings, the tools and her prompt, with a breakpoint at the end of her prompt and a top-level `cache_control` for the newest message.
- **The device's context:**
  - Each turn starts with a `role: "system"` message: "[device] The time: …".
  - The first message of a conversation also carries the summary it continues, her last exchange word for word, and the list of her memory files.
  - Both engines take a system message inside the conversation, so there is one form, not two: the "marked text block" of the ADR wasn't needed.
- **Compaction** runs at the end of a turn past 0.70 of the budget, or after `quiet_s` of quiet when the conversation is past `quiet_floor` (also when the harness starts after a quiet time).
  - The same model writes a summary under four fixed headings. One that is cut off, misses a heading or calls a tool is refused.
  - The old transcript stays, for `recall`.
- **After a restart:** a transcript that ends in her tool call, with no result, gets a "Not run: the device restarted" result.

## Measured (2026-12-10, against the local engine)

The six checks of the ADR:

| Check | Result |
|---|---|
| 1. Chat | 27 turns over seven runs. Her replies streamed, and `face`, `device`, `memory` and `recall` each made round trips: her face changed with her mood; she wrote her owner's facts and a Chinese note to memory; `recall` found the Chinese note by "东京" and her own words from a compacted conversation. |
| 2. The cache | Every request after the first of a conversation read 87 to 99% of its input from the cache (95% or more on most). The first request of a new conversation read 0%: see the engine, below. |
| 3. Compaction | Six compactions: one after quiet, four by size, one asked for. The chat went on from each summary; after five compactions in a row she still knew her owner's cat, whisky and trip. A summary cut off on purpose (`max_tokens` 150) was refused, and the conversation went on as it was. |
| 4. Memory | She wrote her owner's facts in the first conversation; after a compaction and a restart she read them back from `/memories` in the next one, and kept them through four more compactions. |
| 5. Sending again | After a restart, the first request read 97% from the cache (2.4K tokens) and 99% (101K tokens): the transcript went out byte for byte. |
| 6. Within budget | Memory capped at 1 MB, storage at 8 MB. All the numbers below. |

The numbers, over the 50 requests recorded:

| | Small conversations (up to 16 KB) | One conversation of 101K tokens (600 KB) |
|---|---|---|
| Request | 5 to 22 KB | 594 to 596 KB |
| The harness's memory, at most | 32 KB | 18 KB |
| Bytes written to storage per request | 0 to 4.5 KB | 0 to 1.3 KB |
| The harness's CPU per request | under 16 ms, the Windows clock's step, at most two steps | under 16 ms |
| First token | 0.1 to 0.4 s with the cache warm (1.0 s once); 1.2 to 1.4 s for a new conversation | 0.2 to 0.4 s warm; 9.9 s with nothing cached |

**The harness's memory does not grow with the conversation:** 18 KB to send 596 KB.
- The first run of the large conversation peaked at 780 KB: at start the harness read the transcript's last 256 KB to look at its last message.
- Fixed: every reading of the transcript (that look, compaction's last exchange, `recall`) now goes through one reader that holds one line at a time.

**The local engine:**
- **What its cache keeps:** it reuses its cache only when its whole last prompt starts the new one. A new conversation, with the same tools and prompt but other messages, reads 0% (checked with a plain request: the same 800-token front, another message, 0 read).
  - So on this engine every compaction costs one uncached first request: 1.2 to 1.4 s at 2K tokens.
  - Claude caches up to a breakpoint, so there the front would be read from the cache.
- **Speed:** about 100K tokens are read in under 10 s.

**Her use of the tools:**
- She once gave the memory tool a path without `/memories`. The refusal said why, and she called it again correctly.
- Asked about the Open Weapon Mount Computer, she searched her memory, found nothing, and said so instead of inventing details.

**Her prompt:**
- The bubble's font has no emoji and no "♪" (checked in `main/fonts/`), so her prompt says so and keeps "~".
- The prompt plus the tools are about 1,400 tokens, over Claude's 512-token minimum for the cache.

## Closed

The six checks passed. The owner asked for the harness on the unit next (2026-12-10), so the owner's chat with her happens there, in ADR-003.
