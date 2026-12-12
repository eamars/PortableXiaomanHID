# ADR-011: Her engine anywhere, and the settings a user is missing

**Status: Built** (2026-12-12), closed by the owner after its checks (`progress.md`): her engine reached by URL over HTTPS with a key per engine; Anthropic's (Haiku 5.5, Sonnet 5.5) and DeepSeek's engines on the unit; a switch from the local engine to Anthropic's summed up by the local one; every failure of summing up through a stand-in engine on the computer and the unit, a restart part way included; real refusals declined and not kept; an answer when her engine gives none; her window, quiet time, thinking effort, brightness, time zone and time server set. Found on the way and changed from what this page first said: her `[device]` lines go as user messages on every engine. Covered by the stand-in only: a switch with the old engine turned off. Approved by the owner with the four recommendations (her key in NVS; Anthropic's and DeepSeek's engines checked with the owner's keys; the remote control's password left out; a conversation her engine keeps declining starts again by itself). From ADR-010's audit of what is fixed that a user should be able to set (its `progress.md`).

## What we want

Whoever holds the unit can run her on any engine that speaks Anthropic's Messages API: the local one on a computer at home, Anthropic's own, or DeepSeek's Anthropic endpoint, reached directly at its URL (no HTTP proxy). It is set on her settings pages, on the device or in a browser, with no developer's computer: the engine's address as one URL, its key, the model, how much the model can hold, how hard she thinks, and how long a quiet spell is before she sums up the conversation. The few other things the audit found fixed that a user would change (the screen's brightness, the time zone kept by the unit, the time server) are settings too, or no longer need one.

## The owner's direction (2026-12-12)

- The web settings page cannot set the URL of the API, so there is no way to run her on anything but the local engine: fix that.
- Audit the values fixed in the code or on flash that a user cannot reach, and propose the fixes before ADR-010 closed: this ADR carries them.
- The quiet time before her automatic compaction is fixed too, and the audit missed it: add it.
- What she does when her engine refuses: a 4xx, or Anthropic's refusal for reasoning extraction, which the owner can reproduce fairly easily. How to handle it is open: this ADR proposes it.
- Not thinking on or off, but thinking effort.
- Her compaction can fail too, by a refusal or anything else, above all when switching from a local uncensored model to an API, or when the context budget does not match: handle it carefully, and cover every failure mode.

## What we know (2026-12-12, checked in the code)

