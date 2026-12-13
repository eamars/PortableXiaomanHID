"""Run see-through's layer model on pictures; started by make_layers.py with see-through's own Python.

usage:  <see-through>\\venv\\Scripts\\python.exe see_through_split.py <see-through folder> <out folder> <seed> <png> ...
Each picture's layers go to <out folder>/<picture's name>/: one PNG per part at 1280 × 1280, the picture padded to a
square (src_img.png shows where it sits). A <picture>.sha256 beside a picture is copied in as source.sha256 once its
split is made, so a run stopped midway keeps the splits it finished.
"""

import os
import shutil
import sys

root, out, seed, pictures = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4:]
sys.path[:0] = [root, os.path.join(root, "common")]
os.chdir(root)          # it reads its assets from its own folder

from utils.inference_utils import apply_layerdiff   # noqa: E402
from utils.torch_utils import seed_everything        # noqa: E402

for picture in pictures:
    seed_everything(seed)
    apply_layerdiff(picture, "layerdifforg/seethroughv0.0.2_layerdiff3d", save_dir=out, seed=seed, resolution=1280,
                    num_inference_steps=30, disable_progressbar=True)
    made = os.path.splitext(picture)[0] + ".sha256"
    if os.path.exists(made):
        shutil.copyfile(made, os.path.join(out, os.path.splitext(os.path.basename(picture))[0], "source.sha256"))
    print("split", picture, flush=True)
