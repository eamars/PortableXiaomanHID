# ADR-015: Her on the Tab5, a visual novel you type to

**Status: Open** (2026-12-24): approved by the owner, with DeepSeek-chan as the first girl. Step 1 is done; what was measured: [progress.md](progress.md).

## What we want

A second device for her: the M5Stack Tab5, with its larger screen and its keyboard. She stands on the left of the screen, animated as on the unit, and you talk to her as in a visual novel (galgame): her words in a text box with her name on it, a line to type in, Chinese or English, and a history of everything said, with her thinking in it.

It is an application the planning station's loader starts from the SD card, beside the station itself (the Open Weapon Mount Computer firmware's ADR-035, step 9). It uses this project's code; the web interface stays as it is.

## The owner's direction (2026-12-23 and 24)

- A second target in this project, following ADR-035 of the Open Weapon Mount Computer firmware, supporting the station's bootloader. The existing code is used, built for the Tab5.
- The application uses the keyboard, her animation, and shows the agent's interface on the main display. The web interface is unchanged.
- The screens are designed after the galgame, her on the left.
- Chinese input.
- Her thinking is not shown by default. A tap on the dialog opens the dialog history, as a galgame has, and that shows the thinking and the rest, like a log.
- "Not flash, you shall utilize the SD card."
- The camera, the speaker, the microphone and other ways in come later: the application first.
- With the keyboard present, the on-screen keyboard is not shown. (Later on 2026-12-24: there is none. The keyboard is fixed in the case with the Tab5.)
- The motion sensor does not fit a device held and typed on: on the Tab5 it stays off (2026-12-24).
- DeepSeek-chan first. The local Qwen image service may make what pictures are needed, such as the background.
- The scene behind her fits her: a maid at home or in a server room; no great effort there. Later perhaps a change of settings, as a real galgame has.
- (Later on 2026-12-24) What is behind her is called her **location**. The locations are shared by all the girls, and there are several real ones, as in a galgame, each by day, at sunset and at night. They must be easy to tell apart, by their pictures and by their names.
- (The same day) Each girl has a bedroom of her own, in a style that fits her personality and her background.
- (The same day) Going from one place to another is shown as a galgame does, the picture going dark and coming back.
- (The same day) What she wears and where she is are hers alone to choose, through her agent. The user has no setting for them.
- (The same day) Xiaoman's character and her sight are part of bringing up the Tab5.
- (The same day) While the camera is in use, a green light on the screen says so, as on an iPhone: a short bar beside the lens, at the exact middle of the right edge.
- (The same day) What she may use needs a permission. Each has its setting: allow once, always allow, off; and she can ask for one she does not have when she needs it.
- The keyboard's two lights show her model's status and other information, by a colour code, as the planning station uses them.

## The screens

Drawn at the Tab5's own 1280 × 720 from her real layers, by [mockup/make_mockup.py](mockup/make_mockup.py). The firmware matches them. The name on the box is the one of whoever answers.

