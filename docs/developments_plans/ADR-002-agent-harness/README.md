# ADR-002: An agent harness in C: Claude-chan, first on the computer

**Status: Built** (2026-12-10). Approved by the owner on 2026-12-10. Built and measured on the computer; see [progress.md](progress.md). The owner's chat with her moved to the unit, in [ADR-003](../ADR-003-harness-on-the-unit/README.md). Step 2 of the plan in [ADR-001](../ADR-001-xiaoman-face/README.md).

## What we want

A full agent harness that can run on the ESP32-S3 itself: the girl's character, her reasoning, a fixed set of tools, a conversation that can grow to the model's whole context, compaction, and a memory that survives restarts, which she can search. An experiment: a modern harness design, done in plain C on a microcontroller. Claude-chan first.

This ADR builds the harness on the computer, as a proof of concept, and measures it. Moving it onto the unit is a later ADR.

## The owner's direction (2026-12-10)

- **Plain C or C++.**
- **A fixed set of tools**, with the ideas of Asuna's harness (`C:\workspace\asuna_cognition_core_v2`), built to reuse the prompt cache as much as possible.
- **Up to 1M tokens of context.**
- **A memory in flash**, with recall.
- **No subagents.**
- **Automatic compaction after a quiet time**, as Asuna's harness does.
- **The whole of the unit's flash and PSRAM** may be used; no second firmware slot is needed.
- **The proof of concept runs on the computer.** The harness need not be tested on the ESP32 until its scaffolding is built and benchmarked.
- **The proof of concept uses the local inference engine on this computer, port 1919.**
- **Claude-chan is the girl the harness is tested with.**
- **Proof of concept first, functional features later.**
- **Taking pictures needs no permission in this project**, on the local model or the APIs (2026-12-10). (Changed 2026-12-24: a camera needs a permission, ADR-015.)

## What we know

**The local engine** (probed 2026-12-10): `http://127.0.0.1:1919`, the "strata" service, model `qwen38-next-uncensored-strata-vision`, 262,144 tokens of context, one slot, text and images.
- It answers Anthropic's Messages API at `POST /v1/messages`, as well as the OpenAI shape.
- Tools come back as `tool_use` blocks with `stop_reason: tool_use`.
- Streaming uses Anthropic's events (`message_start`, `content_block_delta` with `text_delta`, `message_delta`), with `: keep-alive` comment lines.
- Replies report `cache_creation_input_tokens` and `cache_read_input_tokens`.
- It accepts `cache_control` on the system prompt.
- Thinking streams as `thinking_delta`, with an empty signature; a tool call's input streams as `input_json_delta`.
- It takes her thinking and tool calls back when the conversation is sent again, and a `role: "system"` message inside the conversation.
- A second identical request read 1,113 of its 1,120 tokens from the cache.

**The Claude API** (the API reference bundled with Claude Code, 2026-12-10):
- **Models:** Claude Opus 5.5 (`claude-opus-5-5`, $4 / $20 a million tokens in / out, cache reads $0.20) and Claude Sonnet 5.5 (`claude-sonnet-5-5`, $2 / $10, cache reads $0.10) have 1M tokens of context and 128K of output. Thinking is on and is passed back unchanged.
- **The prompt cache** matches a prefix: any changed byte invalidates everything after it.
  - The order is tools, then the system prompt, then the messages.
  - At most 4 breakpoints. The minimum length is 512 tokens on these models.
  - An entry lives 5 minutes from the start of the last request that read or wrote it, or 1 hour at twice the write price. A write costs 1.25 times the input price.
  - A request with `max_tokens: 0` refreshes an entry without generating anything.
- **Changing things later in a conversation:**
  - A `role: "system"` message inside the messages carries changing context without touching the cached prefix (Opus 5.5 and Sonnet 5.5, no beta header).
  - Changing the tools or the model rebuilds the whole cache.
