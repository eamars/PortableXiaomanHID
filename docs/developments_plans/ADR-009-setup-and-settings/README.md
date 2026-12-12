# ADR-009: Setting up a new unit, and her settings on the device

**Status: Built** (2026-12-12), closed by the owner once its checks passed: every setting changed from the device and the browser and read back, a new unit set up by the QR code from the owner's phone, the power button's menu, power off and on, the pages' feel (`progress.md`). Approved by the owner with the three recommendations (Wi-Fi by the QR code and Espressif's app; her skin follows her face; `xiaoman-<n>` on the network). Copies the Open Weapon Mount Computer firmware's settings pages and girls' skins (its ADR-008, ADR-026), its power button's menu and its Wi-Fi set-up (its ADR-013), on the same board.

## What we want

A unit fresh from the flasher becomes Xiaoman (or Claude-chan, or DeepSeek-chan) talking on someone's network without a developer's computer in the loop for every step, and without the Open Weapon Mount Computer's firmware having been on it first. Whoever holds it can see on the device what it is set to and change it there: its network, her own agent on or off, how the screen turns, the time zone she reads the time in. The same settings are on a page in a browser, where what needs typing (her engine's address) can be typed. The unit can be shut down from it, not only restarted.

Her face stays hers: a touch on her screen is still an event she answers (ADR-008), and no gesture on it opens anything. The settings are reached from the power button.

## The owner's direction (2026-12-12)

- "work on the next ADR for in device configuration and commissioning steps similar to OWMC."
- On the draft: "I don't want to tie the gesture to menu. Perhaps just long button press to open the menu. This should include the shutdown of the unit. Theme to inherit from OWMC girls theme. I also want a switch to turn agent on / off. Settings are also accessible from web."

## What we know (2026-12-12, checked in the code)

