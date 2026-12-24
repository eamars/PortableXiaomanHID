# ADR-016: progress

## Built and measured (2026-12-24)

**Verdict: the unit prints her words three to four times as fast as before, and starts with the first of them. The Tab5's pace is what it was.**

The same questions before and after, on her local engine, the computer busy with other work. From the last word that came from her engine to the last one printed:

| Asked for | Unit before | Unit now | Tab5 before | Tab5 now |
|---|---|---|---|---|
| One sentence | 5.8 s | 2.4 s | 2.1 s | 1.8 s |
| Two sentences | 10.3 s | 3.8 s | 5.0 s | 4.6 s |
| Four sentences | 17.3 s | 5.1 s | 6.5 s | 5.9 s |
| Three sentences (asked in English) | 11.7 s | 4.7 s | not asked | not asked |

She answers a little differently each time, so for the same text, by the rule: 30 characters of Chinese 4.3 s before, 2.2 s now; 60, 8.6 s and 3.7 s; 100, 14.3 s and 5.1 s.

**An engine that sends word by word** (`tools/stand_in_engine.py`, two letters every 0.12 s): on the unit the first word is seen 0.13 s after it comes, in landscape 0.54 s, where she moves aside first; the last one is printed 0.9 to 1.2 s after it came. On the Tab5 0.04 s, and 1.0 s.

**Words taken back,** on both devices: her engine refused them part way, and the next answer takes their place; she wrote some and then chose silence, and they go. On the unit the bubble closes, also when she is still moving aside for it. On the Tab5 words before a silence used to stay in the box; now they leave it.

**She uses a tool after speaking:** her first words are in the bubble meanwhile, and the next ones follow in it.

**To know:** her local engine sends her words in one piece while her thinking is on, so with it her first word is not sooner than before by more than the rest of her turn.
