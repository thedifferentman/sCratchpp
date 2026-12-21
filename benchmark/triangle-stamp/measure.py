"""Effective alpha from the red channel of the actual white-backed WebGL image."""

import json
import os
from pathlib import Path

import numpy as np
from PIL import Image

out = Path("build/stamp")
cases = np.array(json.loads((out / "cases.json").read_text())).reshape(-1, 3, 2)
scale = int(os.environ.get("SCALE", "2"))
out = out / f"{scale}x"
y, x = np.indices((360 * scale, 480 * scale))
x = (x + 0.5) / scale - 240
y = 180 - (y + 0.5) / scale


def distance(tri):
    edges = np.roll(tri, -1, axis=0) - tri
    sign = np.sign(np.linalg.det(edges[:2]))
    return np.minimum.reduce(
        [
            sign * (dx * (y - b) - dy * (x - a)) / np.hypot(dx, dy)
            for (a, b), (dx, dy) in zip(tri, edges)
        ]
    )


ds = [distance(tri) for tri in cases]
d = np.maximum.reduce(ds)
print(
    "id / mean absolute error (pp) / >5pp (%) / >10pp (%) / per triangle MAE / excess ink outside (>1px)"
)
for alpha in (128, 255, 64, 192):
    for mode in ("pen", "stamp", "adaptive"):
        name = f"{mode}-{alpha}"
        if not (out / (name + ".png")).exists():
            continue
        img = np.asarray(Image.open(out / (name + ".png")), dtype=float)
        opacity = (255 - img[:, :, 0]) / 220
        error = abs(opacity - alpha / 255) * 100
        inside = error[d >= 1]
        per = [round(float(error[m >= 1].mean()), 2) for m in ds]
        print(
            name,
            round(inside.mean(), 3),
            round(100 * (inside > 5).mean(), 3),
            round(100 * (inside > 10).mean(), 3),
            per,
            (opacity[d < -1] > 0.05).sum(),
        )
        # Projected area from integrated effective opacity, including edge pixels.
        ideal = sum(abs(np.linalg.det(t[1:] - t[0])) / 2 for t in cases)
        measured = opacity.sum() / scale**2 * 255 / alpha
        print("Integrated area bias (%)", round(100 * (measured / ideal - 1), 3))
        bench = out / (name + "-x16.json")
        if bench.exists():
            data = json.loads(bench.read_text())
            print(
                "96 triangles, CPU / synced ms",
                round(data["cpu"], 2),
                round(data["total"], 2),
            )