**This firmware today:**
- **Wi-Fi** (`main/services/wifi.c`): it joins the network stored in the Wi-Fi driver's own flash area, which the Open Weapon Mount Computer's firmware left there. With none stored it logs "set one up with the Open Weapon Mount Computer's firmware first" and stays off the network; nothing on the unit can be given one.
- **Its name** is fixed, `xiaoman` (`app_cfg.h`): two units on one network would share `xiaoman.local`.
- **Her settings** (`/h/settings.json`: the engine's address, port and model, her character, the time zone) come only from a computer: `xh.py harness-setup` writes them over the remote control and puts in the computer's own address.
- **On the device** there is no page besides her face. Two settings are kept in NVS already: her own agent on or off (`her.c`), and the screen fixed or turning with gravity (`face_view.c`, `body.c`).
- **The flash** (`partitions.csv`): one `face` partition of 5.1 MB holds one girl's pack (2.7 to 4.3 MB); two 4 MB app partitions. Changing girls is an upload from a computer.
- **The power button**: her power service only reads the PMIC (`power.cpp`, ADR-004): no event from the button, no power off.
- **Internal RAM**: 86 KB free, 47 KB at the least, on the unit after 8 hours with her harness running (`/status`, firmware 4fca027b).

**The Open Weapon Mount Computer's firmware** (checked in its code):
- **Settings pages** (`main/ui/core/settings_ui.c`, `value_editor.c`, `ui_confirm.c`): a hub, pages of full-width rows locked to a grid, a full-screen list for a choice, a value editor for a number, a confirmation before a careful change, a red Reset per page. A value is stored when it changes: each module keeps one struct in its own NVS namespace with a CRC, and falls back to its defaults when the record is missing, broken or from an older layout (`common.c`). Two ties to that app: its tile view and its UI bridge's Wi-Fi and battery subjects. There is no text entry anywhere (no keyboard is used).
- **Wi-Fi set-up**: Espressif's SoftAP provisioning (`network_provisioning`, security 1). While the unit has no network, the Wi-Fi page shows a QR code; Espressif's provisioning app on a phone reads it, joins the unit's access point `OWMC_<n>` and hands it the network. The driver keeps it. "Forget network" clears it. The radio gives up after 10 minutes unconnected, until switched on again.
- **The unit number**: 7 decimal digits from the Bluetooth MAC; the access point is `OWMC_<n>`, the mDNS name `owmc-<n>`, shown with the address on the Wi-Fi page.
- **First start**: no wizard; every module writes its defaults, and Wi-Fi comes up offering set-up. Calibrations are reached from their pages, never forced at start.
- **The power button**: its PMIC service (`pmic_axp2101.cpp`) takes the chip's long-press interrupt and owns the power off; held, the button opens a menu over every view (Reboot, Power off, Cancel, `power_page.c`). The settings are a tile reached by a swipe.
- **The girls' skins** (its ADR-026, `ui_theme.c`, `skin_trims`): Standard, Claude and DeepSeek, each a palette (the screens kept dark for the AMOLED, the four button colours) and her glossed button trims, from the user manual's girl editions; worn from start, chosen in Settings › Screen. The art is non-commercial (the DeepSeek whale girl CC BY-NC-SA 4.0, 上善无形 / ZipZipPipe; the Claude girl fan-made); the owner ships them in public releases.
- **Updates** (its ADR-015): checked from a local host, then the repository's latest GitHub release; needs only Wi-Fi.

## What we do

1. **One number per unit, in every name**: the Open Weapon Mount Computer's 7 digits from the Bluetooth MAC; the unit answers at `xiaoman-<n>.local`, its set-up access point is `XIAOMAN_<n>`, and both show on its Wi-Fi page. `xh.py` gets `find` (the units on the network, by mDNS), and with no `--host` uses the one it finds, so the tools keep working with one unit as today.
2. **The power button's menu**: her power service takes the button's long press and the power off, from the Open Weapon Mount Computer's PMIC service (it stays the only code talking to the chip). Held, the button opens a menu over her face: Settings, Restart, Power off, Cancel. Power off shuts the unit down; the button brings it back. No gesture on the screen opens anything.
3. **Her settings pages on the device**, from the Open Weapon Mount Computer's settings pages (copied into `ui/core/`, its two ties replaced by our own Wi-Fi and battery state), in its girls' skins: Claude-chan wears the Claude skin, DeepSeek-chan the DeepSeek skin, Xiaoman the Standard (there is no skin of hers). The skin follows the girl whose face is on the unit (`bake_board.py` writes her name into her pack), so it is not a setting. The pages:
   - **Her**: first, her agent, a switch: on, she answers her events and the chat; off, nothing on the unit answers them, for another agent to drive her (today's `/her`). Then her engine, its address and whether it answers; her character (which girl's settings she runs); the time zone, from a list.
   - **Wi-Fi**: connected or not, the network, her name and address; while no network is stored, the set-up QR code; Forget network (asks first); Wi-Fi on or off.
   - **Screen**: turns with gravity, or fixed in portrait or landscape (today's `/rotate`).
   - **Unit**: the firmware's version, the battery, Restart, and Reset every setting (asks first).
   Described once, in one table (`main/app/settings.c`) that the device's pages and the browser's page are both built from; each setting stays stored where its module keeps it (her agent's switch and the screen's turning in their NVS keys, Wi-Fi on or off in its own, her engine in `/h/settings.json`), so nothing moves and a unit of today keeps its settings. (Changed while building, 2026-12-12: the Open Weapon Mount Computer's records would have moved two NVS keys and her engine's file into a second copy for no gain.)
4. **Wi-Fi set-up as the Open Weapon Mount Computer's**: SoftAP provisioning with the QR code, from a phone with Espressif's provisioning app. On a start with no network stored she shows the QR code in place of her bubble, with one line saying what it is for, until she is on a network or someone closes it; once set up it never shows at start again.
5. **Her settings in a browser** (`GET /settings`, beside `/chat`): every setting of the device's pages (her agent's switch, her engine, character and time zone, the screen's turning, Wi-Fi on or off, Forget network, Restart, Reset), and what is typed (her engine's address, port and model), in one page any phone or computer on her network can open. It reads and writes the same records as the device's pages: a change made on one shows on the other. Her engine's fields write `/h/settings.json` and reload her, as `harness-setup` does; `harness-setup` stays, for a developer at the computer. As the rest of the remote control, it has no password (the trust of being on her network).
6. **The steps for a new unit**, written down in `docs/setting_up_a_unit.md` and each visible on the device as it is done:
   1. Flash it over USB (`idf.py flash`: firmware, partition table, her face).
   2. Start it: her face, and the QR code offering set-up.
   3. Give it the network with the phone app: the Wi-Fi page shows the network, `xiaoman-<n>.local` and the address.
   4. Open `http://xiaoman-<n>.local/settings` and give her engine and time zone: the Her page shows her engine answering.
   5. Say hello in the chat: she answers and her face changes.

**Not in this ADR:**
- **Updates from GitHub**, as the Open Weapon Mount Computer does: its own ADR, next, once a unit runs away from the developer's computer (today `xh.py ota` serves).
- **More than one girl's face on a unit**: the face partition holds one pack; switching girls stays an upload.
- **Calibrating her IMU**: her body uses gravity's direction and motion only; nothing she does needs it.

## How the unit shows it works

- A unit erased over USB and flashed comes up with her face and the set-up QR code; the phone app gives it the network, and its Wi-Fi page then shows `xiaoman-<n>.local` and the address, without the Open Weapon Mount Computer's firmware ever having been on it.
- The settings page, filled from a phone, makes her answer in the chat; the Her page shows her engine answering, and not answering once the engine is stopped.
- Her agent switched off on the device, then on in the browser: each shows on the other; while off, a touch reaches only the events feed and nothing on the unit answers the chat.
- Power off from the menu shuts the unit down: the screen dark, nothing answering on the network, the battery's charge kept overnight; the button starts it again into her face.
- Each girl's pages wear her skin: Claude-chan's and DeepSeek-chan's as the Open Weapon Mount Computer draws them (screens of the two compared), Xiaoman's the Standard.
- Each setting changed on the device is kept across a restart; Reset puts back the defaults; a unit with today's NVS keeps her agent's switch and the screen's turning.
- Holding the power button opens the menu over her face; touches, strokes and holds on her face still reach her as events, and none opens a page.
- Internal RAM at start stays within 2 KB of today's with the pages closed.

## Decisions for the owner (taken 2026-12-12: each as recommended)

- **How Wi-Fi is given** (step 4). Recommended: the Open Weapon Mount Computer's SoftAP provisioning with the QR code, one way for both products, its code proven on this board. Its cost: a phone needs Espressif's provisioning app. The other way, a captive portal (the phone joins `XIAOMAN_<n>` and a page asks for the network), needs no app but is new code to own (a DNS catch-all, the page, a scan), and some phones do not open the page by themselves.
- **Her skin follows her face** (step 3). Recommended: the girl on the unit wears her own skin, no setting. Its cost: the Standard skin can't be put on Claude-chan or DeepSeek-chan. The other way, a Skin row as the Open Weapon Mount Computer has, is one more setting that can disagree with her face.
- **Her name on the network** (step 1). Recommended: `xiaoman-<n>`, so two units can share a network. Its cost: `xiaoman.local` stops answering, so every tool and note that names it changes (`xh.py` finds the unit by itself).
