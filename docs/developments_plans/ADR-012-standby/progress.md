# ADR-012 progress

## Step 1: her round trip, measured (2026-12-13)

**Built:** the unit times each turn of hers (`main/tools/rtt.c`, `GET /rtt`): when what started it happened (an event's time in the feed, a chat message's arrival), when her turn began, her engine's first token, and for each thing she shows (the thinking face, her own face, her words in the bubble) when she asked for it, when the screen's task applied it, and the first refresh after that which drew anything. `tools/remote/rtt.py run` drives events (`/touch` for a tap, a stroke and a hold; `/event` for a knock and a pick-up; the chat page), waits for each turn to end and 15 s more, and tabulates; `rtt.py table` compares runs.

**Baseline, today's firmware** (screen lit; Claude-chan on the local engine; `logs/rtt_baseline.jsonl`, `logs/rtt_baseline_overlap.jsonl`), ms from the event, median / max over 5 of each:

| Kind | Turn begins | First token | Thinking face drawn | Her own face drawn | Words drawn | Turn ends |
|---|---|---|---|---|---|---|
| tap | 2999 / 2999 | 3597 / 3702 | 3641 / 3728 | 6331 / 6936 | 5181 (once) | 6950 / 7846 |
| stroke | 3000 / 3000 | 3663 / 3709 | 3690 / 3741 | 6019 / 7161 | 8120 (once) | 6691 / 8046 |
| hold | 2999 / 3000 | 3735 / 3777 | 3773 / 3813 | 6596 / 7033 | 7369 / 7636 | 7014 / 7700 |
| knock | 3000 / 3001 | 3735 / 3783 | 3768 / 3841 | 6067 / 6220 | 6994 / 7307 | 6926 / 7224 |
| pick-up | 3000 / 3000 | 3694 / 3824 | 3731 / 6142 | 6124 / 6406 | 6951 / 7332 | 7013 / 7259 |
| chat message | 1 / 1 | 684 / 847 | 715 / 1237 | none | 1237 / 1365 | 1161 / 1293 |
| a tap while her answer to the one before is on its way (5 s after it) | 4873 / 14973 | 5433 / 17117 | 5445 / 17144 | 8993 / 31140 | 36001 (once) | 7427 / 35933 |

What it says:

- **Her first visible response to an event comes at 3.6–3.8 s, and 3.0 s of it is her service gathering events** (`EVENT_GATHER_MS`) before her turn begins. Her engine's first token takes 0.68 s from there (at most 0.82 s), and the thinking face is on the panel 25–40 ms after that. A chat message has no gathering: her thinking face shows at 0.72 s.
- **Her own face comes 2.4 s after the first token** (median): her engine thinks, then calls her face tool. She showed one in 20 of the 25 event turns, and words in 11.
- **Her words reach the bubble only when her whole turn ends** (`her.c`, `turn`), after any tool calls and their second request: at about 7 s for an event.
- **The board's own part is small:** from her asking to the screen's task applying it, 21–42 ms (median); from applied to drawn, 10–35 ms (median). The bubble is the slowest (42 + 35 ms), as it is laid out.
- **An event during her answer waits for that answer to end**, which can be long: once her first turn took 17 s (a memory write and her words), and the second event's first response came at 17.1 s.
- **Found on the way:** in 3 of 30 turns the thinking face was applied but nothing was drawn until her own face came, 2.0–2.4 s later: the thinking face did not show. All three followed a turn that ended on a strong face (surprised, dizzy). Not looked into yet.

Not measured yet: the screen dark (face down) is done by hand, and the transitions come with steps 2 and 3; each step is measured against this table.