| | |
|---|---|
| ![Talking](mockup/1_talking.png) | ![Working](mockup/2_working.png) |
| **Talking.** Her words appear in the box as they come. | **Working.** Your line stays in the box with moving dots until her words begin. Her face thinks; no thinking is shown. |
| ![Typing](mockup/3_typing.png) | ![Choices](mockup/4_choices.png) |
| **Typing Chinese.** What the pinyin can mean, above the line. | **Her questions** as choices. Her own pick is outlined; it stands if nobody answers in time. |
| ![History](mockup/5_history.png) | ![Settings](mockup/7_settings.png) |
| **History.** Both sides, her thinking, her tools, what happened to her. | **Settings,** in place of the box and the line; she stays in view. |
| ![A choice](mockup/8_settings_choice.png) | ![Typed](mockup/9_settings_typed.png) |
| **A choice.** What you pick is made at once. | **Typed on the keyboard.** Enter saves. |
| ![The Tab5's own page](mockup/10_settings_tab5.png) | |
| **The Tab5's own page,** with Applications. | |

How they behave:

- **The box** holds three lines. A longer answer scrolls as it comes, its newest line in view; the whole of it is in the history. A tap anywhere on the box opens the history. While your line has no answer because something is wrong (her engine cannot be reached, her agent is off), the box says what, in its place.
- **The history** opens at its end, scrolls by a finger or the up and down arrows, and closes by Esc or its arrow. While it is open, new lines join it.
- **The input line** takes the keys at once, on every screen but the history and the settings; nothing has to be tapped first. Enter sends. What is typed while she is working is sent after, as on the chat page; with four messages waiting the next stays in the line, and the line says so. It takes 1,000 bytes, about 330 Chinese characters: its right end says how many more fit from the last 30 on, then "Full". A line longer than the screen moves along with the cursor.
- **Chinese:** letters are pinyin until picked. Space takes the first, 1 to 5 the others, the left and right arrows more of them, Enter the letters as typed, Esc none. A finger picks too, and the arrow at the bar's end shows more. A sentence may be typed on without picking: past nine syllables its first words are taken as they are likeliest. A mark (，。？！) takes the first and follows it. The 中 button, or Ctrl and Space, changes to English and back; the last one used is kept.
- **Her questions** stand in the box in her name; the choices come once it has been read out. They are picked by a tap, or by the up and down arrows and Enter while the input line is empty. A line under her own pick runs out with the time. Your pick then stands in the box as your line until she answers. Typing to her stays possible. A question without choices takes the line you type as its answer, and the line says "Your answer". A question that would not fit the box, or an answer longer than its button, is refused, and she is told why.
- **A touch on her** is a touch she feels, told to her agent in words, as on the unit (ADR-008). A touch on the box, the line or a choice is not.
- **The gear** opens her settings: the same table as the unit's (`settings.c`), and Applications, which goes to the loader. By finger, or by the arrows, Enter and Esc. What cannot be undone by picking again asks first. What she says meanwhile, and her questions, wait until they are closed; her question's time runs on.

## The keyboard's lights

Under the bottom row are two small lights of any colour. They are for when you do not look at the screen: is she done, does she need me, is something wrong. **The left one is hers, the right one the Tab5's.** Of the states that hold at once, the uppermost in the table shows.

![The lights' colours](mockup/lights.gif)

| Left: her | | Right: the Tab5 | |
|---|---|---|---|
| **Red** | Trouble: her engine did not answer. Until it next does | **Red, blinking fast** | The battery at 5 % or less |
| **Yellow, blinking** | She asks you something, and waits | **Red, blinking** | The battery at 15 % or less |
| **White** | Talking: her words are coming | **Cyan, blinking slowly** | No Wi-Fi: connecting, or to be set up |
| **Violet, breathing** | Thinking: she has your message | **Orange** | The line takes Chinese (pinyin) |
| **The girl's own colour** | Ready. DeepSeek-chan blue, Claude-chan orange | **Green** | Charging |
| Dark | The screen is dark, or her agent is off | Dark | Nothing to say |

- **What blinks asks for you;** what is steady only tells.
- **The same as on the station,** whose keyboard this also is: red for the battery, green for charging, cyan for Wi-Fi, the skin's colour at rest. One difference: with Wi-Fi connected the light is dark here, not cyan, so it is free for Chinese.
- With the screen dark, only the battery and charging show: nothing else lights a room at night.
- The remote control's `/status` says what each light shows and why.

## What we know (2026-12-23, measured or checked in the code)

### The Tab5 and its loader

- The station's firmware already runs the Tab5's panel, touch, keyboard, card, Wi-Fi and battery with our ESP-IDF (6.1.1). It draws in landscape, the P4's pixel hardware turning each part drawn; a whole new page takes 80 to 115 ms, a scrolling frame about 22 ms.
- **The loader** takes an application as one merged firmware file in the card's `apps/`. The flash below `0xE60000` is the application's, with its own partition table; the bootloader stays the station's.
- **What the loader keeps when applications are changed:** the settings (NVS), copied to the card. **Other areas are not always kept:** the application is saved whole only when the card has no file of the same build. Her memory in flash would be lost the first time the station is loaded over her.
- **So whatever is in NVS is also on the card,** her engine's key included, once another application has been loaded.
- The network's name and password are kept by the Tab5's radio chip, one for every application: a Tab5 the station has put on Wi-Fi needs no set-up here, and Forget network here forgets it for the station too.
- The radio chip's firmware must match the application's (ESP-Hosted 3.x). The station puts its own on it.
- The Tab5's motion sensor is a BMI270; its driver comes with the board's package, and gives the motion only. The unit's sensor recognises knocks, shakes and being picked up by itself.

### Her

- **Her harness streams already** (`hx_ui_t`: her words, her thinking, her tools). On the unit the bubble gets her words only at the turn's end; the chat's text gets everything as it comes, each kind marked, and the web page's chat is drawn from it (`her_chat_read`).
- **The chat's text is 48 KB in memory, and empty after a restart.** Her transcripts keep every message.
- **Her pictures are large enough:** at the Tab5's full height her layers are still drawn at 58 to 66 % of their size.
- **Her pack at that size** (her layers baked for 540 × 720, with her whole wardrobe): Xiaoman 4.7 MB, Claude-chan 4.2, DeepSeek-chan 3.8.
- **Her outline is cut on black:** the bake lays what turns behind her face on an opaque black ground (`back`), so today nothing can stand behind her.
- **Three times the pixels** of the unit's screen (388,800 against 127,680). Composing takes 4 to 5 ms a frame on the unit on average, 20 ms at most; on the Tab5 it is not measured.
- **Xiaoman has a face and no character;** Claude-chan and DeepSeek-chan have both.

### Chinese

- **LVGL's own pinyin input does not serve:** it offers single characters, never words; its built-in dictionary is small and mostly traditional and Japanese forms (爱 is not in it, 愛 is); it reads LVGL's on-screen keyboard only.
- **Google's pinyin engine** (Android's PinyinIME, C++, Apache 2.0; Qt's virtual keyboard uses it) knows words and phrases, with a dictionary of 1.07 MB. No port to an ESP32 was found.
- **The font:** Noto Sans SC with GB2312's 6,763 characters, 2 bits a pixel, is 1.0 MB at 24 px and 1.5 MB at 30 px.

## What we do

### Where the code goes

As in ADR-035: **a device is a folder, never a switch.**

```
devices/face/     today's unit: its main/, sdkconfig.defaults*, partitions.csv, dependencies.lock, own drivers
devices/tab5/     the Tab5: the same shape
components/       what both use
harness/  tools/  docs/     as now
```

- **What both use moves to `components/`, and is one code:** her agent's service (`her`), her events, her questions, the settings' table, her face's engine (the pack, the composer, and her animation, now inside `face_view.c`), the web interface, the log. None of it includes a board. What a device must supply (its storage, its power, its body, its screen's size) it fills in through a small header, as the harness does with `plat.h`.
- **Each device keeps** its board, its body's sensor (the unit's; the Tab5 uses none), its views, its layouts.
- **The Tab5's board code** (panel, touch, keyboard, card, radio) is copied from the station's, as the first board's was from the Open Weapon Mount Computer's, so this repository builds on its own. Each copied file names where it came from.
- **`face_view.c` is the one real cut:** her animation (expressions, blinks, glances, talking, her bangs) becomes the shared part; the bubble and the unit's layouts stay the unit's.

