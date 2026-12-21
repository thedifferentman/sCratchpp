"""Compare the captured PNGs with the ideal round-rectangle signed distance field."""

import json
from pathlib import Path

import numpy as np
from PIL import Image

root = Path("build/roundrect-stamp")
cases = json.loads((root / "cases.json").read_text())


def sdf(x, y, w, h, r):
    dx = abs(x) - w / 2 + r
    dy = abs(y) - h / 2 + r
    return (
        np.hypot(dx.clip(min=0), dy.clip(min=0)) + np.minimum(np.maximum(dx, dy), 0) - r
    )


def reference(s):
    height, width = int(360 * s), int(480 * s)
    distance = np.full((height, width), np.inf)
    for x, y, w, h, r in cases:
        u = (np.arange(width) + 0.5) / s - 240 - x - w / 2
        v = 180 - (np.arange(height)[:, None] + 0.5) / s - y - h / 2
        distance = np.minimum(distance, sdf(u, v, w, h, r))
    cover = (distance <= 0).astype(float)
    edge = abs(distance) <= 0.72 / s
    row, col = np.where(edge)
    count = np.zeros(len(row))
    for x, y, w, h, r in cases:
        u = (col + 0.5) / s - 240 - x - w / 2
        v = 180 - (row + 0.5) / s - y - h / 2
        near = abs(sdf(u, v, w, h, r)) <= 0.72 / s
        offsets = ((np.arange(16) + 0.5) / 16 - 0.5) / s
        for i in offsets:
            count[near] += (
                sdf(u[near, None] + offsets, v[near, None] + i, w, h, r) <= 0
            ).sum(1)
    cover[edge] = count / 256
    return distance, cover


def count(w, h):
    n = 0
    while w and h:
        w, h = max(w, h), min(w, h)
        w -= h << ((w // h).bit_length() - 1)
        n += 1
    return n


def expected(mode):
    total = 0
    for _, _, w, h, r in cases:
        if r == 0:
            total += count(w, h)
        elif mode == "caps":
            total += 2 + count(abs(w - h), min(w, h))
        else:
            total += 4 + count(w, h - 2 * r) + 2 * count(w - 2 * r, r)
    return total


counts = [
    2 + count(abs(w - h), min(w, h)) for w in range(1, 481) for h in range(1, 361)
]
print(
    "All positive-radius integer sizes, mean/max stamps", np.mean(counts), max(counts)
)

for folder in sorted(root.glob("*x")):
    s = float(folder.name[:-1])
    dist, cover = reference(s)
    for png in sorted(folder.glob("*.png")):
        name = png.stem
        alpha = int(name.split("-")[1]) / 255
        info = json.loads((folder / (name + ".info.json")).read_text())
        rgb = np.array(Image.open(png).convert("RGB"), float)
        opacity = (255 - rgb[:, :, 0]) / 220
        error = abs(opacity - cover * alpha) * 100
        interior = error[dist <= -1]
        edge = error[abs(dist) <= 1]
        timing = folder / (name + "-x8.json")
        ms = (
            json.loads(timing.read_text())["total"] if timing.exists() else float("nan")
        )
        print(
            folder.name,
            name,
            info["stamps"],
            f"{ms:.1f}ms",
            "interior mean,max, >5 count / edge mean / outside >5 count",
            round(interior.mean(), 3),
            round(interior.max(), 3),
            (interior > 5).sum(),
            round(edge.mean(), 3),
            (opacity[dist > 1] > 0.05).sum(),
        )
        if name.startswith(("caps", "four")):
            assert info["stamps"] == expected(name.split("-")[0])
            assert interior.max() < 2
            assert not (opacity[dist > 1] > 0.05).any()
            assert interior.mean() < 1
