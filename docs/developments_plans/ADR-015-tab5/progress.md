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

## Step 4: she is on it (2026-12-24)

**Verdict: done.** DeepSeek-chan, her evening room behind her, her expressions, blinks and looks.

- **Her picture is the computer's drawing to the pixel** in four expressions (`check_board.py --tab5`), but where the box and the line lie over her.
- **She is there 3.5 s after the start,** read from the card at 13.6 MB/s.
- **Composing her** takes 10.5 ms a frame with both cores, 15.2 with one. Composed and put on the panel band by band, the two at the same time: 14.2 ms on average, 36 at most, while she turns and changes expression without a pause (`bench_board.py --tab5`).
- **At rest and while she talks** the longest the screen was busy at a time was 30 ms.
- **The first read of the card after a large upload and a restart failed once,** and the card stayed stuck. It is now brought up afresh and read again, up to three times; the failure has not come back, so this has not been seen to work.

## Step 5: you talk to her (2026-12-24)

**Verdict: works; the owner tries it.**

- **Only what changed is drawn** (the owner's rule: a whole screen takes about 100 ms). A letter typed or said: 1 to 3 ms; a line moving up in the box: 8. The box appearing: 13 to 24 ms, once. The whole screen is drawn only when the history opens or closes.
- **The box keeps its size,** three lines (the owner's rule); longer words move up inside it. No line starts with a closing mark.
- **The history scrolls at 22 frames a second** (45 ms for 72 % of the screen). With LVGL's own labels it was 9: they find and draw every letter again for each strip of the screen. Each line is now drawn once and kept. The strips are in the fast memory, which costs 140 KB of it and is worth it: 13 frames a second without.
- **After a restart** the history holds the end of her conversation, and the box her last words. The web page's chat has it too, on the Tab5 only.
- **Hard restarts while she writes,** by the reset line, her storage looked through after each: 20 of 20 left it whole, a file being replaced either the old or the new one, her conversation and her state readable, nothing left over. This cuts the chip off, not the card's power.
- **A key** shows after 25 ms as a rule, at worst about 60, when her head turns at that moment: worked out from the parts, not measured.
- **The unit,** which shares this code: her picture to the pixel in three expressions, 11.9 ms a frame (12.7 before), its pages and files as before.

Left for the owner's eyes and hands: which of the keyboard's two lights is the left one; whether the colours can be told apart; the station opened and her opened again, her memory still there; the Tab5 started with its card out.

## Step 6: Chinese (2026-12-24)

**Verdict: works on the hardware keyboard; the owner tries it.** The engine of step 1, its source unchanged, on the Tab5.

- **The twenty sentences of step 1 typed on the Tab5,** each word with Space alone: 17 came right. The other three each want a number key for one or two words (喝 for 和, 一杯 for 已被, 讲个 for 将个), as on the computer.
- **A letter** keeps the screen busy for 2 to 7 ms: the search, the bar and the line together.
- **It learns, and keeps it:** 讲个 picked once in two parts is the second candidate after a restart. Written to the card once no key came for 8 s, in 3 to 9 ms. In a first try, which wrote sooner, the screen stood still for over a second once, at about the time of the first write: keys now wait while it writes, and the screen goes on.
- **Only characters the font has are offered.** The dictionary is read from the card at the start, ready 3.7 s after it.
- **A conversation in Chinese,** typed in pinyin: she answered in Chinese, her words in the box, her thinking only in the history.
- **Found on the way:** the chat showed only the first 400 bytes of what you send, about 130 Chinese characters, on both devices (she got all of it). It shows all of it now.

Left for the owner's hands: Ctrl and Space (the remote control used the 中 button).

## The box and the line pushed past their limits (2026-12-24)

**Verdict: what broke is fixed; the box and the line keep their size in every case below.** Each was provoked on the Tab5: her answers by a stand-in engine (`tools/stand_in_engine.py`, which now says any text it is given), the typing by the remote control.

| Pushed | What the screen does |
|---|---|
| Words that go on into the second line, past the third | They wrap at a word; past three lines they move up inside the box |
| One word longer than the box; Chinese without a space | Broken where the line ends; no line starts with a closing mark |
| An answer of 4,950 letters | It streams to its end, at most 12 ms of drawing at a time; the whole of it is in the history |
| Blank lines, lists | Blank lines are left out in the box, kept in the history |
| Emoji | Left out. An answer of emoji alone leaves your line standing: she is told not to use them |
| A letter the font has not | An empty box in its place. **Was:** nothing, and the letters after it drawn in the wrong place. Accented Latin letters are in the fonts now |
| Typing past the end of the line | "28 left", then "Full"; no key is lost before that. **Was:** keys ignored without a word |
| A key at the end of a line of 1,000 letters | 13 to 29 ms. **Was:** 134, each key laying out the whole line |
| Deleting and moving in a long line | What is next to the cursor stays in view. **Was:** deleting without seeing what |
| 1,530 pinyin letters at once | All taken. **Was: the Tab5 restarted.** The keys were worked off in one go, longer than the 10 s the watchdog allows; the screen is now drawn between them |
| Pinyin the engine cannot read, a pick taken back | Goes on. **Was: a restart waiting to happen,** the engine stopping at a check of its own. Found with random keys on the computer; since then 6 runs of 4,000 random steps under a memory checker, clean |
| A sentence of pinyin past nine syllables | Its first words are taken, the rest goes on. **Was:** letters past the 36th lost |
| Six messages while she is busy | Four wait; the fifth stays in the line with "Not sent yet: she is busy". **Was:** Enter did nothing, without a word |
| Her engine answers with an error of its own, breaks off, declines, or cuts her short | She tries again or answers without it, and the words taken back leave the box |
| Her engine refuses the key | "I can't reach my engine: please check my settings." |
| Her engine is not there; her agent is off | The box says so in place of your line. **Was:** the dots, without a reason. It takes 18 s to be sure that the engine is not there |

## Step 7, first part: her questions as choices (2026-12-24)

**Verdict: done; the owner tries it.**

- **On the Tab5, asked over the network:** two, three and four choices, picked by a finger and by the arrows with Enter; a question without choices, answered in the line; one left until its time ran out, after which the box went back to what it showed before, without saying it again; one question and one answer too long, refused with the reason. Each answer reached her as an event, in words.
- **Asked by her agent itself** (a throwaway character on the real engine): the question 2.9 s after the message, the left light yellow, a tap on the second choice, her answer about that choice.
- **The choices and the question appearing** kept the screen busy for 32 ms at most.

## Step 7, second part: the settings, shared (2026-12-24)

**Verdict: done for the browser; the screen's own pages wait for the mockup to be agreed.** The table of settings, the task that makes each change and the page in a browser are one code for both devices (`components/settings`); each device adds the pages only it has.

- **The unit is as it was:** the same settings, in the same order, with the same words and values as before the move, the same help, the same memory free.
- **The Tab5 has its settings in a browser** (`/settings`): her own, the Wi-Fi, the brightness (kept over a restart), Applications, restart, reset. Changed and put back there: the brightness, an outfit, the quiet time; what it does not take is refused with the reason. `POST /wear` works there now.
- **The character brings her face along,** as decided: only characters whose face is on the card are offered. From Claude-chan to DeepSeek-chan by the setting: 15 s, with the restart. Claude-chan stands before black: she has no scene yet.
- **An engine key that is refused** is no longer written into the log.

Not tried: turning the Wi-Fi off and Forget network on the Tab5, which end the remote control; for the screen's pages, by hand.

## Step 7, third part: her settings on the screen (2026-12-24)

**Verdict: done as drawn; the owner tries it.** The gear opens them beside her, from the same table as the unit's and the browser's page.

- **All four pages,** by finger and by the arrows, Enter and Esc: a switch, a choice, a typed setting, one that asks first, one that is only read. Every value changed was put back.
- **An outfit** shows on her as soon as it is picked, the list still open.
- **Typed:** a URL, a model, a number; a key shows as dots and is never shown again. What is not taken stays in the field, with the reason above it.
- **What it costs:** opening them keeps the screen busy for up to 140 ms, a choice 51, scrolling 36, a key 33 (9 as a rule).
- **Her question while they are open** waits, and is there when they close, with what is left of its time.
- **Applications,** by finger: the loader's list; then her again, with her settings as they were.
- **Found on the way: the card's file does not follow the updates over Wi-Fi.** The list still offered the "Xiaoman" first copied there, two days older, beside the one in use; starting it brought the old firmware back. The loader had kept the newer one under its version, so nothing was lost.

Not tried: turning the Wi-Fi off, Forget network, and the page with the set-up code. They end the remote control: for the owner's hands.

## A screen that stood still for good (2026-12-24)

**Verdict: found and fixed.** Once, in a test of long typing, the screen stopped while the Tab5 went on answering over the network.

- **The cause is the chip.** Its picture copier (the PPA, which turns each part drawn into the panel) cuts a part into pieces of 16 by 64 pixels and now and then stops for good at a part whose last piece is small. Espressif's driver goes around it below 96 pixels; it happens up to 127. Whoever waits for the copier then waits for ever.
- **Measured on the Tab5,** by jobs made for it, thousands a second:

| Last piece | Jobs | Stopped |
|---|---|---|
| 1 to 95 pixels | 162,000 | never |
| 96 to 111 | 2,800 | after them |
| 112 to 127 | 26,000 | after them |
| 128 to 256 | 153,000 | never |
| A part of one piece only, any size | 150,000 | never |

- **The fix:** a part whose last piece would have 96 to 255 pixels goes over in two or more that have none (`safe_width` in `panel.c`). 217,000 of the parts that stopped it before: none did. 16,464 parts read back from the panel, 4,936 of them copied in more than one: every pixel right. A frame of her takes 14.4 ms (14.2 before).
- **Wrong on the way:** that jobs waiting one behind another were the cause. One at a time stopped it as well.
- **The screen's task is watched now,** as on the planning station: stuck for 10 s, the Tab5 restarts and keeps a record of the crash. It did so each time the copier was made to stop.
- **Seen for sure only from the internal memory,** where this application draws. The planning station draws in the PSRAM: in a test of its own on the same Tab5, 350,000 parts of these sizes from the PSRAM never stopped the copier, and from the internal memory they did after 10 to 4,529, whichever way up the screen is. The station goes around these sizes now all the same. Its loader does not use the copier.

## Step 7: no sense of motion, no on-screen keyboard (2026-12-24)

**Verdict: neither is on the Tab5; both by the owner's decision.** The keyboard is fixed in the case, so one on the screen would never show. The motion sensor does not fit a device held and typed on.

- **What was tried:** the sensor read 200 times a second, and a judge of knocks, shakes, lifting and putting down, written and run on the Tab5 for a short while. It worked at rest (the noise is 1.2 thousandths of g, and no false event came). No real hand was recorded: the owner was away.
- **Why it goes, on made-up motion:** a keystroke is told apart by the keyboard's own report, also one 0.1 s late. A hand set down on the case has none: from 0.6 s before the first key on it counted as a knock. That is how typing begins.
- **Taken out again,** with the part shared with the unit that was to carry the words. The unit is as it was. She is told that she does not feel being moved.

## Step 7, last part: standby, and touches on her (2026-12-24)

**Verdict: works on both devices, tested over the network; the owner's hands and eyes have not tried it.** The unit's standby is a part both use now (`components/standby`); each device says how its own panel dims, goes dark and lights, and what on its screen holds it on.

- **Going dark on the Tab5:** dimmed to 10 % for the last ten seconds, then out in 0.6 s, along the station's curve. Nothing is drawn in the dark. Of the keyboard's lights only the battery and charging may show.
- **Waking:** by a key or a touch, ten times: the light rises at once, over 0.25 s, and the first new picture is there after 79 to 82 ms. The key or the touch that woke it did nothing else.
- **What holds it on:** her settings open, a question, her answering. A question and a face shown over the network light it.
- **With her agent answering:** a message from a browser, answered in words, left the screen dark; a tap on her nose, answered after it had gone dark, lit it.
- **"Screen off after"** is on the Screen page, 5 minutes by default, as on the unit.
- **Found on the way: touches on her were never told to her on the Tab5,** though the plan has them. They are now, by the unit's own code (`her_touch.c`, shared): six places, two taps, a finger held and a stroke across, each in the right words. A touch on the scene beside her or on the line is not one on her.
- **The unit** passes the same tests, and lying face down as before.

## Restarts while typing Chinese (2026-12-24)

**Verdict: found and fixed, tried on the Tab5.** The Tab5 restarted twice in the owner's hands. The record of the last restart, read by cable, showed the screen's task in the list of candidates, at number 854,242.

- **The hang:** the engine never says that its list has ended; past the end it gives the first candidate again. `chua` (on the way to 穿, 床, 窗) and `eng` have one meaning each, a character the font lacks, so the next one was looked for without end, until the watchdog restarted the Tab5. Eight others (`shei`, `sen`, `dei`, ...) offered the same word again and again. The list now ends at the engine's own count (`pinyin.cpp`).
- **`zanl`** (on the way to 暂留) failed a check in the engine: removing repeated words, it took a repeat of the first candidate for another word. In seven other lists it dropped a word that way (木板, 睡在, 枚举). Fixed in Google's source, marked there.
- **On the computer:** 361 syllables and their beginnings, all 130,321 pairs, and a million random steps of typing, picking and deleting: no hang, no repeat, no word lost.
- **On the Tab5:** `chua`, `chuang`, `eng`, `shei`, `sen`, `zanl` and `zanle` typed; the right words each time, and no restart.
- **Picking a word** could fail another check of the engine (`match_dmi` in `choose`), for two reasons, both fixed in Google's source:
  - **The letters left are read again after a pick,** at times as other syllables: `tunang` is tu nan g, and after 吐 it is nang. The list was still the one for nan g, so it was wrong even where nothing failed. Taking a pick back had the same fault.
  - **A learned word was offered and then not found.** Whether any learned word starts with what is typed was asked of one of them only. All are asked now, so a learned word also takes part in the sentence: 库花, picked as two characters once, comes first the next time.
  - **Found on the way:** a match in the learned words alone kept places in a table of 100 from being freed, and nothing checks its end. With the lookup fixed, a last letter typed and deleted 300 times ran over it for each of 8 learned words; it stays at 8 places now.
- **On the computer, after these:** 780,000 random steps and 480,000 sequences made to find a failing pick: none fails (before, about one step in 40,000). With nothing learned, every list of two syllables is as it was.
- **On the Tab5:** `tunang`, `xinang`, `anang` and `jinang` with the picks that failed, a word taught and picked, and a last letter typed and deleted 240 times: no restart, at most 15 ms of drawing at a time.

## Locations, and what is hers alone to choose (2026-12-24)

**Verdict: works on the Tab5 with her own agent.** Asked in the chat "Shall we go up to the school roof for some air? And maybe put on something warm", Claude-chan put on her sweater and went to the roof by herself, and said so.

- **The pictures:** eleven shared places and three bedrooms, 41 pictures by the local Qwen. A place's other lights are edits of its one picture, about 42 s each, and the place itself does not move. The service draws sides of a multiple of 32, so 16 rows are added for it and cut off again; without them the picture came back stretched.
- **Drawn again, because they could be mistaken:** the classroom's sunset (like its day), the cafe's (like its night), the server room at night (nearly black), a first bedroom (like the living room by day). A prompt that names who lives in a room draws her in it: the prompts describe the room only.
- **Going there:** 0.14 s to read the picture from the card (1.8 MB), 0.35 s to black, 0.35 s up again.
- **The fade:** about 22 steps a second. Through a second whole picture in the PSRAM it was 12. Now strips are darkened in the internal memory, in LVGL's own drawing buffer, which is free between two drawings, and go to the panel while the next is made. What LVGL draws itself (round corners, the time) it tints as much.
- **Tried in the middle of a fade:** the history opened, the settings opened, going twice at once, the screen dark. Each ended in the right place, all lit.
- **The light by the clock:** the time zone set to Japan's made it day within 20 s, and back.
- **Nobody else chooses:** no setting for clothes or place in either device's list; `/wear` and `/go` refuse while her own agent is on, and say why.
- **Her own room:** asked "Can I see your room?", Claude-chan went to her bedroom and told of her books, telescope and daisies. The character changed to DeepSeek-chan, she stood in hers, with the porthole; she went to the beach when asked in Chinese, and changed back, Claude-chan was at the beach.
- **On the unit** (it has no places): its settings no longer list clothes, and asked in the chat she put on her hoodie herself.

## Xiaoman's character (2026-12-24)

**Verdict: she answers as herself, on the computer and on the Tab5; the owner has not read her yet.**

- **From where:** her persona in the Asuna project (`packages/personas/xiaoman/seeds/persona.md`), put into the form of the other girls' characters: light and direct, a wit that is never mean, tidy, fond of small puzzles, free to say no. Her looks are from her character sheet.
- **Not her memory:** what happened in Asuna is not here, and she is told to say so. Asked about it, she did, and offered to listen and write it down.
- **Six messages on the computer,** in Chinese and English: a shopping list sorted by shop, her age worked out from the date, a tired evening answered without a speech.
- **On the Tab5:** asked to see her room, she went there. She was told 21:17 and said eleven o'clock: the model's slip, not the clock's.

## The camera, and its green light (2026-12-24)

**Verdict: the camera works with ESP-IDF 6.1.1 on this Tab5, a chip below revision 3.0.** What M5Stack warned of did not happen, with the driver's version 2.6.0.

- **One picture** (1280 x 720, JPEG, about 85 KB) takes 1.2 s from switched off to switched off again: 0.12 s to start, the first picture at 0.17 s, and a second for it to find the light and the white. More than thirty taken, up to twelve in a row: none failed, no memory lost, and she went on moving.
- **It failed on some starts:** the camera and the screen share one interrupt line, and ESP-IDF adds to such a line only from the core that has it, the one that started the screen. A request from the network runs on either. A picture is now always taken on the screen's core. Forced onto the other, 5 of 5 failed; on the right one 19 of 19 worked, over five restarts.
- **Its light and white** are measured by a part of the driver that is off by default; without it the picture is nearly black and green.
- **Its tuning did not fit this chip,** which has one matrix for colour correction and white balance together and refuses it whole when a value is over 4. The driver's tuning goes over it in a lamp's light and in daylight: the log said 6.03, and there was no white balance at all. `tools/camera/make_tuning.py` makes ours, each light's colour correction held back until it fits.
- **Left: a violet cast,** strongest in the dark parts, seen in a dim room with a lamp and a screen in the picture. Perhaps the sensor's black level, which this chip cannot take away. To be judged in a lit room.
- **The local model sees it:** a corner of a wall or ceiling, the edge of an object on the left, a bright light at the bottom right, a purple hue. 6.5 s at full size, 2.1 s at 640 x 360, with as much understood.
- **The green light** is a short bar in the middle of the screen's right edge, over every page: seen over her, the history and the settings. The lens is beside it, by the measures of the planning station's case (40 mm up, as the screen's middle is). It was a dot in the top right corner first. It stays 2.5 s at least, as a picture is too short to notice. A dark screen lights up first, and if it cannot be shown, no picture is taken.
- **The remote control's `/screen`** left out what lies over all pages, the light too; it shows it now.

## Permissions, and she looks (2026-12-24)

**Verdict: works on the Tab5 with her own agent, every answer tried; the owner has not tried it yet.**

- **On the computer:** given a picture of the kitchen, Xiaoman said what was in it, and in the next turn, without the picture, answered from what she had said. Nothing of a picture is in her transcript. It adds about 250 tokens to a request.
- **Off:** asked "看看我现在在干嘛", she asked for the camera in her own words, with the three answers under them. `GET /camera`, the setting over the network and the answer over the network were each refused, and said why.
- **No:** she pouted and spoke of something else. **No answer in a minute:** she was told, and said so. In neither case did she ask again before she was written to.
- **Once:** she looked, and it was off again. **Always:** she looked without asking, also after a restart, and by herself when told only "guess what is in my hand".
- **Her engine takes no pictures:** she is told she did not see it, and carries on. Written, not tried: both engines here take them.

## Her pictures looked like old photographs (2026-12-24)

**Verdict: fixed, in a room lit by warm lamps; daylight is not tried.** Compared with the owner's own photo of the same ceiling and curtain: white is white, black is black. The photo also shows her picture is upright and not mirrored.

Two faults, one hiding the other:

- **Black was grey.** The sensor adds 65 of 1023 to every pixel, for the chip to take off again; below revision 3.0 the chip cannot. The darkest parts came out at 70 of 255 and violet. Now the sensor adds nothing (`board/camera.c`).
- **There was no white balance.** The driver takes for white only what its calibration lamps gave, and only where it is bright: 500 pixels of this room, where it needs 1200. Then it goes by the nearest of those lamps, not by what it measured. Now white reaches to warmer and dimmer light, 790,000 pixels here, and the balance is by the white measured (`tools/camera/make_tuning.py`).
- **The price:** the chip has one matrix for colour correction and white balance, with values up to 4. In lamp light little is left for the correction, so strong colours are a bit paler than they are.

What she sees is shown at the top right. Tried: while she thinks and answers, under the settings, with a question's answers in its place, gone at the next message and on a dark screen; its memory is given back.

## Closed (2026-12-24)

The owner uses the Tab5 and closed the ADR. Xiaoman's character now comes with the firmware of both devices, as Claude-chan's and DeepSeek-chan's do; checked on both, she can be chosen on each.

**Closed without being tried by anyone:** the camera in daylight and on strong colours; the Wi-Fi turned off and Forget network on the Tab5 (they end the remote control); a cloud engine that refuses pictures.
