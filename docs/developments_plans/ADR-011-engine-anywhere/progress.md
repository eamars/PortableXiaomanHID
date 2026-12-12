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
