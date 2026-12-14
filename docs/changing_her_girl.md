# Changing who she is: her face, her skin, her character

A unit shows one girl at a time: Xiaoman, Claude-chan or DeepSeek-chan. Three things make up the girl, and each is changed in its own way:

| Part | What it is | Where it is changed |
|---|---|---|
| **Her face** | Her face pack: the pictures the screen draws, her outfits and her animation | Uploaded from the computer: `xh.py face` |
| **Her skin** | The colours and button trims of the settings pages | Nowhere: it follows her face |
| **Her character** | Who her agent is: her voice, her memories, her chat | Settings › Her › Character, on the unit or in a browser |

**There is no skin setting.** The settings pages wear the skin of the girl whose face is on the unit: Claude-chan's face wears the Claude skin, DeepSeek-chan's the DeepSeek skin, Xiaoman's the Standard skin (she has no skin of her own). The skin is picked once, when the unit starts. To change the skin, upload another girl's face. This is on purpose (ADR-009): a separate skin setting could disagree with her face. The cost is that the Standard skin can't be put on Claude-chan or DeepSeek-chan.

Her face and her character are separate, so they can disagree. Settings › Her › Face says when they do, for example "Xiaoman's, until Claude-chan's face is uploaded". Change both to change the girl.

## Switching to another girl

All commands run from this repository on a computer on the same network, with the repository's Python (`venv\Scripts\python.exe`). Without `--host`, the tools use the one unit they find.

1. **Upload her face.** The unit restarts with her face and her skin:

   ```powershell
   venv\Scripts\python.exe tools/remote/xh.py face tools/face_bake/board/claude.bin
   ```

   Use `claude.bin` for Claude-chan, `deepseek.bin` for DeepSeek-chan or `xiaoman.bin` for Xiaoman. These are in `tools/face_bake/board/`. With no file named, it uploads `xiaoman.bin`. The upload can take a few minutes.
   *The unit shows:* her face, and her skin on the settings pages (hold the power button for a second, then Settings).

2. **Switch her character:** hold the power button for a second, then Settings › Her › Character, and pick her. Or open `http://xiaoman-<n>.local/settings` in a browser and do the same under Her. Each character keeps her own chat, memories and mood, so switching back finds them as they were.
   *The unit shows:* Settings › Her › Face says "Hers".

   Only characters already in her storage are listed. To add one the first time, upload it with its settings file:

   ```powershell
   venv\Scripts\python.exe tools/remote/xh.py harness-setup harness/settings/deepseek.json --tz <POSIX time zone>
   ```

   Use `harness/settings/local.json` for Claude-chan and `harness/settings/deepseek.json` for DeepSeek-chan. This also sets her engine to this computer's address.

Xiaoman has a face but no character of her own yet. With her face on, her agent runs one of the others, and the Face row says so.

## Changing what she wears

Her outfit, what she wears on her head and her makeup are settings, not a new face. They take effect at once, with no restart. Change them in Settings › Her › Outfit, On her head and Makeup, or in the browser page. Each girl's face pack brings her own wardrobe. Making a new outfit is in [AGENTS.md](../AGENTS.md) (her wardrobe, ADR-013).

## A girl whose face is not baked yet

The `.bin` files in `tools/face_bake/board/` are baked from her pictures and layer set by `tools/face_bake/bake_board.py <name>`. Bake her again after changing her layers, her wardrobe or her animation, then upload her face as in step 1. How her pictures become a face is in [AGENTS.md](../AGENTS.md).
