# ADR-011: Her engine anywhere, and the settings a user is missing

**Status: Draft** (2026-12-12), for the owner's approval. From ADR-010's audit of what is fixed that a user should be able to set (its `progress.md`).

## What we want

Whoever holds the unit can run her on any engine that speaks Anthropic's Messages API: the local one on a computer at home, Anthropic's own, or DeepSeek's Anthropic endpoint, reached directly at its URL (no HTTP proxy). It is set on her settings pages, on the device or in a browser, with no developer's computer: the engine's address as one URL, its key, the model, how much the model can hold, whether she thinks, and how long a quiet spell is before she sums up the conversation. The few other things the audit found fixed that a user would change (the screen's brightness, the time zone kept by the unit, the time server) are settings too, or no longer need one.

## The owner's direction (2026-12-12)

- The web settings page cannot set the URL of the API, so there is no way to run her on anything but the local engine: fix that.
- Audit the values fixed in the code or on flash that a user cannot reach, and propose the fixes before ADR-010 closed: this ADR carries them.
- The quiet time before her automatic compaction is fixed too, and the audit missed it: add it.

## What we know (2026-12-12, checked in the code)

- **The connection is plain TCP** (`harness/core/http.c`, `http_open`: `plat_tcp_connect(host, port)`), so no HTTPS. Every cloud engine is HTTPS only.
- **A chunked answer is refused** (`http.c`, `http_response` returns -2 on `Transfer-Encoding: chunked`; its note: the local engine answers HTTP/1.0 without chunks, Claude's chunked answers "come with its ADR"). Anthropic's and DeepSeek's streams come chunked.
- **Her settings file already has `path` and `api_key`** (`harness/core/util.c`, `settings_load`; the key sent as `x-api-key`, beside `anthropic-version: 2023-06-01`, `agent.c`), but no page shows them; the pages have the engine's address, port and model (`main/app/settings.c`).
- **Her settings file is readable over the network** (`GET /file?path=settings.json`, and `xh.py backup`), and the remote control has no password: a key kept there is open to anyone on the network.
- **TLS on the unit is mostly paid for already:** mbedTLS allocates in PSRAM (`CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC`) with dynamic buffers, and ESP-IDF's certificate bundle is built in (`CONFIG_MBEDTLS_CERTIFICATE_BUNDLE`). Internal RAM free with everything running: 76 KB, 40 KB at the least since start. A handshake's time and memory on this unit are not measured.
- **Her automatic compaction after a quiet spell** (`quiet_s`, 600 s, once the conversation holds `quiet_floor`, 4,000 tokens: `agent.c`, `agent_quiet_left_s`) is in her settings file and on no page. ADR-010's audit missed it: it sorted her settings file by who edits it, and put this with her engine's tuning; the test is whether a user feels it, and one does (after ten quiet minutes she sums the conversation up and its detail is gone). By that test **whether she thinks** (`thinking`, sent as `{"type":"adaptive"}`) is felt too: her speed and cost, and an engine without adaptive thinking needs it off. Rechecked by that test and still for whoever tunes her: `max_tokens` and `tool_steps` (each says so in her chat when it is hit), `quiet_floor`, her memory and storage caps; and in the firmware, the low-battery shutdown (5 %, the battery's safety).
- **Her context window and budget** (`window`, `budget`, `compact_ratio`) size compaction; the local model's is 262 k, Claude's 200 k. A window larger than the model's makes the engine refuse a long conversation.
- **The time zone** is in her settings file and set only when her task starts (`main/services/her.c`, `read_settings`); when she did not start (ADR-010 step 7) every clock on the unit was UTC.
- **The screen's brightness** is fixed at 70 % (`main/app/app_cfg.h`, `DISPLAY_BRIGHTNESS_PCT`).
- **The time server** is fixed, `pool.ntp.org` (`her.c`).
- **Her face does not follow her character:** the `face` partition (4.9 MB) holds one pack (3.8 MB); choosing another character on the page keeps the face on the unit.

- **Her transcripts carry her engine's own thinking** (`agent.c`: thinking blocks with their `signature`, redacted thinking), sent back exactly as stored. An engine is expected to refuse thinking another engine wrote (not checked against each engine yet).
- **A certificate is checked against the date:** before the time server answers, the unit's clock is in 1970 and every HTTPS connection would fail.
- **What the request asks for** (`agent.c`): `stream`, `max_tokens`, `thinking: {"type":"adaptive"}`, her tools, cache markers. Whether Anthropic's current models and DeepSeek's Anthropic endpoint take each as sent is not checked: it is checked against their current documentation before building, not from memory.
- **An engine's refusal** (a wrong key, an empty account, too many requests) reaches her chat today only as an HTTP status in the harness's note.

## What we do

1. **One URL for her engine.** "Engine URL" replaces "Engine address" and "Engine port" on her pages: `http://` or `https://`, host, port and path in one (`https://api.anthropic.com/v1/messages`, `http://<computer>:1919/v1/messages`). Her settings file keeps `host`, `port` and `path` as now, written from the URL, so a file of an older firmware still works. A URL that is not one is refused on the page with why.
2. **HTTPS.** The platform's connection gains TLS (`plat.h`: a connection opened with or without it; `plat_esp.c` through esp-tls with the certificate bundle; the computer's harness stays plain, for the local engine). The harness reads chunked answers.
3. **Her engine's key**, on her pages: written, never shown back ("set" or "not set", and a way to clear it). Kept in NVS, not in her settings file, so `GET /file` and a backup never carry it. Typed by the owner: an agent does not type keys.
4. **Her context window** on her pages (a number, in tokens), with her budget following it as now. **Her quiet time** before she sums up the conversation, in minutes, or never (only when asked, or when it is full). **Whether she thinks**, on or off.
5. **The time zone, the unit's:** kept in NVS and set at start before anything reads the clock; the page's choice stays as it is. Her settings file's `tz` is taken once into NVS on the first start of this firmware.
6. **The screen's brightness:** a Screen setting (30 to 100 %), kept in NVS.
7. **The time server:** the one the network gives (DHCP) first, `pool.ntp.org` after; no setting.
8. **A change of engine starts a new conversation:** the old one is summed up as a compaction sums it up (by the engine it was held with, while it still answers; else her last summary carries over), and the new engine starts from that. Her transcripts are never edited.
9. **HTTPS waits for the clock:** her first turn after a start waits for the time (a minute at most), and her chat says so ("waiting for the time before reaching her engine"), then why, if it never comes.
10. **An engine's refusal in plain words** in her chat and on her status: "her engine refused the key", "her engine's account has no credit", "her engine is busy: she tries again in N s", with the engine's own message after.
11. **Her character and her face:** her character's page says so when the face on the unit is another girl's ("her face stays Claude-chan's until hers is uploaded").

Order: 1–3 with 9 and 10 (the engine reached by URL over HTTPS, checked on the unit), then 8 (changing engine), then 4, then 5–7 and 11, each ending on the unit.

## How the unit shows it works

- Set from the browser page alone (the owner types the key): she talks through Anthropic's API, then through DeepSeek's Anthropic endpoint, then back on the local engine by its URL, each a turn with her tools and her thinking; each change starts a new conversation that knows what the last one held; the handshake's time and the least internal RAM free are recorded.
- A wrong key: her chat says her engine refused the key.
- Started with no time server answering: her chat says she waits for the time, and she talks once it comes.
- Her quiet time set to 2 minutes: she sums up after 2 quiet minutes; set to never: she does not.
- `GET /file?path=settings.json` and a backup carry no key; the page says "set".
- Restarted with her agent off, the unit's clocks are local.
- The brightness changed on the device holds across a restart.

## Decisions for the owner

1. **The key kept in NVS** (recommended), away from her storage and the remote control's file reads; the cost: a backup does not carry it, and it is typed again on a new unit. The other way, in her settings file, is open to anyone on the network while the remote control has no password.
2. **Which cloud engines are checked:** Anthropic's and DeepSeek's (recommended), with keys of the owner's; each check is a few turns, paid by the owner.
3. **The remote control's password** is not in this ADR (recommended): a decision of its own, for when the unit leaves a trusted network.
