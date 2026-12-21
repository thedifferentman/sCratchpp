import json
import statistics
from pathlib import Path

import numpy as np
from PIL import Image

root = Path("build/glyph-atlas")
for folder in sorted(root.glob("[12]x")):
    scale = int(folder.name[0])
    for img in sorted(folder.glob("*.png")):
        name = img.stem
        if (
            name.startswith(("wall-phase", "wall-gridstep"))
            or not (root / name / "meta.json").exists()
        ):
            continue
        meta = json.loads((root / name / "meta.json").read_text())
        results = [json.loads(p.read_text()) for p in folder.glob(name + "-*.json")]
        wall = name.startswith("wall-")
        ref = folder / ("wall-single.png" if wall else "single.png")
        if not ref.exists():
            continue

        def ink(p):
            return 255.0 - np.asarray(Image.open(p))[:, :, 0]

        baseline = ink(ref)
        current = ink(img)
        diff = abs(baseline - current)
        changed = np.any(
            np.asarray(Image.open(ref).convert("RGB"))
            != np.asarray(Image.open(img).convert("RGB")),
            axis=2,
        ).sum()
        clamped = sum(v[:4] != v[4:] for v in results[0].get("views", []))
        mask = np.zeros_like(current, dtype=bool)
        missing = 0
        for _, x, y, e in meta["labels"]:
            u, v = round((x + 240) * scale), round((180 - y) * scale)
            r = round(e * scale / 2)
            box = np.s_[v - r : v + r, u - r : u + r]
            mask[box] = True
            if current[box].max() < 60:
                missing += 1
        outside = ((current > 60) & ~mask & (baseline < 10)).sum()
        error = diff.sum() / baseline.sum() * 100
        scores = [
            statistics.median(r[key] for r in results)
            for key in ["load", "cold", "median", "mib"]
        ]
        assert all(
            r["stamps"] == len(meta["labels"]) and not r["glError"] and not r["errors"]
            for r in results
        )
        print(
            f"{folder.name} {name:13} {meta['pages']:3} {len(results)}",
            *(f"{x:6.2f}" for x in scores),
            f"diff {error:5.2f}% missing {missing} extra {outside} RGB pixels changed {changed} viewport changes {clamped}",
        )