- **The connection is plain TCP** (`harness/core/http.c`, `http_open`: `plat_tcp_connect(host, port)`), so no HTTPS. Every cloud engine is HTTPS only.
- **A chunked answer is refused** (`http.c`, `http_response` returns -2 on `Transfer-Encoding: chunked`; its note: the local engine answers HTTP/1.0 without chunks, Claude's chunked answers "come with its ADR"). Anthropic's and DeepSeek's streams come chunked.
- **Her settings file already has `path` and `api_key`** (`harness/core/util.c`, `settings_load`; the key sent as `x-api-key`, beside `anthropic-version: 2023-06-01`, `agent.c`), but no page shows them; the pages have the engine's address, port and model (`main/app/settings.c`).
- **Her settings file is readable over the network** (`GET /file?path=settings.json`, and `xh.py backup`), and the remote control has no password: a key kept there is open to anyone on the network.
- **TLS on the unit is mostly paid for already:** mbedTLS allocates in PSRAM (`CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC`) with dynamic buffers, and ESP-IDF's certificate bundle is built in (`CONFIG_MBEDTLS_CERTIFICATE_BUNDLE`). Internal RAM free with everything running: 76 KB, 40 KB at the least since start. A handshake's time and memory on this unit are not measured.
- **Her automatic compaction after a quiet spell** (`quiet_s`, 600 s, once the conversation holds `quiet_floor`, 4,000 tokens: `agent.c`, `agent_quiet_left_s`) is in her settings file and on no page. ADR-010's audit missed it: it sorted her settings file by who edits it, and put this with her engine's tuning; the test is whether a user feels it, and one does (after ten quiet minutes she sums the conversation up and its detail is gone). By that test **how hard she thinks** is felt too: her speed and cost. Rechecked by that test and still for whoever tunes her: `max_tokens` and `tool_steps` (each says so in her chat when it is hit), `quiet_floor`, her memory and storage caps; and in the firmware, the low-battery shutdown (5 %, the battery's safety).
- **Her context window and budget** (`window`, `budget`, `compact_ratio`) size compaction; the local model's is 262 k, Claude's 200 k. A window larger than the model's makes the engine refuse a long conversation.
- **The time zone** is in her settings file and set only when her task starts (`main/services/her.c`, `read_settings`); when she did not start (ADR-010 step 7) every clock on the unit was UTC.
- **The screen's brightness** is fixed at 70 % (`main/app/app_cfg.h`, `DISPLAY_BRIGHTNESS_PCT`).
- **The time server** is fixed, `pool.ntp.org` (`her.c`).
- **Her face does not follow her character:** the `face` partition (4.9 MB) holds one pack (3.8 MB); choosing another character on the page keeps the face on the unit.

- **Her transcripts carry her engine's own thinking** (`agent.c`: thinking blocks with their `signature`, redacted thinking), sent back exactly as stored. An engine is expected to refuse thinking another engine wrote (not checked against each engine yet).
- **A certificate is checked against the date:** before the time server answers, the unit's clock is in 1970 and every HTTPS connection would fail.
- **What the request asks for** (`agent.c`): `stream`, `max_tokens`, `thinking: {"type":"adaptive"}`, her tools, cache markers. Whether Anthropic's current models and DeepSeek's Anthropic endpoint take each as sent is not checked: it is checked against their current documentation before building, not from memory.
- **Thinking, on Anthropic's current models** (checked 2026-12-12 in Anthropic's API reference, through the claude-api skill): it cannot be turned off on Claude Opus 5.5 (a 400); how hard the model thinks is `output_config.effort`: `low`, `medium`, `high`, `xhigh`, `max`, its default `medium` on Claude Opus 5.5 and Claude Haiku 5.5 and `high` on the others. What the model thought comes back empty unless asked for (`thinking.display: "summarized"`): her chat page's thinking lines would be blank. Whether the local engine and DeepSeek's endpoint take `output_config` and `display` is not checked.
- **How an engine refuses** (the same reference): a declined request is **not** an error but HTTP 200 with `stop_reason: "refusal"` and `stop_details` (`category`: `reasoning_extraction`, `cyber`, `bio`, `frontier_llm`, `general_harms`, or none; `explanation`, not always there), before any output or part way through it (what came before is to be thrown away). `reasoning_extraction` is a request for the model's own reasoning in its reply's text; the reference's advice is to read the summarized thinking blocks instead. Errors are 4xx and 5xx with `{"type":"error","error":{"type":…,"message":…}}`: 400 `invalid_request_error` (a field the engine does not take, or edited history with thinking: "Invalid signature in thinking block"), 401 `authentication_error`, 402 `billing_error`, 403 `permission_error`, 404 `not_found_error` (the model), 413 `request_too_large`, 429 `rate_limit_error` (with `retry-after`), 500 `api_error`, 504 `timeout_error`, 529 `overloaded_error`. Thinking blocks another Claude model wrote are dropped by the API, not refused; blocks a non-Anthropic engine wrote (the local one's) are not covered: to measure.
- **What the harness does with them today** (`agent.c`, `turn`): a refusal is a note "she declined (refusal)", an error a note "HTTP 400: …" with the body; her message is taken back if it was the turn's first request, so her conversation does not keep it. Part way through her tools, the turn ends and the tool results waiting to be sent go with her next message: if they were what was declined, every message after is declined too. `stop_details` is not read.

