# ADR-009: progress

## 2026-12-12: Names, the settings table, the browser page (steps 1, 5)

- **One number per unit:** 7 digits from the Bluetooth MAC, as the Open Weapon Mount Computer's. The unit answers at `xiaoman-<n>.local` and offers `_xiaoman._tcp`; `xh.py find` lists the units, and without `--host` the tools use the one found.
- **One table of her settings** (`main/app/settings.c`): each a key, its page, label, a line on what it does, its kind (switch, choice, text, number, action, status), whether it asks first, and how it is read and set. Each stays stored where its module keeps it (see the README, step 3).
- **`/settings` in a browser:** the same table, grouped by page; careful changes ask first; a refused value says why (a port out of range, a time zone not offered, an unknown key).
- **On the unit:** her agent off and on, the screen to portrait and back to gravity, the time zone to UTC and back, her character to DeepSeek-chan and back, each through the page's endpoint; `/her` and her `settings.json` agree after each, and the file keeps its other keys.

## 2026-12-12: The power button's menu, her pages on the device (steps 2, 3)

- **The button:** held a second, the chip raises its long-press line; her power service (still the only code talking to the chip) opens the menu: Settings, Restart, Power off, Cancel. Power off cuts the battery's path and shuts the chip down; a press starts it again. A 10 s hold restarts a unit that does not answer, as the chip does by itself.
- **Her pages:** the Open Weapon Mount Computer's settings pages, value editor, confirmation and theme, copied into `ui/core/` with its button trims (`skins/`). Pages: Her, Wi-Fi, Screen, Unit, built from the table each time they open (her storage is mounted after the pages are made). Her skin follows her pack's `name`: Claude-chan's and DeepSeek-chan's as the Open Weapon Mount Computer's, Xiaoman's the Standard.
- **A fault found on the way:** turning the screen cleared the whole screen, which would have taken the menu and pages with it; her face now lives on its own object.
- **On the unit:** screens through `/ui` in portrait and landscape: the menu, the hub, Her, the character list, Unit and Screen in Claude-chan's skin. The button's hold and the power off are not yet proven by a hand.

## 2026-12-12: Wi-Fi set-up by the QR code (step 4), the steps for a new unit (step 6)

- **Set-up:** with no network stored, the unit runs Espressif's SoftAP provisioning (security 1, access point `XIAOMAN_<n>`, a new proof each start, its pages on the remote control's own server), and at that start opens the Set up page: the QR code and one line on what it is for. The page closes by itself once she is on a network. The remote control and her agent start whether or not there is a network.
- **Wi-Fi page:** status in words, name, address, the QR code while setting up, Wi-Fi on or off (kept), Forget network (asks first; restarts into set-up). The same rows in the browser.
- **Her characters in the firmware:** `harness/characters/*.md` are built in and written to her storage when missing, so a fresh unit can be given her engine from the browser alone; an uploaded one is kept. Choosing her character now changes her name in the chat too.
- **Internal RAM:** free at start 84.6 KB, 49.9 KB at the least (86.0 and 47.9 before this ADR): the power task's stack moved to PSRAM, and the set-up's access point is made only while setting up.
- **On the unit** (firmware c1adfd9f305aeec2, with a network stored): it joins as before; the Set up page's QR code, read back from the unit's own screen in portrait and landscape, decodes to the provisioning app's text with its access point. Not proven: the start with no network and the phone app giving it one (the unit's network would be erased, and the phone is the owner's).
- **`docs/setting_up_a_unit.md`:** from the flasher to talking, each step with what the unit shows. AGENTS.md now names `xiaoman-<n>.local`, `xh.py find`, the settings table and pages.

## 2026-12-12: The Open Weapon Mount Computer's PMIC settings (the owner's request, after step 6)

- **The chip set up as that firmware sets it**, at every start, so a unit never run with it is the same: the unused outputs off, DCDC1's under- and over-voltage power off on, the hard cut-off at 3.0 V, the charger's system supply floor at 4.1 V (without it USB, which reaches the chip at 4.6 V, left it charging with next to no current), pre-charge and termination at 100 mA, the board's thermistor read as an input only, the charge LED by the charger, the low-battery levels at 10% and 5%. Until now this firmware relied on the chip still holding what that firmware had written.
- **Low battery:** on battery, at 5% or less with the cell under 3.6 V on two readings in a row, the unit powers off cleanly, as that firmware does.
- **Power page**, on the device and in the browser: the readings (battery, USB, system supply, the board's temperature), USB current limit, charge current and charge voltage (each asks first, in that firmware's words), Reset Power. Kept in NVS and written to the chip at start and when changed; defaults 1000 mA from USB, 500 mA to 4.2 V. The battery row left the Unit page for it.
- **Not taken** (the owner agreed): that firmware's idle and sleep timeouts. They belong to its low-power mode, not the chip, and her face has no idle state; face down is her sleep.
- **On the unit** (firmware cacec2a074b3e8ce): the read-back shows the system floor at 4.1 V, the cut-off at 3.0 V, the thermistor as an input, termination at 100 mA. Charge current set to 300 mA reached the chip at once and again after a restart; 5 V was refused; Reset Power put back 1000 mA, 500 mA, 4.2 V. On USB the battery rose from 3682 to 3714 mV across the checks. The board read 51–54 °C. Internal RAM unchanged.

