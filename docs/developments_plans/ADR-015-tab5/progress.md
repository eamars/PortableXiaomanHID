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

## Step 2: room for two devices (2026-12-24)

**Verdict: done; the unit is as it was.** Its project is in `devices/face` with its own drivers. What the Tab5 needed first is in `components/`: `unit_base` (the settings both build with, the log, the crash report), `screen` (the screen's one owner, its picture), `net` (Wi-Fi, a new firmware's trial, the web interface's own part, to which each device adds its requests). The rest of what both will use moves when the Tab5 first needs it: her face at step 4, her agent and the settings after it.

- **On the unit, updated over Wi-Fi and kept:** her screen is the computer's drawing to the pixel in five expressions (`check_board.py`); composing her takes 12.66 ms a frame, 12.67 before (`bench_board.py`); every page of its web interface answers.
- **The tools find the unit by its kind** when both devices are on the network: `/status` says which it is.

## Step 3: the Tab5 starts (2026-12-24)

**Verdict: done.** The owner typed on its keyboard and opened Applications with a finger.

- **From the loader, at its first try:** the station saved to the card (2.4 s), ours copied (5 s), then its screen, touch, keyboard, card and radio up. It joined the Wi-Fi by itself: the network is kept on the radio. Its picture is there 1.8 s after it starts; the network 5 s.
- **Back to the station by our Applications button, and to ours again:** 8 and 6 s, each with its own settings put back, the station working as before.
- **The web interface answers `xh.py`:** its status, its log, its tasks, its screen, a finger, typed text, an update (14 s, kept after its trial).
- **At rest** it takes under 1 % of the processor; 370 KB of internal memory and 29.5 MB of PSRAM are free.
- **Not tried by hand: the keyboard taken off and put back.** The kit is fixed in its case, so what the screen does without a keyboard is tested by the remote control standing in for that.

To know for later steps:

- **A computer that opens the USB port restarts the Tab5,** out of the loader too: everything asked of the loader goes in one connection.
- **The loader keeps every version it finds:** after an update over Wi-Fi, the next change of application saves that version beside the older one on the card. The list grows by one a version until the older are removed.
- **The board package warns that long file names are off** at every start; they are on. It looks at a setting ESP-IDF no longer has.
