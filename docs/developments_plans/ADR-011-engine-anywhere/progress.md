# ADR-011 progress

What was built and measured, in order.

## Steps 1–3, 9 and 10: her engine by URL, over HTTPS, her key, refusals in words (2026-12-12)

- **Built.**
  - Her settings show her engine as one URL (`Engine URL`), kept as host, port, path and `tls` in her settings file.
  - The harness speaks HTTPS through esp-tls and the certificate bundle, and reads chunked answers.
  - Her key (`Engine key`) is kept in NVS, typed in a browser, never shown back ("set" / "not set").
  - HTTPS waits up to a minute for the clock.
  - The engine's refusals and errors are said in words by what they mean. Busy, overloaded, its own problem, no connection or a reply that broke off: tried again by itself, 3 times (5, 15, 45 s, or its Retry-After). A decline is not kept; her tools' waiting results go as errors; she is told at her next turn, without its words.
- **The stand-in engine** (`tools/stand_in_engine.py`) answers as Anthropic's API, chunked, cut into 37-byte pieces, and fails on purpose from a queue.
  - On the computer and on the unit, on a test character so her own conversation is untouched, every case acted as planned:
    - 429 → tried again after its Retry-After 2 s, answered.
    - A decline before output → not kept, the next turn answered and her next message tells her.
    - 401 → "her engine refused her key: set it on her Her page".
    - A decline after a tool call → the tool result kept as an error, nothing else.
    - A reply broken off part way → tried again in 5 s, answered.
    - "prompt is too long" → said in words (summing it up comes with the next part).
  - HTTPS to a certificate the unit does not trust: said once, not tried again.
- **Found on the way.** LittleFS will not replace a file another task has open (`EBUSY`), so a settings write that came while her task was reading the file at a reload failed ("could not write her settings"). The same held for any file the harness or an upload replaces while the remote control reads it. `plat_rename` now waits for the reader, up to 2 s; 6 pairs of settings writes 1 s apart all succeeded.
- **Memory.** Internal RAM free 75.9 KB, least 40.4 KB, with HTTPS built in and not yet used: about what it was. The cost of a TLS session is measured with the owner's key (decision 2).
- **Not yet checked:** a real HTTPS engine (Anthropic, DeepSeek): the owner's keys.

## Summing up and its failures, with 8: changing engine (2026-12-12)

- **Built** in the harness (`agent.c`), as the ADR's ladder.
  - Before each request she checks that it fits her window: her engine's last count plus what was added since, or two bytes a token until it has counted.
  - The engine her conversation is held with is kept in her state. Another engine (a new URL or model) sums it up through the old one first.
  - Her engine's own failures are told apart (passes, the user's, declined, too long, a form it can't read, a bad summary). Each goes to the next step; only her current engine being unusable (no answer, her key) stops the ladder, since no turn could run then either.
  - The fourth step needs no engine and always ends.
  - A summary is asked to stay under an eighth of her window, in words.
  - Her status says how her last summing up went.
  - Not in the ADR's words but needed: a conversation summed up part way through her tools carries on in the new one with a line saying her tools' last results were not kept.
