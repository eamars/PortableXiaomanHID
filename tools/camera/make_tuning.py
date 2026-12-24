"""The Tab5's camera tuning (devices/tab5/main/board/camera_tuning.json), from the one its driver brings.

Below revision 3.0 the chip has one matrix for the colour correction and the white balance together, and refuses it whole
when a value is over 4. The driver's tuning is over it in a lamp's light (blue) and in daylight (red): no white balance at
all, a green or yellow picture. So each light's colour correction is held back towards none, until it fits with the
white balance of that light.

The driver takes for white only what its calibration lamps gave, in bright parts of the picture. A warm lamp at home is just
past the warmest of them, and so was no white at all: a yellow picture. So white reaches as far as the chip can balance it,
and into the dimmer parts, which are right since the sensor's black is 0 (board/camera.c). Run it again when the driver's version changes."""
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DRIVER = ROOT / "devices/tab5/managed_components/espressif__esp_cam_sensor/sensors/sc202cs/cfg/sc202cs_default.json"
OURS = ROOT / "devices/tab5/main/board/camera_tuning.json"
LIMIT = 3.0                 # 4, and room for a lamp whose white is not quite one of the calibrated ones
CHIP = 3.95                 # the most the chip can make of blue in a warm light
NONE = (1, 0, 0, 0, 1, 0, 0, 0, 1)


def fits(matrix, red, blue):
    return all(abs(v) * (red, 1, blue)[i % 3] <= LIMIT for i, v in enumerate(matrix))


tuning = json.loads(DRIVER.read_text(encoding="utf-8"))
camera = tuning["SC202CS"]
whites = camera["ian"]["color_temp"]["bp"]      # what white is, from a lamp's light to a cloudy sky: red and blue over green
lights = camera["acc"]["ccm"]["table"]
for light in lights:
    if tuple(light["matrix"]) == NONE:
        continue
    at = (light["color_temp"] - 2292) / (7265 - 2292) * (len(whites) - 1)
    near = whites[int(at):int(at) + 2]          # the harder of the two whites this light is between
    red, blue = max(1 / w["a0"] for w in near), max(1 / w["a1"] for w in near)
    share = next((s / 100 for s in range(100, 0, -1)
                  if fits([n + (m - n) * s / 100 for m, n in zip(light["matrix"], NONE)], red, blue)), 0)
    light["matrix"] = [round(n + (m - n) * share, 4) for m, n in zip(light["matrix"], NONE)]
    print(f"{light['color_temp']} K: {share:.0%} of its colour correction")
# Balanced by the white it measures (0), not by the nearest of the driver's own lamps (1), which also keeps a range of its own
camera["awb"]["model"] = 0
white = camera["awb"]["range"]                 # red and blue over green, and how bright (of 255)
white["rg"]["max"], white["bg"]["min"], white["green"]["min"] = 1.05, round(1 / CHIP, 4), 40
OURS.write_text(json.dumps(tuning, separators=(",", ":")) + "\n", encoding="utf-8", newline="\n")
