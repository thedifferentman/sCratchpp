"""Geometry bounds and measurements of white-backed TurboWarp screenshots."""

import json
import math
from pathlib import Path

import numpy as np
from PIL import Image

root = Path("build/ellipse-stamp")
cases = json.loads((root / "cases.json").read_text())


def arc_cost(a, b, tol):
    # Inscribed rectangle with corners at pi/4 + n*pi/2.
    # A point on the arc and the chord point with the same sine coordinate
    # differ by (cos(t)-cos(h)) times the ellipse midpoint vector.
    def split(t, h):
        if (1 - math.cos(h)) * math.hypot(a * math.cos(t), b * math.sin(t)) <= tol:
            return 0
        return 1 + split(t - h / 2, h / 2) + split(t + h / 2, h / 2)

    return sum(split(i * math.pi / 2, math.pi / 4) for i in range(4))


for a, b in [(240, 120), (240, 20), (100, 50), (48, 18), (20, 10)]:
    print("arc triangles", a, b, [arc_cost(a, b, tol) for tol in (0.5, 0.25)])

for k in (64, 128, 208):
    worst = 0
    for a in range(1, 301):
        for b in range(1, a):
            i = math.floor(k * math.log2(1 + b / a))
            c = (2 ** (i / k) + 2 ** ((i + 1) / k)) / 2
            error = abs((a + b) / c - a)
            assert error <= a * math.tanh(math.log(2) / (2 * k)) + 1e-10
            worst = max(worst, error)
    print(
        "bins, max integer error, bound at a=300",
        k,
        worst,
        300 * math.tanh(math.log(2) / (2 * k)),
    )

for folder in sorted(root.glob("[12]x")):
    s = int(folder.name[0])
    y, x = np.indices((360 * s, 480 * s))
    y = 180 - (y + 0.5) / s
    x = (x + 0.5) / s - 240
    interior = np.zeros_like(x, dtype=bool)
    for cx, cy, rx, ry, degrees in cases:
        theta = math.radians(degrees)
        u = (x - cx) * math.cos(theta) + (y - cy) * math.sin(theta)
        v = (y - cy) * math.cos(theta) - (x - cx) * math.sin(theta)
        # Distance to the exterior is at least two stage units.
        interior |= np.hypot(u / rx, v / ry) <= 1 - 2 / min(rx, ry)
    for png in sorted(folder.glob("*.png")):
        name = png.stem
        alpha = int(name.split("-")[1]) / 255
        info = json.loads((folder / (name + ".info.json")).read_text())
        assert info["stamps"] == len(cases)
        rgb = np.asarray(Image.open(png).convert("RGB"), float)
        opacity = (255 - rgb[:, :, 0]) / 220
        error = abs(opacity[interior] - alpha) * 100
        assert error.mean() < 1 and opacity.max() < alpha + 0.02
        # Integrate each isolated thin ellipse using the achieved interior color.
        area = []
        for cx, cy, rx, ry, _ in cases[-3:]:
            region = (abs(y - cy) < 6) & (abs(x - cx) < 120)
            actual = opacity[region].sum() / (s * s * np.median(opacity[interior]))
            area.append(round(float(100 * (actual / (math.pi * rx * ry) - 1)), 2))
        timing = folder / (name + "-x8.json")
        if timing.exists():
            assert json.loads((folder / (name + "-x8.info.json")).read_text())[
                "stamps"
            ] == 8 * len(cases)
        print(
            folder.name,
            name,
            "interior mean/max pp",
            round(error.mean(), 3),
            round(error.max(), 3),
            "thin area bias % (h=4,2,8)",
            area,
            "ms",
            round(json.loads(timing.read_text())["total"], 2)
            if timing.exists()
            else "-",
        )