- **How she sums up today** (`agent.c`, `agent_compact`): one request to her engine, the whole conversation as sent and an instruction (a `role: "system"` message) to sum it up under four headings; the summary is checked for the headings and written to `carry.txt`, and the next conversation starts from it. If anything fails ("summary refused: …"), "the conversation goes on as it is". It is tried after a turn once her conversation passes its threshold (`threshold`: her budget times her ratio, or her window less `max_tokens` less 8 k), and when she has been quiet. Nothing checks before a request that it will fit. So a conversation whose summing up keeps failing grows past her engine's window; then every turn fails as too long, and so does every summing up, which sends the same conversation: she is stuck for good.
- **Her conversation carries `role: "system"` messages** (her context line at each turn, the summing-up instruction). Anthropic's current models take them; Claude Sonnet 5 and older models refuse them with a 400 ("role 'system' is not supported on this model"); DeepSeek's endpoint is not checked.
- **Her token count is her engine's own** (the last answer's `usage`): another engine's tokenizer counts the same conversation differently (Anthropic's newer one up to 1.35 times the older), so a count from one engine says little about another's limit.
- **Her old conversations stay on her storage** when she sums up (`conv/000017.jsonl`, …), and `recall` searches them: a summary that loses detail does not lose the transcript.

## What we do