- **Message threads** (beta `message-threads-2026-08-12`): the API keeps the conversation for about 5 minutes after the last reply, and each request sends only the new messages.
  - The thread is append-only and best-effort. When it has gone, a 404 `thread_not_found` asks for the whole conversation again in a new thread.
  - Not combined with the API's own compaction or context editing.
  - Not eligible for zero data retention.
- **The API's own compaction** (beta) runs on Opus 5.5, not Sonnet 5.5, and not with threads. Compaction in the harness's own code works with every model and with threads.
- **Server tools:** web search and web fetch (`web_search_20260318`, `web_fetch_20260318`) run on Anthropic's side. On the local engine they don't exist.
- **Anthropic's memory tool** is a client tool on a `/memories` directory, with the commands `view`, `create`, `str_replace`, `insert`, `delete` and `rename`. The exact type name comes from its docs page when it is built.

What a turn costs on Claude, from those prices, for a conversation of a given size:

| Conversation | Turn with the cache warm | Turn after the cache has lapsed | Kept warm while quiet |
|---|---|---|---|
| 150K tokens | Opus about $0.03, Sonnet about $0.015 | Opus about $0.75, Sonnet about $0.38 | Opus about $0.40 an hour |
| 1M tokens | Opus about $0.20, Sonnet about $0.10 | Opus about $5, Sonnet about $2.50 | Opus about $2.70 an hour |

**Asuna's harness** (read 2026-12-10, its `docs/articles/maximize-cache-hit-by-design.md` and ADRs):
- **The tools:** one fixed list per conversation, always in the same order. A call not allowed now is refused with the rule spelled out, so the list never changes. Related actions are folded into one tool with an `op` field. A tool is kept only if it does what nothing else can.
- **The cached prefix:** no clock, mood or state in the system prompt. Changing context goes at the end of the newest message, and history is never edited. 93% of input came from the cache overall: 81% while the tool list was stable, 12% while it changed.
- **Compaction:** at the end of a turn past 0.70 of the window, the conversation is summarized and her last turn kept word for word (its ADR-094). Quiet conversations are compacted once their cache has lapsed anyway, after 10, 15 or 30 quiet minutes. The summary request reuses the conversation's model and settings so it reads the cache. A summary that is cut off or misses a section is refused, and no checkpoint is written.
- **Her reasoning:** native thinking, not a `think` tool. Asking Claude to write out its reasoning in a tool is refused (`reasoning_extraction`).

**The unit** (2026-12-10):
- **Flash:** 16 MB. The partitions are the two 4 MB firmware slots, her face (4.9 MB; the largest face is 2.93 MB) and about 3 MB unused below the first slot.
- **Memory:** with her face loaded, 2.8 MB of PSRAM and 142 KB of internal RAM are free.
- **No SD card.**

**This computer:** Visual Studio 2022 Build Tools (MSVC), CMake and Ninja from ESP-IDF's tools, and Ubuntu under WSL.

## What we will do (proposed)

**The harness is portable C** (C11), in `harness/`, in two layers:
- **The core:** the loop, requests, the stream reader, tools, compaction, memory and the transcript. It never calls the operating system.
- **A platform layer:** the network, storage, the clock, the log, and an allocator that keeps count.

The computer's platform layer is built with MSVC and CMake. The unit's comes with the device ADR. The core is the same code on both.

**One API, Anthropic's Messages API**, raw HTTP, since there is no SDK in C.
- The local engine and Claude differ only in their address, key, model and what each supports (threads, server tools, system messages inside the conversation). The harness reads these from its settings, not from tests at run time.
- The proof of concept talks plain HTTP to the local engine. TLS comes with Claude.

