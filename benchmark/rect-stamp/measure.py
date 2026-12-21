"""Analyze actual pixels, including the perimeter, against an integer rectangle mask."""

import json
from pathlib import Path

import numpy as np
from PIL import Image

root = Path("build/rect-stamp")
cases = json.loads((root / "cases.json").read_text())


def stamps(w, h):
    area = w * h
    n = 0
    while w and h:
        w, h = max(w, h), min(w, h)
        k = (w // h).bit_length() - 1
        assert 0 <= k <= 9
        span = h << k
        area -= span * h
        w -= span
        n += 1
    assert area == 0
    return n


counts = [stamps(w, h) for w in range(1, 481) for h in range(1, 361)]
print(
    "All integer sizes, theoretical stamp count (mean/max)",
    np.mean(counts),
    max(counts),
)
for out in sorted(root.glob("[0-9]x")):
    scale = int(out.name[0])
    mask = np.zeros((360 * scale, 480 * scale), dtype=bool)
    inside = mask.copy()
    for x, y, w, h in cases:
        a, b = (240 + x) * scale, (180 - y - h) * scale
        c, d = a + w * scale, b + h * scale
        mask[b:d, a:c] = True
        inside[b + scale : d - scale, a + scale : c - scale] = True
    for img in sorted(out.glob("*.png")):
        name = img.stem
        alpha = int(name.split("-")[1])
        rgb = np.array(Image.open(img).convert("RGB"), float)
        assert rgb.shape[:2] == mask.shape
        opacity = (255 - rgb[:, :, 0]) / 220
        error = 100 * abs(opacity - alpha / 255)
        info = json.loads((out / (name + ".info.json")).read_text())
        if name.startswith("greedy-"):
            assert info["stamps"] == sum(stamps(w, h) for _, _, w, h in cases)
            expected = 255 - (255 - np.array([35, 85, 238])) * alpha / 255
            assert (rgb[~mask] == 255).all()
            assert abs(rgb[mask] - expected).max() <= 1
            print("RGB range", rgb[mask].min(0), rgb[mask].max(0))
        timing = out / (name + "-x8.json")
        ms = (
            json.loads(timing.read_text())["total"] if timing.exists() else float("nan")
        )
        print(
            out.name,
            name,
            info["stamps"],
            f"{ms:.2f}ms",
            "mean/inner/max (pp)",
            *(
                round(float(x), 3)
                for x in (error[mask].mean(), error[inside].mean(), error[mask].max())
            ),
            "over5 (%)",
            round((error[mask] > 5).mean() * 100, 3),
            "outside count",
            (opacity[~mask] > 0.05).sum(),
            "red min/max",
            rgb[mask, 0].min(),
            rgb[mask, 0].max(),
        )
