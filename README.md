# XiaomanHID

Xiaoman's face, on a small screen that turns to look at you. Claude-chan and DeepSeek-chan too.

<p align="center">
  <img src="docs/images/xiaoman.gif" width="210" alt="Xiaoman: happy, a wink, shy, a glance, surprised, thinking, laughing">
  <img src="docs/images/claude.gif" width="210" alt="Claude-chan: the same expressions">
  <img src="docs/images/deepseek.gif" width="210" alt="DeepSeek-chan: the same expressions">
</p>
<p align="center"><sub>Xiaoman, Claude-chan and DeepSeek-chan, drawn on a computer as the board composes her face, in portrait (<code>tools/face_bake/animate.py</code> with <code>animate_readme.json</code>).</sub></p>

XiaomanHID is the firmware for a desktop companion in the spirit of M5Stack's StackChan: a screen showing an animated face, carried by a pan and tilt mount so the whole head can move. The face is Xiaoman's: a black bob, grey-blue eyes, a mole under her left eye (pictures in [references/xiaoman](references/xiaoman)).

Later, each girl's agent runs on the unit and chooses what the face shows: her expression, where she looks, what she says. Her model runs elsewhere, never on the unit: Xiaoman's on a local API, Claude-chan's and DeepSeek-chan's on their cloud APIs. One girl at a time: the same firmware wears whichever girl's face is uploaded to it ([docs/changing_her_girl.md](docs/changing_her_girl.md)).

## The hardware

- **The screen and computer:** the Open Weapon Mount Computer's board, an ESP32-S3 with a 280 × 456 AMOLED touch screen, used in landscape or portrait. See its [technical brief](https://github.com/eamars/OpenWeaponMountComputerFirmware/blob/main/docs/technical_brief.md).
- **The neck:** the OpenAutoTurret's pan and tilt.

## Where it stands

- The firmware shows each girl's face on the unit (Xiaoman, Claude-chan, DeepSeek-chan), in landscape or portrait, composed from her layer set: every expression is a Qwen edit of her own picture, split into layers ([tools/face_bake](tools/face_bake)). She blinks and glances around by herself, and her agent chooses her expression and what she says in her speech bubble; a touch, a knock or being picked up reaches her agent in words. A computer on the same Wi-Fi can drive her instead, and updates the unit ([tools/remote/xh.py](tools/remote/xh.py)).

Setting up a unit: [docs/setting_up_a_unit.md](docs/setting_up_a_unit.md). Changing the girl on it (her face, skin and character): [docs/changing_her_girl.md](docs/changing_her_girl.md).

Decisions are recorded as ADRs in [docs/developments_plans](docs/developments_plans/README.md).

## Working on it

Read [AGENTS.md](AGENTS.md) first.

## License

GPLv3. See [LICENSE](LICENSE).
