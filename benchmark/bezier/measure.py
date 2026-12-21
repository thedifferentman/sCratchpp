"""Validate actual VM moves against independent Bernstein evaluation."""

import json
from pathlib import Path

import numpy as np
from PIL import Image

root = Path("build/bezier")
gallery = json.loads((root / "cases.json").read_text())
curves = np.array(json.loads((root / "stress.json").read_text()), float).reshape(
    -1, 4, 2
)


def basis(t):
    u = 1 - t
    return np.stack([u**3, 3 * u * u * t, 3 * u * t * t, t**3], axis=-1)


def analyze(mode):
    traces = json.loads((root / (mode + ".trace.json")).read_text())
    # Level 6 suffices: even 1200 / 4^6 < 1/3. Reconstruct each segment's
    # parameter range from its endpoints, including coincident positions.
    grid = basis(np.arange(65) / 64) @ curves
    spans = []
    for i, path in enumerate(traces):
        reachable = {0: []}
        for p in path[1:]:
            steps = {}
            for end in np.flatnonzero((grid[i] == p).all(axis=1)).tolist():
                for start, past in reachable.items():
                    n = end - start
                    if n > 0 and n & (n - 1) == 0 and start % n == 0:
                        steps[end] = [*past, (i, start, end)]
                        break
            reachable = steps
        assert 64 in reachable, (i, path)
        spans.extend(reachable[64])
    i, lo, hi = np.array(spans).T
    t0 = lo[:, None] / 64
    t1 = hi[:, None] / 64
    p = curves[i]
    a = grid[i, lo]
    d = grid[i, hi]

    def tangent(t):
        u = 1 - t
        return (t1 - t0) * (
            u * u * (p[:, 1] - p[:, 0])
            + 2 * u * t * (p[:, 2] - p[:, 1])
            + t * t * (p[:, 3] - p[:, 2])
        )

    b = a + tangent(t0)
    c = d - tangent(t1)
    norm = lambda v: np.linalg.norm(v, axis=-1)
    bound = 0.75 * np.maximum(norm(a - 2 * b + c), norm(b - 2 * c + d))
    e = d - a
    dot = lambda x, y: np.sum(x * y, axis=-1)
    length = dot(e, e)
    safe = np.where(length > 0, length, 1)
    first = dot(b - a, e) / safe
    last = dot(c - a, e) / safe
    if mode.endswith("geom"):
        ordered = (length > 0) & (first >= 0) & (first <= last) & (last <= 1)
        distances = np.maximum(
            norm(b - a - e * first[:, None]), norm(c - a - e * last[:, None])
        )
        bound = np.where(ordered, np.minimum(bound, distances), bound)
    assert bound.max() <= 0.25
    # Actual sampled curve-to-corresponding-segment distances, not just a bound.
    errors = np.zeros(len(curves))
    for s in np.arange(1, 64) / 64:
        diff = (basis((t0 + (t1 - t0) * s).ravel())[:, :, None] * p).sum(axis=1) - a
        f = (dot(e, diff) / safe).clip(0, 1)
        np.maximum.at(errors, i, norm(diff - e * f[:, None]))
    counts = np.bincount(i)
    print(
        mode,
        "gallery",
        counts[: len(gallery)].sum(),
        "stress total",
        len(i),
        "max segments",
        counts.max(),
        "sample max",
        errors.max(),
        "bound",
        bound.max(),
        "depth",
        np.log2(64 / (hi - lo).min()),
    )
    print("gallery errors", errors[: len(gallery)].round(4))
    return traces


traces = {m: analyze(m) for m in ("dc", "fd", "dcgeom", "fdgeom")}
assert traces["dc"] == traces["fd"]
for folder in sorted(root.glob("[12]x")):
    for m in traces:
        times = json.loads((folder / (m + "-255-x8.json")).read_text())
        print(folder.name, m, round(times["cpu"], 2), round(times["total"], 2))
    for alpha in (128, 255):
        imgs = {
            m: np.array(Image.open(folder / f"{m}-{alpha}.png").convert("RGB"))
            for m in traces
        }
        assert np.array_equal(imgs["dc"], imgs["fd"])
        print(
            alpha,
            "geom changed pixels",
            np.any(imgs["dcgeom"] != imgs["fdgeom"], axis=-1).sum(),
        )
        if alpha == 128:
            for m in ["fd", "fdgeom"]:
                opacity = (255.0 - imgs[m][:, :, 0]) / 220
                print(m, "over 60% pixels", (opacity > 0.6).sum(), "max", opacity.max())
