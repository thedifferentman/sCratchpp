"""Replay both Direct3D configurations and compare with the two TurboWarp runs."""

import json
import subprocess
from base64 import b64encode
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
OUT = ROOT / "build/nuklear-d3d11"
SHAPES = ROOT / "examples/nuklear/build"
STATES = {
    "initial": [(240, 73, 0x352437), (280, 143, 0xFFEBAD), (32, 313, 0xFFBD60)],
    "unchecked": [(240, 73, 0x091126), (32, 313, 0x425779)],
    "dragged": [(240, 143, 0xFFEBAD), (330, 143, 0x111B33)],
    "centered": [(280, 143, 0x111B33), (330, 143, 0x091126), (286, 256, 0xF3F6FF)],
    "final": [(240, 73, 0x352437), (240, 143, 0xFFEBAD)],
}


def read(path, scale, state):
    with Image.open(path) as im:
        rgb = np.asarray(im, dtype=np.int16)[:, :, :3]
    if rgb.shape != (360 * scale, 480 * scale, 3):
        raise ValueError(f"Unexpected resolution in {path}")
    for x, y, color in STATES[state]:
        expected = list(color.to_bytes(3, "big"))
        if np.max(np.abs(rgb[y * scale, x * scale] - expected)) > 2:
            raise ValueError(f"Unexpected pixel at {x},{y} in {path}")
    # A clip-height/line-height mix-up moved both labels up by four units.
    for x0, x1, dark in [(48, 150, False), (340, 440, True)]:
        red = rgb[296 * scale : 330 * scale, x0 * scale : x1 * scale, 0]
        rows = np.flatnonzero((red < 110 if dark else red > 145).any(axis=1))
        if not rows.size or abs((rows[0] + rows[-1] + 1) / (2 * scale) - 17) > 1.5:
            raise ValueError(f"Off-center or missing label at x={x0} in {path}")
    return rgb, b64encode(path.read_bytes()).decode("ascii")


def main():
    captures = OUT / "captures"
    result = subprocess.run(
        [OUT / "nuklear-d3d11.exe", "--capture", captures], timeout=60, check=False
    )
    if result.returncode:
        error = captures / "error.txt"
        if error.exists():
            raise SystemExit(error.read_text(encoding="utf-8"))
        result.check_returncode()
    images, stats = {}, {}
    for scale in (1, 2):
        prefix = "1x-" if scale == 1 else ""
        for state in STATES:
            key = f"{scale}x-{state}"
            ref, images[key] = read(SHAPES / f"{prefix}{state}.png", scale, state)
            for segments in (22, 96):
                name = f"{scale}x-{segments}-{state}"
                dx, images[name] = read(captures / f"{name}.png", scale, state)
                delta = np.abs(ref - dx)
                preview = delta[60 * scale : 226 * scale, 24 * scale : 456 * scale]
                stats[name] = {
                    "mae": round(float(delta.mean()), 4),
                    "changed": round(float((delta.max(axis=2) > 8).mean() * 100), 4),
                    "preview": round(float(preview.mean()), 4),
                }
        for segments in (22, 96):
            rows = [stats[f"{scale}x-{segments}-{s}"] for s in STATES]
            print(
                scale,
                segments,
                {k: round(sum(r[k] for r in rows) / len(rows), 3) for k in rows[0]},
            )
    (OUT / "metrics.json").write_text(json.dumps(stats, indent=2), encoding="utf-8")
    template = (HERE / "report.html").read_text(encoding="utf-8")
    (OUT / "compare.html").write_text(
        template.replace("/*DATA*/", json.dumps([images, stats])), encoding="utf-8"
    )


if __name__ == "__main__":
    main()
