# ADR-015: progress

## Step 1: the pinyin probe (2026-12-24)

**Verdict: Google's engine is used.** Built on the computer as a 32-bit program, as the Tab5's chip is, with its own dictionary. Its source is `https://android.googlesource.com/platform/packages/inputmethods/PinyinIME` at `49aebad1c1cfbbcaa9288ffed5161e79e57c3679` (Apache 2.0).

- **Twenty everyday sentences, written before the engine was run, typed word by word:** of 75 words, 72 were the first candidate and 74 in the first five. The one that was not, 讲个 (`jiangge`), is not a word of its dictionary; 讲 is its third candidate, then 个.
- **The same sentences typed in one go:** 18 of 20 came out whole as the first candidate. The two others: 明天要带雨伞吗 came as 明天要待遇三吗, 给我讲个故事 as 给我将个故事.
- **It learns:** 讲个 picked once in two parts is its second candidate from then on, also after the engine is closed and opened again. The first candidate stays the engine's own.
- **Speed:** the slowest search took 0.26 ms on the computer; on the Tab5 it is not measured.

What it means for step 6:

- **Its candidates must be filtered.** Over every syllable, 42,247 of 98,100 candidates have a character GB2312, and so the font, does not have: rare and traditional ones (155 of them among the first five).
- **Picking part of what was typed** fixes that part, and the first candidate is then the whole: the input shows what is fixed and offers the rest.
- **What it needs from the system:** files, one lock and the time of day. It reads its dictionary and writes its learned words with ordinary file calls, one of them cutting a file short (`ftruncate`): to check on the card.

## Step 2: room for two devices (open)

- **The unit's project is in `devices/face`** (2026-12-24), its own drivers with it; `components/` keeps what a second device can use. Built from there, the firmware is the one before the move: the same 9,700 symbols with the same sizes, the same settings, the same partition table, 32 bytes longer in all.
- **Left:** the update over Wi-Fi and her checks on the unit itself (it was off); the shared parts moved to `components/`, each when the Tab5 first needs it.