**Requests built for the cache:**
- **Fixed front:** the tools, fixed and in one order, then her character prompt, frozen. One breakpoint at its end.
- **The conversation:** append-only, with a breakpoint on its newest message.
- **Changing context** (the time, the device's state, memories she recalled) goes at the end of the conversation, in a `role: "system"` message (both engines take one; see progress.md).
- **Byte for byte:** every message is stored exactly as it was sent, so sending the conversation again (after a restart, or a lost thread) gives the same bytes, and the cache still hits.

**The conversation is never held in memory.** Each request streams it from storage, and each reply is read as a stream of events: text goes to the screen as it comes, and a tool call is gathered until it is whole. So the conversation's size is limited by storage, not RAM, which is how 1M tokens fits on a chip with 8 MB.

**A fixed set of tools:**

| Tool | What it does | Where |
|---|---|---|
| `face` | Her expression, where she looks | All |
| `device` | The time, the device's state | All |
| `memory` | Anthropic's memory commands, on her files in storage | All |
| `recall` | A keyword search over her memory files and past conversations, Chinese included (word pieces) | All |
| `web_search`, `web_fetch` | Anthropic's server tools | Claude only |
| The turret (move, take a picture) | Step 3; pictures need no permission in this project | Later |

Her words are her reply's text, shown in the bubble, so there is no `speak` tool.

**Compaction, in the harness's own code, the same with or without threads.** At the end of a turn it runs when:
- the conversation passes a share of its budget (0.70, as Asuna's); or
- she has been quiet for a set time and the conversation is longer than a small floor (so a short chat stays word for word).

The quiet time is a setting. For Claude it defaults to just under the cache's 5 minutes, so the summary request reads the cache instead of paying the whole conversation again. On the local engine it defaults to 10 minutes.

The same model and prefix write the summary to a fixed outline. A summary that is cut off or misses a section is refused. A new conversation starts from the summary and her last turn word for word. The old conversation is kept in storage, where `recall` can still find it.

**The budget:** the conversation's ceiling is a setting, up to the model's window: 1M on Claude, 262K on the local engine.

**Her memory:** her files (Anthropic's memory commands) and her past conversations, in storage. Recall is by keywords; no embeddings on the device. At the start of a conversation, the list of her memory files goes into the first message, not the system prompt.

**Her character:** Claude-chan's prompt, written from her voice in the Open Weapon Mount Computer's user manual (its `claude_*` pages), frozen.

**Talking to her in the proof of concept:** a command line chat on the computer, `harness chat`, that shows her reply as it streams and her face as text (`[face: happy, looking left]`).

**Measured on the computer, for the device ADR:**
- the most memory the harness uses at once;
- the bytes of each request and of the transcript;
- the bytes written to storage per turn;
- the harness's own time per turn;
- the time to the first token;
- the share of each turn read from the cache.

The allocator and storage are capped at the unit's budgets, so a run that fits on the computer fits on the unit.

## For later ADRs

- **The Claude API:** TLS, message threads, web search, Opus 5.5 or Sonnet 5.5 for Claude-chan. This spends the owner's money, so it starts on the owner's word.
- **The unit:**
  - the platform layer on ESP-IDF, with the harness's storage in flash;
  - her text in the bubble;
  - chat over Wi-Fi;
  - the partition plan. Without a second firmware slot, firmware can no longer be updated over Wi-Fi, so the owner chooses between that and two 3 MB slots.
- **Xiaoman and DeepSeek-chan:** their engines and prompts.

## How it shows it works

On this computer, against the local engine, with Claude-chan's character:
1. **Chat:** 20 turns of chat. Her replies stream, and `face`, `device`, `memory` and `recall` each make at least one round trip.
2. **The cache:** from the third turn on, at least 80% of each turn's input is read from the cache, by the engine's `usage`.
3. **Compaction:** one by size and one by quiet time each run, and the chat goes on from the summary. A summary cut off on purpose is refused.
4. **Memory:** something she writes to memory survives a restart of the harness, and she finds it in a new conversation.
5. **Sending again:** after a restart, the conversation is sent again from storage byte for byte, and the turn reads the cache.
6. **Within budget:** the harness stays within the unit's memory and storage budgets, and every number in the list above is recorded in `progress.md`.
