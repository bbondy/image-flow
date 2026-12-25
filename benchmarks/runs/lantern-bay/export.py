"""Export the five depth planes and visibility measurements for the offline demo."""
import json
from pathlib import Path
import subprocess
import tempfile

from PIL import Image

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
BIN = ROOT / "build/bin/image_flow"
PLANES = {"sky": [0], "moon": [1], "village": range(2, 23), "light": [23], "foreground": range(24, 31)}
OUT = HERE / "planes"


def export():
    source = ROOT / "samples/lantern-bay.json"
    OUT.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        doc = Path(tmp) / "village.iflow"
        subprocess.run([BIN, "ops", "--width", "900", "--height", "540", "--ops-json", source,
                        "--out", doc], check=True)
        for name, layers in PLANES.items():
            selectors = ["@sky"] + [f"@a{i:02}" for i in range(1, 31)]
            hidden = [s for i, s in enumerate(selectors) if i not in layers]
            if 0 not in layers:
                hidden.append("@water")
            flags = [arg for selector in hidden for arg in ("--hide", selector)]
            subprocess.run([BIN, "inspect", "--in", doc, *flags, "--size", "900",
                            "--thumbnail", OUT / (name + ".png")], check=True, stdout=subprocess.DEVNULL)

    # Both planes use opaque fills. Count reflected pixels surviving foreground occlusion.
    light = Image.open(OUT / "light.png").getchannel("A")
    front = Image.open(OUT / "foreground.png").getchannel("A")
    for mask in (light, front):
        if any(mask.histogram()[1:255]):
            raise ValueError("Coverage calculation requires binary alpha")
    pixels = [(x, y) for y in range(light.height) for x in range(light.width) if light.getpixel((x, y))]
    mask = front.load()
    counts = [sum(1 for x, y in pixels if not mask[x + pos - 658, y]) for pos in range(100, 801)]
    data = dict(first=100, original=658, area=len(pixels), visible=counts)
    (OUT / "coverage.js").write_text("const light = " + json.dumps(data) + ";\n")


if __name__ == "__main__":
    export()
