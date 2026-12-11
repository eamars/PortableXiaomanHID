# ADR-009: Setting up a new unit, and her settings on the device

**Status: Draft** (2026-12-12), not approved. Copies the Open Weapon Mount Computer firmware's settings pages (its ADR-008, ADR-026) and Wi-Fi set-up (its ADR-013), on the same board.

## What we want

A unit fresh from the flasher becomes Xiaoman (or Claude-chan, or DeepSeek-chan) talking on someone's network without a developer's computer in the loop for every step, and without the Open Weapon Mount Computer's firmware having been on it first. Whoever holds it can see on the device what it is set to and change what can be changed there: its network, her own agent on or off, how the screen turns, the time zone she reads the time in. What needs typing (her engine's address) has a page to type it on.

Her face stays hers: a touch on her screen is still an event she answers (ADR-008). The settings are reached in a way that is not a touch on her.

## The owner's direction (2026-12-12)

- "work on the next ADR for in device configuration and commissioning steps similar to OWMC."

## What we know (2026-12-12, checked in the code)

**This firmware today:**
- **Wi-Fi** (`main/services/wifi.c`): it joins the network stored in the Wi-Fi driver's own flash area, which the Open Weapon Mount Computer's firmware left there. With none stored it logs "set one up with the Open Weapon Mount Computer's firmware first" and stays off the network; nothing on the unit can be given one.
- **Its name** is fixed, `xiaoman` (`app_cfg.h`): two units on one network would share `xiaoman.local`.
- **Her settings** (`/h/settings.json`: the engine's address, port and model, her character, the time zone) come only from a computer: `xh.py harness-setup` writes them over the remote control and puts in the computer's own address.
- **On the device** there is no page besides her face. Two settings are kept in NVS already: her own agent on or off (`her.c`), and the screen fixed or turning with gravity (`face_view.c`, `body.c`).
- **The flash** (`partitions.csv`): one `face` partition of 5.1 MB holds one girl's pack (2.7 to 4.3 MB); two 4 MB app partitions. Changing girls is an upload from a computer.
- **Internal RAM**: 86 KB free, 47 KB at the least, on the unit after 8 hours with her harness running (`/status`, firmware 4fca027b).

**The Open Weapon Mount Computer's firmware** (checked in its code):
- **Settings pages** (`main/ui/core/settings_ui.c`, `value_editor.c`, `ui_confirm.c`): a hub, pages of full-width rows locked to a grid, a full-screen list for a choice, a value editor for a number, a confirmation before a careful change, a red Reset per page. A value is stored when it changes: each module keeps one struct in its own NVS namespace with a CRC, and falls back to its defaults when the record is missing, broken or from an older layout (`common.c`). Two ties to that app: its tile view and its UI bridge's Wi-Fi and battery subjects. There is no text entry anywhere (no keyboard is used).
- **Wi-Fi set-up**: Espressif's SoftAP provisioning (`network_provisioning`, security 1). While the unit has no network, the Wi-Fi page shows a QR code; Espressif's provisioning app on a phone reads it, joins the unit's access point `OWMC_<n>` and hands it the network. The driver keeps it. "Forget network" clears it. The radio gives up after 10 minutes unconnected, until switched on again.
- **The unit number**: 7 decimal digits from the Bluetooth MAC; the access point is `OWMC_<n>`, the mDNS name `owmc-<n>`, shown with the address on the Wi-Fi page.
- **First start**: no wizard; every module writes its defaults, and Wi-Fi comes up offering set-up. Calibrations are reached from their pages, never forced at start.
- **The power button**: held, it opens a menu over every view (Reboot, Power off, Cancel). The settings are a tile reached by a swipe.
- **Updates** (its ADR-015): checked from a local host, then the repository's latest GitHub release; needs only Wi-Fi.

## What we do

1. **One number per unit, in every name**: the Open Weapon Mount Computer's 7 digits from the Bluetooth MAC; the unit answers at `xiaoman-<n>.local`, its set-up access point is `XIAOMAN_<n>`, and both show on its Wi-Fi page. `xh.py` gets `find` (the units on the network, by mDNS), and with no `--host` uses the one it finds, so the tools keep working with one unit as today.
2. **Her settings pages on the device**, from the Open Weapon Mount Computer's settings pages (copied into `ui/core/`, its two ties replaced by our own Wi-Fi and battery state). Reached from the power button: held, it opens a menu of Settings, Restart, Power off and Cancel; touches on her screen stay hers. The pages:
   - **Wi-Fi**: connected or not, the network, her name and address; while no network is stored, the set-up QR code; Forget network (asks first); Wi-Fi on or off.
   - **Her**: her own agent on or off (today's `/her`); her engine, its address and whether it answers; her character (which girl's settings she runs); the time zone, from a list.
   - **Screen**: turns with gravity, or fixed in portrait or landscape (today's `/rotate`).
   - **Unit**: the firmware's version, the battery, Restart, and Reset every setting (asks first).
   Stored as the Open Weapon Mount Computer stores them: one record per module, kept when changed, defaults when missing. Her two NVS settings of today move into it, read once from their old keys.
3. **Wi-Fi set-up as the Open Weapon Mount Computer's**: SoftAP provisioning with the QR code, from a phone with Espressif's provisioning app. On a start with no network stored she shows the QR code in place of her bubble, with one line saying what it is for, until she is on a network or someone closes it; once set up it never shows at start again.
4. **A set-up page on the unit** (`GET /setup`, beside `/chat`): her engine's address, port and model, her character and time zone, in a form any phone or computer on the network can fill; it writes `/h/settings.json` and reloads her, as `harness-setup` does. `harness-setup` stays, for a developer at the computer.
5. **The steps for a new unit**, written down in `docs/setting_up_a_unit.md` and each visible on the device as it is done:
   1. Flash it over USB (`idf.py flash`: firmware, partition table, her face).
   2. Start it: her face, and the QR code offering set-up.
   3. Give it the network with the phone app: the Wi-Fi page shows the network, `xiaoman-<n>.local` and the address.
   4. Open `http://xiaoman-<n>.local/setup` and give her engine and time zone: the Her page shows her engine answering.
   5. Say hello in the chat: she answers and her face changes.

**Not in this ADR:**
- **Updates from GitHub**, as the Open Weapon Mount Computer does: its own ADR, next, once a unit runs away from the developer's computer (today `xh.py ota` serves).
- **More than one girl's face on a unit**: the face partition holds one pack; switching girls stays an upload.
- **Calibrating her IMU**: her body uses gravity's direction and motion only; nothing she does needs it.

## How the unit shows it works

- A unit erased over USB and flashed comes up with her face and the set-up QR code; the phone app gives it the network, and its Wi-Fi page then shows `xiaoman-<n>.local` and the address, without the Open Weapon Mount Computer's firmware ever having been on it.
- The set-up page, filled from a phone, makes her answer in the chat; the Her page shows her engine answering, and not answering once the engine is stopped.
- Each setting changed on the device is kept across a restart; Reset puts back the defaults; a unit with today's NVS keeps her agent's switch and the screen's turning.
- Holding the power button opens the menu over her face; touches on her face still reach her as events, and none opens a page.
- Internal RAM at start stays within 2 KB of today's with the pages closed.

## Decisions for the owner

- **How Wi-Fi is given** (step 3). Recommended: the Open Weapon Mount Computer's SoftAP provisioning with the QR code, one way for both products, its code proven on this board. Its cost: a phone needs Espressif's provisioning app. The other way, a captive portal (the phone joins `XIAOMAN_<n>` and a page asks for the network), needs no app but is new code to own (a DNS catch-all, the page, a scan), and some phones do not open the page by themselves.
- **How the settings open** (step 2). Recommended: the power button held, as the Open Weapon Mount Computer's menu. Its cost: the button is small and on the side. A gesture on the screen (a swipe from the edge, a long hold in a corner) is hidden and takes from what she feels: a stroke down her hair would open a page.
- **Where her engine's address is typed** (step 4). Recommended: a set-up page on the unit, from any phone or computer. On the device, an address could be entered with the value editor a number at a time, slowly; an on-screen keyboard on a 280 px wide screen would be new, and hard to use. Leaving it to `harness-setup` alone keeps a developer's computer in the loop.
- **Her name on the network** (step 1). Recommended: `xiaoman-<n>`, so two units can share a network. Its cost: `xiaoman.local` stops answering, so every tool and note that names it changes (`xh.py` finds the unit by itself).
