"""Check renderer sampling separately from rasterization quality."""

import json
from statistics import median

import numpy as np
from physical_em import BANK, OUT
from PIL import Image


def rgb(p):
    return np.asarray(Image.open(p).convert("RGB"), dtype=int)


def main():
    reference = rgb(OUT / "2x/em-auto.png")
    for q in [2, 3, 4]:
        a = rgb(OUT / f"{q}x/em-auto.png")
        crop = a[180 * q - 360 : 180 * q + 360, 240 * q - 480 : 240 * q + 480]
        print(q, "auto", np.any(crop != reference, axis=-1).sum())
        assert np.array_equal(crop, reference)
    for d in [1, 2, 3, 4]:
        name = f"em-{18 * d}-step{d}"
        a = 255 - rgb(OUT / f"2x/{name}.png")[72:648, :, 0]
        tile = np.asarray(Image.open(BANK / f"em{18 * d}.png"))[:, :, 3]
        n = tile.shape[0] // 32
        ix = n // 2 + np.arange(-12, 12) * d + (d - 1) // 2
        expected = np.zeros_like(a)
        for j in range(960):
            grid = tile[j // 32 :: 32, j % 32 :: 32]
            y, x = divmod(j, 40)
            ok = (ix >= 0) & (ix < n)
            expected[np.ix_(y * 24 + np.where(ok)[0], x * 24 + np.where(ok)[0])] = grid[
                np.ix_(ix[ok], ix[ok])
            ]
        mismatched = (abs(expected * (255 - 18) / 255 - a) > 1.5).sum()
        if d == 1:
            base = a
        runs = [json.loads(p.read_text()) for p in (OUT / "2x").glob(name + "-*.json")]
        assert all(
            r["stamps"] == 960 and not r["errors"] and not r["glError"] for r in runs
        )
        print(
            d,
            "median",
            round(median(r["median"] for r in runs), 2),
            "wrong samples",
            mismatched,
            "ink difference",
            round(abs(a - base).sum() / base.sum(), 4),
            "ink ratio",
            round(a.sum() / base.sum(), 4),
            "active to blank",
            round(((a < 24) & (base >= 120)).sum() / (base >= 120).sum(), 4),
        )
        assert not mismatched


if __name__ == "__main__":
    main()