### On the card

Only the application is in the flash. All of hers is in one folder on the card:

```
apps/Xiaoman.bin              the application, for the loader
xiaoman/faces/<name>.bin      each girl's pack for the Tab5
xiaoman/fonts/, xiaoman/pinyin/
xiaoman/her/                  her storage: what the unit has at /h
```

- **Loaded into the Tab5's memory at start:** one girl, the fonts and the dictionary are about 8 MB of its 32. Nothing is drawn from the card. A new pack takes a restart, as on the unit.
- **Her memory on the card survives** changing applications, an update and a new partition table. It is the Tab5's own, apart from the unit's; `xh.py backup` and `restore` can carry one to the other.
- **A power cut must not lose it.** The card is FAT, which cannot replace a file in one step as LittleFS can: a file is written whole beside the old one, then takes its place, and a start finishes a change that was interrupted, as the station's card does.
- **No card, or not hers:** the screen says so, in words, with the font built into the firmware ("No SD card. Her pictures and her memory are on it."). She does not start without her memory, as if she had none.
- **The flash** has the station's map: two slots of 7 MB, so an update over Wi-Fi proves itself or goes back, as on the unit.

### Her picture

- **One new layout, `tab5`,** in the bake, the renderer and the checks: her place and size as the mockup has them. The unit's packs do not change.
- **Her location behind her:** `back` keeps its soft edge in the Tab5's pack, and the composer starts each frame from the picture under her instead of black.
- **Eleven places shared by the girls:** the living room, the kitchen, a classroom, the school's roof, a library, a cafe, a park, a shopping street, a beach, a shrine and a server room. **And her bedroom, each girl's own:** Claude-chan's is full of books, with a telescope and orange daisies; DeepSeek-chan's is like a room under the sea, with a porthole and a big plush whale; Xiaoman's is black and white with a line of green light, after her pictures alone, since she has no character yet.
- **Three pictures of each:** by day, at sunset and at night (the server room has no window, so no sunset); the clock picks. A picture holds its place's words too, so the card alone says what there is.
- **From one to another:** she and the place fade to black in 0.35 s, and the new place comes up in as long; the box, the line and the time stay lit, so reading and typing go on. The clock's light changes the same way, over 1.2 s each. With the screen dark, or under the history, she is simply there.
- **The time, the battery and the gear** stand on a dark plate, to be read before a bright window.
- **She goes there by herself,** with her `go` tool, as she dresses with `dress`: when the talk leads there, when she is asked and wants to, or when she feels like it. Where she is stays over a restart and a change of girl. She is told where she is, and in what light, when she looks at the device's status.
- **Nobody else chooses:** no page and no settings request changes her clothes or her place. The network may while her own agent is off, for another agent that drives her (ADR-008).
- **The box, the line and the choices are solid,** not glass: glass is drawn again whenever what is behind it moves, and she always moves.