- **Checked on the computer** (the computer's harness, two stand-in engines, one per old and new engine). All went to the step the ADR's table names:
  - engine change with the old engine answering (summed up by it);
  - engine change with the old engine failing (from the words, by the new one);
  - "too long" at a turn (from the words, then her message sent again);
  - a window set too small (summed up before the request);
  - declined again and again (two in a row → new conversation; its first message declined → started again without the summary, kept in `carry_declined.txt`; again → said plainly);
  - every summary bad (step 1 twice, step 2, then no engine: her last exchanges word for word and where the transcript is);
  - `system` messages not taken (sent again as user lines, the conversation stored that way, no `system` roles in it);
  - thinking blocks it can't read (from the words);
  - a summing up she may do with her engine busy (the conversation goes on).
- **Checked on the unit** (on a test character):
  - engine change from one stand-in to another: summed up by the old one;
  - "too long": from the words and sent again;
  - a restart 10 s into a 30 s summary: the conversation whole and still current after the restart, then summed up normally.
  - Her own conversation, back on her own engine, went on without a needless summing up (the one after the update was her usual quiet-time one, logged as `quiet`).
- **Not yet:** the real switch from the local engine to a cloud one (the owner's key).

## Steps 4–7 and 11: her other settings (2026-12-12)

- **Built.**
  - Her page: Context window (her budget follows it; 16384 to 2000000 tokens, refused in words otherwise), Quiet time (Never, 5 minutes … 3 hours), Thinking effort (her engine's own: nothing sent; or Low … Max as `output_config.effort`), and Face (whose face the unit wears, and "until …'s face is uploaded" when it is not hers).
  - Her thinking is asked for with `display: "summarized"`; an engine that refuses `display` gets it left out and the request sent again.
  - The time zone is kept in NVS and set at start, before anything reads the clock; her settings file's `tz` and NVS are kept the same (the first start of this firmware took it from the file).
  - Screen: Brightness, 30 to 100 %, kept in NVS, shown at once unless she lies face down.
  - The time server: the one DHCP gives in the first place, `pool.ntp.org` kept in the second (ESP-IDF's `index_of_first_server`).
- **On the unit.**
  - Every new setting shows on her page with its old value carried over.
  - Each was changed and set back: the values stored, a bad window refused in words, and she answered at Low effort (her local engine takes `effort` and `display` and ignores them).
  - Quiet time Never → her status says no quiet compaction; back to 10 minutes → 587 s.
  - The clock was set in local time 8 s and 21 s after starts.
- **Not checked:** which time server set the clock (the log does not say); brightness as seen (the owner's eyes).

## The owner's check: Anthropic's engine, Claude Haiku 5.5, effort high, 1M window (2026-12-12)

- **The real switch.** Her conversation 22, held with the local engine, was summed up by it (6.3 s), and Haiku started conversation 23 from that. It read her memory files and answered from them, its thinking summarized in her chat.
- **Memory.** Internal RAM 78.5 KB free, 41.5 KB least, with HTTPS in use. A TLS handshake costs about 1.4 s of her harness's CPU time per request (each request is a new connection).
- **Found:**
  - Anthropic's API takes no `system` message first in a conversation, and one only right after a user message. Her new conversations now begin with a user message, and the first refusal of a later `system` message switches her to the user form for that engine, sending the same message again without summing up.
  - The stand-in engine now refuses both as Anthropic does.
  - Before that fix, the form refusal sent conversation 23 to be summed up from its words. Haiku's summary of a mostly Chinese conversation lacked "## People", and with one try only, the ladder ended at step 4. The carry held conversation 22's summary and the last exchanges, so little was lost. The summing-up prompt now says the headings stay in English as written; a bad summary from the words gets one more try; her chat shows how a bad summary began.
  - Twice Haiku called her face and `stay_silent` together and wrote nothing. It did not come back after the fixes, and she later remembered "the quick check I missed". Left to watch, not changed: it is the agent's choice, and one model's habit.
- **After the fixes, on Haiku:** she answered; `/compact` summed up conversation 24 in her own words; in conversation 25 she remembered the evening.
- **Not yet:** DeepSeek's engine (decision 2); the switch with the local engine turned off (the stand-in's "old engine failing" case covers the path).

## Her [device] lines as user messages, on every engine (2026-12-12)

- **What the owner saw:** an HTTP 400 in the chat of the test character on Sonnet 5.5, before the refusal he was trying. Her harness was learning Anthropic's message order by a refused request, once per character and engine, as built that afternoon.
- **Changed:** her `[device]` lines and her prompt to sum up always go as user messages; the learned form and its state are gone. A stored conversation with `system` messages that an engine refuses is summed up from its words, as before.
- **Checked:**
  - On the computer, every case of the ladder again: an engine as strict as Anthropic's answers every request, with no `system` role stored.
  - On the unit, Sonnet 5.5 on the test character: two messages, no 400.
  - The refusal the owner sent before this (reasoning extraction, on Sonnet 5.5) was declined with its category, not kept, and counted.

## The owner's refusal tests; an answer when her engine gives none; a key per engine (2026-12-12)

- **The owner's tests on Sonnet 5.5** (test character):
  - His reasoning-extraction message was declined (`reasoning_extraction`), not kept, and counted.
  - His general one was not declined: Sonnet answered it.
  - I could not write either test message myself: my own reply was stopped by a safety check while I wrote the first.
- **Two tiers when her engine gives nothing usable** (the owner's direction):
  1. When her engine declines a message, or its reply can't be used, it is asked once more without it: a `[device]` line says what happened, she answers in her own words, and that is kept. If that is declined too, the conversation is what is declined, and it is summed up.
  2. Otherwise (no engine, the user's to fix, storage full, or tier 1 failing), a fixed line in her place goes in her bubble and chat, marked "[in her place]", never kept as hers.
  - Words streamed before a decline part way are withdrawn from her bubble, and the chat says so.
  - Checked with the stand-in on the computer and on the unit: one decline (answered without it), one part way (18 bytes withdrawn, then answered), two (summed up, "I can't answer that one." in her bubble, screenshot), a refused key ("I can't reach my engine: please check my settings.").
- **A key per engine.** The first build sent her key only to the host in her settings. So going from Anthropic back to the stand-in, Anthropic, as the old engine summing up, got no key (401). Keys are now kept one per host in NVS, and a request carries its own host's key only. The key typed before was moved once to `api.anthropic.com`.
  - Checked: Anthropic → stand-in (Sonnet summed up with its key; the stand-in got no key, as its record shows; the key setting said "not set" for it) and back (summed up by the stand-in, Sonnet answered).
- **Back to Claude-chan on Haiku 5.5**, high effort, 1M window: she answered. Conversation 25 had been summed up first, in her own words.

## The owner's check: DeepSeek's engine, as DeepSeek-chan (2026-12-12)

- **Set-up.**
  - Her face uploaded (`deepseek.bin`); her pages wear her skin; her Face line says "Hers".
  - Engine URL `https://api.deepseek.com/anthropic/v1/messages`, model `deepseek-flash`, window 1M, effort High: from DeepSeek's API pages, which say `adaptive` thinking is taken as on, `output_config.effort` is supported (high is its default), `cache_control` is ignored (its cache is automatic), and the key may go as `x-api-key`.
  - Her key typed by the owner, kept for DeepSeek's host alone.
- **On the unit.**
  - Her conversation was empty, so DeepSeek started from her last summary.
  - She read her memory file, set her face, recorded a feeling, used her device tool (time, sensors), and answered in her own words. Her thinking is shown in her chat.
  - 90–96 % read from DeepSeek's own cache; first token in 0.9–1.3 s.
  - `/compact` summed up conversation 8 in her own words (3.1 s), and in conversation 9 she remembered the evening.
  - Internal RAM 75.0 KB free, 41.4 KB least. A request costs her harness 0.3 s of CPU, against 1.4 s on Anthropic's (the TLS handshake).
- **Not tried on DeepSeek:** a refusal. Its pages describe no safety check that declines.
