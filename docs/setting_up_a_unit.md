# Setting up a unit

From a board fresh from the flasher to her talking on your network. Each step shows on the unit when it is done.

**You need:** the board (the Open Weapon Mount Computer's board) and a USB cable; a computer with this repository and ESP-IDF v6.1.1 (see [AGENTS.md](../AGENTS.md)); a phone with Espressif's **ESP SoftAP Prov** app (Android or iOS); and a computer on the network running her engine (an Anthropic Messages API on port 1919, as `harness/settings/local.json` names it).

1. **Flash it over USB:** in `devices/face`, `idf.py -p <port> flash`. This writes the firmware, the partition table and her face (`tools/face_bake/board/xiaoman.bin`; for another girl, see [changing_her_girl.md](changing_her_girl.md) afterwards).
   *The unit shows:* her face, then the Set up page with a QR code.
2. **Give it your network:** in the ESP SoftAP Prov app, scan the QR code. The app joins the unit's access point (`XIAOMAN_<n>`), and asks for your network and its password.
   *The unit shows:* her face again once it is on your network. Hold the power button for a second, then Settings › Wi-Fi: "Connected to <your network>", its name `xiaoman-<n>.local` and its address.
3. **Give her her engine:** open `http://xiaoman-<n>.local/settings` in a browser on the same network. Under Her, set the engine address (the computer running her engine), its port and model, and the time zone. Or from this repository: `venv\Scripts\python.exe tools/remote/xh.py harness-setup --tz <POSIX time zone>`, which also uploads her character.
   *The unit shows:* on Settings › Her, her engine's address.
4. **Say hello:** at `http://xiaoman-<n>.local/chat`, or `xh.py chat "hello"`.
   *The unit shows:* her face thinking, then her answer in her bubble.

**Later:**
- Forget network (Settings › Wi-Fi) restarts the unit waiting to be set up again with the QR code.
- Another girl, her skin or her outfit: [changing_her_girl.md](changing_her_girl.md).
- Her agent switch (Settings › Her) turns her own agent off, for another agent to drive her over the network.
- Holding the power button opens its menu: Settings, Restart, Power off, Cancel. Power off shuts the unit down; a press of the button starts it again. A 10 s hold restarts a unit that does not answer.
