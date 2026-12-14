# Changing who she is: her face, her skin, her character

A unit shows one girl at a time: Xiaoman, Claude-chan or DeepSeek-chan. Three things make up the girl, and each is changed in its own way:

| Part | What it is | Where it is changed |
|---|---|---|
| **Her face** | Her face pack: the pictures the screen draws, her outfits and her animation | Uploaded from a computer (step 2 below) |
| **Her skin** | The colours and button trims of the settings pages | Nowhere: it follows her face |
| **Her character** | Who her agent is: her voice, her memories, her chat | Settings › Her › Character (step 3 below) |

**There is no skin setting.** The settings pages wear the skin of the girl whose face is on the unit: Claude-chan's face wears the Claude skin, DeepSeek-chan's the DeepSeek skin, Xiaoman's the Standard skin (she has no skin of her own). The unit picks the skin when it starts. To change the skin, upload another girl's face. This is on purpose (ADR-009): a separate skin setting could disagree with her face. The cost is that the Standard skin can't be put on Claude-chan or DeepSeek-chan.

Her face and her character are separate, so they can disagree. Settings › Her › Face says when they do, for example "Xiaoman's, until Claude-chan's face is uploaded". To change the girl, change both.

## What you need

- The unit, switched on and on your Wi-Fi (if it isn't yet, follow [setting_up_a_unit.md](setting_up_a_unit.md) first).
- A Windows computer on the same Wi-Fi, with this repository and Python 3.

## Once on a computer: the tools' Python

Open PowerShell in the repository's folder (in File Explorer, open the folder, then type `powershell` in the address bar and press Enter). Every command on this page runs from there.

The tools use their own copy of Python, in the `venv` folder. If `venv` is not there yet, make it:

```powershell
python -m venv venv
```

```powershell
venv\Scripts\pip install -r requirements.txt
```

## Switching to Claude-chan

<p align="center"><img src="images/claude.gif" width="210" alt="Claude-chan: happy, a wink, shy, a glance, surprised, thinking, laughing"></p>

These steps put Claude-chan on the unit. For another girl, use her name where Claude-chan's is (`deepseek` for DeepSeek-chan, `xiaoman` for Xiaoman).

### 1. Bake her face

A girl's face is a file made on your computer from her pictures. The repository doesn't store it, so make it once (and again after her pictures, outfits or animation change). It takes a few seconds:

```powershell
venv\Scripts\python.exe tools/face_bake/bake_board.py claude
```

It ends with a line like `claude: 4.82 MB in ...\tools\face_bake\board\claude.bin`. That file is her face.

### 2. Upload her face

First check that the computer can see the unit:

```powershell
venv\Scripts\python.exe tools/remote/xh.py find
```

It prints the unit's name and address, such as `xiaoman-1234567.local  192.168.1.50`. If it prints nothing, check that the unit is switched on and on the same Wi-Fi as the computer (on the unit: Settings › Wi-Fi).

Then upload her face:

```powershell
venv\Scripts\python.exe tools/remote/xh.py face tools/face_bake/board/claude.bin
```

The upload can take a few minutes. The unit then restarts by itself, and the command ends when it is back.
*The unit shows:* her face. Hold the power button for a second, then tap Settings: the pages wear her skin.

### 3. Switch her character

On the unit, hold the power button for a second, then tap Settings › Her › Character, and pick Claude-chan. Or open `http://xiaoman-<n>.local/settings` in a browser (the name `find` printed) and do the same under Her. Each character keeps her own chat, memories and mood, so switching back finds them as they were.
*The unit shows:* Settings › Her › Face says "Hers".

**If Claude-chan is not in the Character list,** her character is not on the unit yet. Put it there once:

```powershell
venv\Scripts\python.exe tools/remote/xh.py harness-setup harness/settings/local.json --tz "NZST-12NZDT,M9.5.0,M4.1.0/3"
```

(DeepSeek-chan's is `harness/settings/deepseek.json`. Xiaoman has no character of her own yet: with her face on, her agent runs one of the others.) The `--tz` value is New Zealand time; without it she reads the time as UTC (you can change it afterwards in Settings › Her › Time zone). This also replaces her engine settings with this computer's address on port 1919, so after it, check Settings › Her › Engine URL points at the computer running her engine.

## Changing what she wears

Her outfit, what she wears on her head and her makeup are settings, not a new face. They change at once, with no restart: Settings › Her › Outfit, On her head and Makeup, on the unit or in the browser page. Each girl's face brings her own wardrobe, so the choices change with the girl. Making a new outfit is in [AGENTS.md](../AGENTS.md) (her wardrobe, ADR-013).

## If something goes wrong

- **`xh.py` says it found no unit, or more than one:** name it with `--host`, before the command: `venv\Scripts\python.exe tools/remote/xh.py --host xiaoman-1234567.local face tools/face_bake/board/claude.bin`.
- **The upload stops halfway:** the unit keeps no half face. It starts with a screen saying it has no face. Run step 2 again.
- **The screen says it has no face, and Wi-Fi doesn't work either:** upload over USB instead, with ESP-IDF, as [AGENTS.md](../AGENTS.md) says (Build, flash).