### Her words and the history

- **The box and the history read the same chat text as the web page.** One source: what the page shows and what the history shows cannot differ. The box shows only your last line and her words, and keeps its size: what is longer moves up inside it.
- **If she takes words back** (her engine declined part way, or she lets it pass), they leave the box; the history says so, as the page does.
- **After a restart the history is filled from her transcripts,** the end of her current conversation, so it is not empty.

### Chinese input

- **Google's engine as a component,** its source pinned to one version, its licence with it, behind a small interface of ours (letters in, candidates out). Only characters the font has are offered.
- It learns the words you pick; what it learned is kept on the card.

### The web interface

- **Unchanged:** the same pages, commands and answers, and `xh.py` drives both devices. A face uploaded (`/face`) is written to the card. `/screen` gives the Tab5's own size.
- **Its settings page** (`/settings`; done) is built from the settings' table, so it lists what the device has: the charging settings of the unit's power chip are not on the Tab5, and Applications is not on the unit.

### Its body and its screen

- **She does not feel being moved,** and is told so: the motion sensor is not used (the owner's decision). It cannot tell a hand set down on the case to type from a knock, and no event beats a false one. A touch on her on the screen she feels. The screen does not turn: always the one landscape, the keyboard below it.
- **Standby** as the unit's (ADR-012): dimmed, then dark with nobody there. A key lights it too, and that first key does nothing else, as the first touch does. While she answers, asks, or her settings are open, it stays on. Her words to somebody's browser leave a dark screen dark; words to whoever is at the Tab5 light it.

## Steps

One at a time; each ends on the real device.

1. **The pinyin probe, on the computer.** (Done.) Google's engine built for Windows and given twenty everyday sentences as pinyin. Done when their words come among the first five; if they don't, another engine is found before anything is built on this one.
2. **Room for two devices.** (Done.) The unit's project moves to `devices/face`, the shared parts to `components/`. Nothing about her changes: the unit is updated over Wi-Fi, and `check_board.py` and `bench_board.py` agree with before.
3. **The Tab5 starts.** (Done.) From the loader: its screen, touch, keyboard, card and Wi-Fi, and the web interface answering `xh.py`. Loading the station and coming back both work.
4. **She is on it.** (Done.) Her pack from the card, the picture behind her, her expressions and blinks as in the mockup. Her frame time is measured here.
5. **You talk to her.** (Works; the owner tries it.) The box, the input line in English, the history, her agent with her memory on the card, the keyboard's lights. **From here it is usable, and the owner tries it.**
6. **Chinese,** and its light. (Works on the hardware keyboard; the owner tries it.)
7. **The rest of the screens:** choices (done), settings and Applications (done), standby (done).
8. **Xiaoman is herself.** (Works; the owner reads and corrects her.) Her character, from who she is in the Asuna project.
9. **The camera starts,** with the green light while it is on. (Works; its colours are to be seen in a lit room.)
10. **Permissions, and she looks.** (Works; the owner tries it. "Her sight" below.)

## Her sight, with permission

- **She has a tool to look,** as she has one to dress and one to go: it takes one picture, which she sees. She uses it when she is asked to, or when she wants to.
- **The camera needs a permission,** and it starts Off. In her settings, a page Permissions with one row for each thing that needs one; the camera is the first, the microphone the next when there is one.
  - **Off:** no picture. When she wants one she asks, on the screen, in the words of what she wants it for: allow once, always allow, no. The words are hers; the answers are not, and name the camera, so what is allowed is always plain.
  - **Allow once:** the next picture, then it is Off again.
  - **Always allow:** she looks without asking.
- **After a No,** or no answer in a minute, she is told so, and cannot ask again before the user next writes to her: a No is not to be worn down.
- **It is the camera's, not hers:** whoever asks, her own agent, another one or the computer over the network, needs the same permission.
- **Only somebody at the Tab5 gives it:** the settings page in a browser shows it and cannot change it, and her question is not answered over the network. The remote control has a stand-in for a finger (`/press`), for tests, which can: it is as far as this goes while anyone on the network can also install a firmware.
- **It replaces** the earlier direction that pictures need no permission in this project (ADR-002).
- **The picture is sent small** (640 × 360, about 20 KB) and is not kept, on the card or in her conversation: it goes with each request of the turn she looks in, and what she remembers is her own words about it.
- **You see what she sees:** the same picture, at the top right, from when she looks until you write to her again or the screen goes dark. It gives way to the answers of a question and to the settings.

## How the device shows it works

- **Her face:** 30 frames a second or more while she rests and talks, also while her words stream; each state on the screen as `render.py` draws it.
- **A key** shows in the input line within 50 ms, also while she is answering.
- **A conversation** in Chinese, typed on the keyboard: her words stream, the thinking is nowhere but in the history, and the history agrees with the web page.
- **Her memory** is whole after: the station loaded and her loaded again; an update over Wi-Fi; the power cut twenty times while she writes (by the remote control, not by hand).
- **No card, and a card without her folder:** the screen says which.
- **The unit** does everything as before, from its new folder.

## Not in this ADR

These come next, each as its own ADR, and are in the index's Parked table so they are not forgotten:

- **Her voice and her hearing:** the Tab5's speaker and microphones.
- **A link between the unit and the Tab5,** or one memory for both.

## Decided by the owner (2026-12-24)

1. **DeepSeek-chan is on the Tab5 first.** She has a face and a character, so the name on the box, the face and the words are one girl. Claude-chan follows with her own pack; Xiaoman had no character then, and needs one, approved by the owner, before she answers under her own name (step 8).
2. **Choosing a character changes the face too, on the Tab5.** All three packs fit on the card, so nothing needs uploading, and face and character can no longer disagree. On the unit, which holds one face, it stays as it is.

To know: **a cloud engine's key will be readable on the card** once another application has been loaded, because the loader copies the settings there. With the local engine there is no key. A lost card with a key on it means making a new key.
