"""Measure internal seams and coverage outside of the intended silhouettes."""

import csv
import json

import numpy as np
from PIL import Image
from seam import CASES, PAIRS, ROOT


def masks(q, shapes):
    y, x = np.indices((int(360 * q), int(480 * q)), dtype=float)
    x = x + 0.5 - 240 * q
    y = 180 * q - y - 0.5

    def signed(a, b):
        (u, v), (i, j) = a, b
        return ((i - u) * (y - v * q) - (j - v) * (x - u * q)) / np.hypot(i - u, j - v)

    def dist(shape):
        sides = np.roll(shape, -1, axis=0) - shape
        sign = np.sign(np.linalg.det(sides[:2]))
        return np.minimum.reduce(
            [sign * signed(a, b) for a, b in zip(shape, np.roll(shape, -1, axis=0))]
        )

    d = np.maximum.reduce([dist(t) for t in shapes])
    inside = d >= 2
    crossing = None
    if len(shapes[0]) == 4:
        crossing = inside & np.logical_or.reduce(
            [(dist(t) >= 2) & (abs(signed(t[0], t[2])) <= 1.5) for t in shapes]
        )
    return inside, crossing, d


def report(folder):
    q = float(folder.name.lstrip("gpusw"))
    mm = [masks(q, np.array(CASES).reshape(-1, 3, 2)), masks(q, np.array(PAIRS))]
    counts = []
    for mode in ("orig", "legs"):
        data = json.loads((folder / f"{mode}.json").read_text())
        counts.append(data["count"])
        for a in (64, 128, 192, 255):
            result = {"device": folder.name, "mode": mode, "alpha": a}
            for i, (inside, cross, d) in enumerate(mm):
                with Image.open(folder / f"{mode}_{a}_{i}.png") as im:
                    shot = np.asarray(im)[:, :, 0].astype(np.int16)
                assert shot.max() >= a - 1
                err = shot[inside] - a
                key = "separate" if i == 0 else "joined"
                result[key + "_mae"] = round(100 * abs(err).mean() / 255, 4)
                result[key + "_light"] = int((err < -12.75).sum())
                result[key + "_dark"] = int((err > 12.75).sum())
                result[key + "_spill"] = int((shot[d < -1] > 10).sum())
                if cross is not None:
                    result["edge_mae"] = round(
                        100 * abs(shot[cross] - a).mean() / 255, 4
                    )
            yield result
    assert counts == [62, 62]


if __name__ == "__main__":
    root = ROOT / "results"
    rows = []
    for device in ["gpu1", "gpu1.5", "gpu2", "gpu4", "sw2"]:
        measured = list(report(root / device))
        rows.extend(measured)
        before, after = measured[:4], measured[4:]
        for a, b in zip(before, after, strict=True):
            print(device, a["alpha"], a["edge_mae"], b["edge_mae"])
            if a["alpha"] == 128:
                for metric in ("separate_mae", "joined_mae", "edge_mae"):
                    assert b[metric] < a[metric], (device, metric)
    with (root / "metrics.csv").open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=rows[0].keys())
        writer.writeheader()
        writer.writerows(rows)
    old, new = [
        json.loads((root / "gpu2" / f"{mode}.json").read_text())["median"]
        for mode in ("orig", "legs")
    ]
    print("96 triangles (ms)", old, new)
    assert new <= 1.5 * old