1. **One URL for her engine.** "Engine URL" replaces "Engine address" and "Engine port" on her pages: `http://` or `https://`, host, port and path in one (`https://api.anthropic.com/v1/messages`, `http://<computer>:1919/v1/messages`). Her settings file keeps `host`, `port` and `path` as now, written from the URL, so a file of an older firmware still works. A URL that is not one is refused on the page with why.
2. **HTTPS.** The platform's connection gains TLS (`plat.h`: a connection opened with or without it; `plat_esp.c` through esp-tls with the certificate bundle; the computer's harness stays plain, for the local engine). The harness reads chunked answers.
3. **Her engine's key**, on her pages: written, never shown back ("set" or "not set", and a way to clear it). Kept in NVS, not in her settings file, so `GET /file` and a backup never carry it. Typed by the owner: an agent does not type keys.
4. **Her context window** on her pages (a number, in tokens), with her budget following it as now. **Her quiet time** before she sums up the conversation, in minutes, or never (only when asked, or when it is full). **Her thinking effort:** the engine's own default (nothing sent: safe for any engine), or low, medium, high, xhigh, max (sent as `output_config.effort`); her thinking stays asked for as now (`adaptive`), with `display: "summarized"` so her chat page shows it, if her engine takes it.
5. **The time zone, the unit's:** kept in NVS and set at start before anything reads the clock; the page's choice stays as it is. Her settings file's `tz` is taken once into NVS on the first start of this firmware.
6. **The screen's brightness:** a Screen setting (30 to 100 %), kept in NVS.
7. **The time server:** the one the network gives (DHCP) first, `pool.ntp.org` after; no setting.
8. **A change of engine starts a new conversation:** the old one is summed up as a compaction sums it up (by the engine it was held with, while it still answers; else her last summary carries over), and the new engine starts from that. Her transcripts are never edited.
9. **HTTPS waits for the clock:** her first turn after a start waits for the time (a minute at most), and her chat says so ("waiting for the time before reaching her engine"), then why, if it never comes.
10. **When her engine refuses**, by what it means, never sending the same request again unchanged:
    - **Declined** (`refusal`): what it declined is not kept. Her message is taken back, as now; part way through her tools, the tool result waiting to be sent goes as an error result instead ("declined by your engine's check"), so her conversation goes on. Her chat says it in words with the category ("her engine declined that message: it asked for her hidden reasoning; it is not kept"), and she is told at her next turn that her engine declined something, without its words. No retry on another model: a reasoning-extraction decline is a request to change, not a model to change (Anthropic's server-side fallbacks are its own beta and are left out).
    - **Try again by itself:** 429 (after `retry-after`), 500, 504, 529, a broken connection: her message waits, she tries again (three times, waiting longer each), and her chat says "her engine is busy: trying again in N s".
    - **Needs the user:** 401, 402, 403, 404: her message is taken back; her chat and her status say what to change, in words ("her engine refused the key: set it on her Her page", "no credit on her engine's account", "her engine has no model called …").
    - **Needs her conversation changed:** 413 or her conversation too long: she sums it up and sends again, once. A 400 about thinking blocks from another engine or conversation: she starts a new conversation from a summary (as 8). Any other 400: a field the engine does not take; her chat shows the engine's message, and the setting that sent it (her thinking effort, most likely) is the user's to change.
    - The engine's own message is always shown after the words, for whoever reads further.
11. **Her character and her face:** her character's page says so when the face on the unit is another girl's ("her face stays Claude-chan's until hers is uploaded").

### Summing up, and every way it can fail

Rules: her transcripts are never edited; a conversation that must end always ends, with or without her engine; nothing is lost (her old transcripts stay, and `recall` finds them); a summing up she may do is never forced.

**When she must start a new conversation, and when she may.** She *may* when she has been quiet, when asked, and past her soft threshold (her budget times her ratio): a failure there leaves the conversation as it is, to try again later. She *must* when the next request would not fit her engine (her conversation's size, as her engine last counted it or, until it has, estimated from its bytes on the safe side, plus `max_tokens` and a margin, over her window), checked **before each request**, not only after a turn; when her engine says the conversation is too long; when her engine changes (8); when her window is set below what she holds; and when her engine cannot read her conversation's form (a 400 about thinking blocks, or about `system` messages).

**The ladder.** Each step stands on its own, so a step's failure never blocks the next:

1. **Her engine sums up the conversation as it is** (as now: cached, cheap, in her own voice).
2. **Her engine sums up its words:** one request holding the conversation as plain text (who said what, her replies, her tools' results cut short; no thinking blocks, no tool blocks, no `system` messages), with her last summary first. It reads the same on any engine and in any form, and is smaller. If it still does not fit, her last summary and the newest part of the conversation that fits: a summary rolled forward.
3. **The engine that held the conversation sums it up**, if another engine did and still answers. A change of engine sums up with the old engine *before* the new one is used (8), so this is mostly that step.
4. **No engine:** her last summary, then her last exchanges word for word, as many as fit, then a line: this conversation could not be summed up; its transcript is on her storage, and `recall` finds it. It needs no engine and always succeeds.

A summary is held to a size every engine takes (at most an eighth of her window), so a new conversation starts well inside the smallest one.

**Each failure, and what she does:**

| What fails | Its kind | What she does |
|---|---|---|
| Her engine cannot be reached, 429, 500, 504, 529, a broken connection | passes | A summing up she may do waits for the next quiet time, at most once per turn after that (never a second full request after every turn). One she must do waits with her message for her engine (no turn can run without it anyway) |
| 401, 402, 403, 404 | the user's | Her chat says what to change; she does not try again until her settings change |
| Declined (`refusal`, any category) | this engine will not read it | Step 2 (the plain text, without the thinking a local model wrote, may pass); declined again: step 3 if another engine held it, else step 4. Her chat names the category |
| Too long: a 400 or 413 saying so, or it would not fit | size | Step 2, rolled forward to fit; else step 4 |
| A 400 about thinking blocks, or about `system` messages | form | Step 2: the plain text has neither |
| A summary without its four headings, cut off at `max_tokens`, a tool call, empty | output | Step 1 once more; then step 2; then step 4 |
| A restart or power off while she sums up | interrupted | The summary is written beside and put in place in one rename (ADR-010), and her conversation's number moves only after it: a restart finds the old conversation whole and sums it up again |
| Her storage full | storage | Her chat says her storage is full; nothing is removed by itself |

**A conversation her engine keeps declining.** Two declines in a row for different messages mean the conversation, not the message, is what is declined: she starts a new one by the ladder from step 2. If the new conversation's first message is declined too, what it carried is: she starts again without the summary (her memory files only), the summary kept in a file of its own, and her chat says so. If that is declined as well, her memory files or her character are what is declined: her chat says so plainly, for the user; nothing of her memory is removed by itself.

**Her conversation's form for her engine.** Her `[device]` lines go as user messages, on every engine; nothing is sent as a `system` message. A conversation stored with `system` messages (before this) that an engine refuses is summed up from its words.

*Found on Anthropic's engine (2026-12-12), against what this page first said:* a conversation may not begin with a `system` message, and a `system` message is taken only right after a user message, never after her reply. Her `[device]` lines come after her reply, so Anthropic never takes them as `system` messages. Learning that by a refusal (built first) cost a refused request and an HTTP 400 in her chat for every character and every engine; the user form works on all of them.

**What she shows.** Her status and chat say how her last summing up went: "summed up at 14:02 (her own words)", "summed up from the conversation's words: her engine declined it as it was", "could not be summed up: carried her last summary and the last exchanges".

Order: 1–3 with 9 and 10 (the engine reached by URL over HTTPS, checked on the unit), then summing up and its failures with 8 (changing engine), then 4, then 5–7 and 11, each ending on the unit.

## How the unit shows it works

- Set from the browser page alone (the owner types the key): she talks through Anthropic's API, then through DeepSeek's Anthropic endpoint, then back on the local engine by its URL, each a turn with her tools and her thinking; each change starts a new conversation that knows what the last one held; the handshake's time and the least internal RAM free are recorded.
- A wrong key: her chat says her engine refused the key.
- The owner's reproduction of a reasoning-extraction refusal: her chat says it was declined and why, her conversation does not keep it, and her next message is answered; the same with the declined request part way through her tools.
- Her thinking effort set to low and to max on Anthropic's engine: the request carries it and she answers; on the local engine, the engine's default sends nothing.
- Started with no time server answering: her chat says she waits for the time, and she talks once it comes.
- Her quiet time set to 2 minutes: she sums up after 2 quiet minutes; set to never: she does not.
- **Every failure in the table, made on purpose:** a stand-in engine on the computer (a small script answering as Anthropic's API does) answers her summing up with each failure in turn (unreachable, 429 then success, 401, a decline before output and part way through, too long, a 400 about thinking blocks, a 400 about `system` messages, a summary without its headings, one cut off), first with her harness on the computer (fast), then with the unit; each ends as the table says, and the unit is restarted once part way through a summing up. A conversation pushed past its window ends in a new one by step 4 with the stand-in refusing everything.
- **The real case:** a conversation with the local uncensored model, long enough to be summed up, switched to Anthropic's engine: it is summed up by the local engine first and she goes on; then the same with the local engine switched off before the change, so the ladder runs on Anthropic's engine. Her window set below what she holds: her next message starts a new conversation first.
- `GET /file?path=settings.json` and a backup carry no key; the page says "set".
- Restarted with her agent off, the unit's clocks are local.
- The brightness changed on the device holds across a restart.

## Decisions for the owner

1. **The key kept in NVS** (recommended), away from her storage and the remote control's file reads; the cost: a backup does not carry it, and it is typed again on a new unit. The other way, in her settings file, is open to anyone on the network while the remote control has no password.
2. **Which cloud engines are checked:** Anthropic's and DeepSeek's (recommended), with keys of the owner's; each check is a few turns, paid by the owner.
3. **The remote control's password** is not in this ADR (recommended): a decision of its own, for when the unit leaves a trusted network.
4. **A conversation her engine keeps declining starts again by itself** (recommended), first without the declined conversation, then without its summary, each kept on her storage, and her chat saying so; the cost: she loses that context until it is found again with `recall`. The other way, she stops and waits for the user to choose, and is mute until then.
