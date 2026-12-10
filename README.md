# XiaomanHID

Xiaoman's face, on a small screen that turns to look at you. Claude-chan and DeepSeek-chan too.

XiaomanHID is the firmware for a desktop companion in the spirit of M5Stack's StackChan: a screen showing an animated face, carried by a pan and tilt mount so the whole head can move. The face is Xiaoman's: a black bob, grey-blue eyes, a mole under her left eye (pictures in [references/xiaoman](references/xiaoman)).

Later, each girl's agent runs on the unit and chooses what the face shows: her expression, where she looks, what she says. Her model runs elsewhere, never on the unit: Xiaoman's on a local API, Claude-chan's and DeepSeek-chan's on their cloud APIs. One girl per build.

## The hardware

- **The screen and computer:** the Open Weapon Mount Computer's board, an ESP32-S3 with a 280 × 456 AMOLED touch screen, used in landscape or portrait. See its [technical brief](https://github.com/eamars/OpenWeaponMountComputerFirmware/blob/main/docs/technical_brief.md).
- **The neck:** the OpenAutoTurret's pan and tilt.

## Where it stands

- [The face mockup](tools/face_mockup/index.html): each character's face as the board would draw it, in a browser, at the panel's own size, with her speech bubble. Her face is her own picture: every expression is a Qwen edit of it ([tools/face_bake](tools/face_bake)).
- The firmware shows Xiaoman's face on the unit, in landscape: she blinks, looks around and at a touch, changes expression, and talks in her speech bubble. A computer on the same Wi-Fi drives her and updates the unit ([tools/remote/xh.py](tools/remote/xh.py)).

Decisions are recorded as ADRs in [docs/developments_plans](docs/developments_plans/README.md).

## Working on it

Read [AGENTS.md](AGENTS.md) first.

## License

GPLv3. See [LICENSE](LICENSE).