## 2026-12-12: Her face paused under the menu and pages (the owner saw the menu lag)

- **Why it lagged:** her face's clock ran under the menu: in 30 s, 210 frames composed (17 ms each, 32 ms at worst) and 201 redraws (24 ms, 48 ms at worst; 33 of the whole screen), each repainting the menu, all on the task that answers its taps.
- **Now** a page over her face pauses her clock (as her sleep face down does), and she is drawn whole again the moment the last page goes. Under the menu in 30 s: no redraws at all. Under the Power page in 20 s: 40 small redraws (its readings), no composing. Closed: her face whole, and moving again.

## 2026-12-12: Every setting on the device, checked by pressing it (the owner could not save the USB limit)

- **No setting saved from the device:** every change made on the device's pages restarted the unit before it was stored (the browser's were fine). Two breaks of one rule, that the screen's task must not touch flash, its stack being in PSRAM, which a flash access switches off:
  - **writing:** each setting was stored from the screen's task. Every change, from the device or the browser, now goes to one settings task with its stack in internal RAM, which also keeps two changes from writing one file at once; the browser waits for its answer, the device does not.
  - **reading:** the Her page read her settings and characters from her storage on the screen's task, harmless while the file cache held them, a crash right after a write. Her service now keeps them in memory, read again when she is opened, reloaded or a setting is written.
- **A crash had emptied her settings file** part way through rewriting it, and the next changes rewrote it from nothing: her engine was gone and her agent could not start. Her settings are now written whole beside the file and put in its place (as an upload already was), and at start a whole new file left between the two steps is taken. Restored with `xh.py harness-setup`.
- **A careful switch did not ask on the device:** Wi-Fi off went off at once (and stayed off, needing the owner's hand to turn it on). Careful switches now ask, in their own words; Forget network says what follows.
- **The browser page** showed Unit twice (the table out of page order): fixed.
- **To check it on the unit without a hand:** `POST /press` presses the screen through LVGL's own touch input; the start-up log names why the unit last stopped (a crash shows there without a cable).
- **On the unit** (firmware 221b054c96e7f47b), each by pressing the device's pages, read back through `/settings/list`, the unit up throughout: her agent off and on, her character to DeepSeek-chan and back, her time zone, the screen's turning, the USB limit, charge current and voltage, Reset Power, Reset settings; the Wi-Fi switch and Forget network ask (answered Cancel); Restart from the Unit page and from the menu (the log: restarted, not crashed); the menu's Cancel and Settings; Back page by page to her face. In the browser: every page shown with its values, a change made there. Her settings keep all 17 keys through changes from both.
- **Internal RAM:** LVGL's two drawing tasks had 8 KB of stack each and used 1.6 KB; at 4 KB, free at start is 88.2 KB, 52.9 KB at the least (86.0 and 47.9 before this ADR), with the settings task's 4 KB in.

## 2026-12-12: The owner's set-up by the QR code; the pages laggy again

- **Forget network then left the unit in a boot loop** (read on its serial port): the set-up's pages were registered on the remote control's server through a handle passed by value where protocomm takes its address (`httpd_handle_t *`), and every start with no network stored crashed there; the one path not run before the owner ran it. Fixed and flashed over USB (`idf.py app-flash`: the app alone, her face and storage kept).
- **Set-up by the QR code, proven by the owner's phone:** from no network stored, ESP SoftAP Prov gave it the network; the log shows the network received, joined, set-up done, and the unit back at its `xiaoman-<n>.local`.
- **The pages laggy again** (the owner, on the settings pages): her face was still drawn under them whenever something other than her clock asked: her agent's expressions, her speech's move to the talk layout (run by LVGL's own clock, redrawing the whole screen under the page for its length), a turn of the screen. Now, while a page covers her, composing her and asking LVGL to redraw her do nothing whoever asks, a move goes straight to its end (one running when a page opens ends at once), and she is drawn whole when the last page goes. The Power page read the battery chip over I2C on the screen's task every half second; the power task now keeps the readings (every 2 s) and the page shows its copy.
- **Measured** (a page open, her agent answering under it, five turns): no face composed under the page; the screen's longest redraw 5.6–5.8 ms each turn (82–86 ms before); the pages' refresh about 1–2 ms (logged every 10 s, `SettingsUI`). Left: a stall of tens of milliseconds now and then when her storage is written (once 53 ms, while she saved a memory note): writing flash holds the screen's core; ADR-010's step on flash.

## 2026-12-12: Closed

The owner's own checks passed on the unit: set-up by the QR code from no network stored (the phone app), the power button held opening the menu and Cancel closing it, Power off from the menu and on again by the button, and the settings pages by hand, no longer laggy. Every step built; ADR-009 is Built. Left for ADR-010: the stall of tens of milliseconds while her storage is written.
