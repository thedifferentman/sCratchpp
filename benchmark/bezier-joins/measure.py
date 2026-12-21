"""Evaluate coverage of the sampled centerline, isolating uncomplicated turns."""

import itertools
import json
from pathlib import Path

import numpy as np
from PIL import Image

root = Path("build/bezier-joins")
paths = json.loads(Path("build/bezier/fdgeom.trace.json").read_text())[:12]
names = list(json.loads(Path("build/bezier/cases.json").read_text()))
simple = {"arch", "s", "flat", "straight", "ease"}


def distance(path, x, y):
    result = np.full(x.shape, np.inf)
    for (a, b), (c, d) in itertools.pairwise(path):
        left = int(max(0, (min(a, c) + 236) * scale))
        right = int(min(x.shape[1], (max(a, c) + 245) * scale))
        top = int(max(0, (176 - max(b, d)) * scale))
        bottom = int(min(x.shape[0], (185 - min(b, d)) * scale))
        box = np.s_[top:bottom, left:right]
        u, v = x[box] - a, y[box] - b
        dx, dy = c - a, d - b
        t = ((dx * u + dy * v) / (dx * dx + dy * dy or 1)).clip(0, 1)
        result[box] = np.minimum(result[box], np.hypot(u - dx * t, v - dy * t))
    return result


for folder in sorted(root.glob("[12]x")):
    scale = int(folder.name[0])
    y, x = np.indices((360 * scale, 480 * scale))
    x = (x + 0.5) / scale - 240
    y = 180 - (y + 0.5) / scale
    ds = {n: distance(path, x, y) for n, path in zip(names, paths, strict=True)}
    regular = np.minimum.reduce([ds[n] for n in simple])
    for img in sorted(folder.glob("*.png")):
        mode, w = img.stem.split("-")
        width = int(w)
        opacity = (255.0 - np.asarray(Image.open(img).convert("RGB"))[:, :, 0]) / 220
        info = json.loads((folder / (img.stem + ".info.json")).read_text())
        assert opacity.max() > 0.4 and opacity.min() == 0
        timing = folder / (img.stem + "-x8.json")
        ms = (
            json.loads(timing.read_text())["total"] if timing.exists() else float("nan")
        )
        if timing.exists():
            assert (
                8 * info["stamps"]
                == json.loads((folder / (img.stem + "-x8.info.json")).read_text())[
                    "stamps"
                ]
            )
        core = opacity[regular <= (width / 2 - 0.5)]
        over = (core > 0.6).sum()
        under = (core < 0.4).sum()
        thin = (core < 0.1).sum()
        bad = (opacity > 0.6).sum()
        err = 100 * abs(core - 128 / 255).mean()
        print(
            folder.name,
            img.stem,
            info["stamps"],
            round(ms, 2),
            "pixels/over/under/holes",
            len(core),
            over,
            under,
            thin,
            "MAE",
            round(err, 3),
            "all over",
            bad,
        )
