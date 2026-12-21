"""Verify PNG sampling against single-glyph PNGs at the same raster size."""

import json
from statistics import median

import numpy as np
from PIL import Image

from build import OUT


def rgb(path):
    return np.asarray(Image.open(path).convert("RGB"))


def check():
    ref = rgb(OUT / "2x/wall-phase1.png")
    for q in (1, 2, 2.5, 3, 2048 / 480):
        folder = OUT / f"{q}x"
        suffix = "" if q == 2 else f"-q{q:g}"
        base = rgb(folder / f"wall-phase1{suffix}.png")

        def indices(n, q=q):
            return np.floor(((np.arange(n) + 0.5) / q + 0.01) * 2).astype(int)

        if q != 2:
            wrong = folder / "wall-phase32.png"
            if wrong.exists():
                print(
                    q,
                    "mismatched grid",
                    np.any(rgb(wrong) != rgb(folder / "wall-phase1.png"), axis=2).sum(),
                )
        names = [f"wall-phase32{suffix}"]
        if q == 2:
            names.extend(["wall-phase1", "wall-phase8"])
        if q <= 3:
            names.extend(["wall-gridstep4", "wall-gridstep8"])
        for name in names:
            a = rgb(folder / f"{name}.png")
            expected = (
                ref[np.ix_(*map(indices, a.shape[:2]))] if "gridstep" in name else base
            )
            diff = np.any(a != expected, axis=2).sum()
            results = [
                json.loads(p.read_text()) for p in folder.glob(f"{name}-[0-9]*.json")
            ]
            assert results and all(
                r["stamps"] == 960 and not r["errors"] and not r["glError"]
                for r in results
            )
            print(
                q,
                name,
                "changed pixels",
                diff,
                "load, warm ms",
                *(round(median(r[k] for r in results), 2) for k in ("load", "median")),
            )
            assert diff == 0 and a.min() < 100


if __name__ == "__main__":
    check()
