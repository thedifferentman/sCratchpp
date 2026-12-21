"""Pack several native em rasters into integer-stride samples of one PNG."""

import itertools
import sys
from functools import cache

import numpy as np
from physical_em import BANK, OUT, asset, demo, tile_size
from PIL import Image

K = 31
ROOT = OUT / "stride"
SIZES = (72, 36, 24, 18, 12, 9)
# (file name, em on this sheet, weight of the full resolution)
CASES = {
    "native": [(str(p), (p,), 1) for p in SIZES],
    "raw": [("raw", SIZES, 1)],
    "phase": [("phase", SIZES, 1)],
    "mix": [("mix", SIZES, 1)],
    "guard": [("guard", SIZES, 2.5)],
    "soft": [("soft", SIZES, 1)],
    "clean": [("clean", (72, 36, 24, 18), 1), ("12", (12,), 1), ("9", (9,), 1)],
    "mild": [
        ("mild", (72, 36, 24), 1),
        ("18", (18,), 1),
        ("12", (12,), 1),
        ("9", (9,), 1),
    ],
    "area": [("area", SIZES, 1)],
    "hybrid": [("hybrid", (72, 36, 24, 18), 1), ("12", (12,), 1), ("9", (9,), 1)],
    "blend": [("blend", SIZES, 1)],
    "balanced": [("balanced", (72, 36, 24, 18), 1), ("12", (12,), 1), ("9", (9,), 1)],
    "fit": [("fit", (72, 36, 24, 18), 1), ("12", (12,), 1), ("9", (9,), 1)],
    "split": [("large", (72, 36, 18, 9), 1), ("small", (24, 12), 1)],
    "pair": [("pair72", (72, 36), 1), ("pair24", (24, 12), 1), ("pair18", (18, 9), 1)],
}


@cache
def glyphs(p):
    n = tile_size(p)
    a = np.array(Image.open(asset(p)))[:, :, 3]
    return (
        a.reshape(n, 32, n, 32)
        .transpose(1, 3, 0, 2)
        .reshape(-1, n, n)[:960]
        .astype(np.float32)
    )


def save(name, a, k=K):
    n = a.shape[1]
    cells = np.zeros((k * k, n, n), np.uint8)
    cells[: len(a)] = a
    tile = cells.reshape(k, k, n, n).transpose(2, 0, 3, 1).reshape(n * k, n * k)
    # The entire page shares one ink color. Alpha is the palette index.
    png = Image.fromarray(tile)
    png.putpalette(list(bytes.fromhex(demo.INK[1:])) * 256)
    path = ROOT / (name + ".png")
    png.save(path, transparency=bytes(range(256)))
    return path


def slices(n, d, y, x):
    # Source coordinate i*d + phase, with i=0 at the target center.
    h = n // 2

    def axis(r):
        first = (-h - r + d - 1) // d
        last = (h - 1 - r) // d + 1
        return slice(h + r + d * first, h + r + d * last, d), slice(first, last)

    a, b = axis(y)
    c, e = axis(x)
    return (a, c), (b, e)


def window(a, region):
    r = a.shape[-1] // 2
    y, x = region
    return a[:, r + y.start : r + y.stop, r + x.start : r + x.stop]


def extract(a, p, d, phase):
    y, x = phase
    h = tile_size(p) // 2
    ix = np.arange(-h, h) * d + a.shape[-1] // 2
    yy, xx = ix + y, ix + x
    inside_y = (yy >= 0) & (yy < a.shape[-1])
    inside_x = (xx >= 0) & (xx < a.shape[-1])
    out = np.zeros((len(a), 2 * h, 2 * h), dtype=np.float32)
    out[:, inside_y[:, None] & inside_x] = a[
        :, yy[inside_y, None], xx[inside_x]
    ].reshape(len(a), -1)
    return out


def phases(sizes, priority, separate=False):
    # Minimize the increase in weighted SSE when a sample grid is added.
    # Hold the other grids fixed and re-optimize one grid at a time.
    p0 = sizes[0]
    sample = {p: glyphs(p)[::15] for p in sizes}
    n = tile_size(p0)
    # Make room below the baseline for descenders from the 18 px raster.
    shift = -2 if p0 == 72 else 0
    assert not glyphs(p0)[:, :-shift].any()
    points = {p0: (shift, 0)}
    bounds = {}
    for p in sizes:
        yy, xx = np.nonzero(glyphs(p).any(axis=0))
        h = tile_size(p) // 2
        bounds[p] = ((yy.min() - h, yy.max() - h), (xx.min() - h, xx.max() - h))
    candidates = {}
    for p in sizes[1:]:
        d = p0 // p
        assert d * p == p0
        options = []
        for y, x in itertools.product(
            range(-d + shift, 2 * d + 1 + shift), range(-d, 2 * d + 1)
        ):
            src, dst = slices(n, d, y, x)
            if (
                min(b.start for b in dst) < -tile_size(p) // 2
                or max(b.stop for b in dst) > tile_size(p) // 2
            ):
                continue
            # Reject shifts that would lose even one antialiased pixel.
            if any(b.start > lo or b.stop <= hi for b, (lo, hi) in zip(dst, bounds[p])):
                continue
            options.append(((y, x), src, window(sample[p], dst)))
        candidates[p] = options

    def put(p, sign):
        d = p0 // p
        src, dst = slices(n, d, *points[p])
        den[src] += sign * d * d
        num[(slice(None), *src)] += sign * d * d * window(sample[p], dst)

    den = np.full((n, n), priority, dtype=np.float32)
    num = np.roll(sample[p0], shift, axis=1) * priority
    for _ in range(6):
        last = points.copy()
        for p in sizes[1:]:
            w = (p0 // p) ** 2
            if p in points and not separate:
                put(p, -1)

            def cost(option, w=w):
                _, src, target = option
                a = den[src]
                diff = num[(slice(None), *src)] / a - target
                return np.sum(np.square(diff) * (a / (a + w)), dtype=np.float64)

            points[p] = min(candidates[p], key=cost)[0]
            if not separate:
                put(p, 1)
        if last == points or separate:
            break
    return points


def average(base, d):
    # Center an area filter on the actual texel, using half weights at
    # the endpoints of even footprints. No cross-glyph filtering.
    from scipy.ndimage import convolve1d

    kernel = np.ones(d + 1 - d % 2, dtype=np.float32) / d
    if d % 2 == 0:
        kernel[[0, -1]] *= 0.5
    for axis in [1, 2]:
        base = convolve1d(base, kernel, axis=axis, mode="constant")
    return base


def solve(sizes, points, priority, name):
    p0 = sizes[0]
    num = np.roll(glyphs(p0), points[p0][0], axis=1) * priority
    den = np.full(num.shape[1:], priority, dtype=np.float32)
    base = num / priority
    blend = name in ("blend", "balanced")
    aligned = blend or name in ("area", "hybrid", "fit")
    for p in sizes[1:]:
        d = p0 // p
        src, dst = slices(num.shape[-1], d, *points[p])
        target = (
            average(base, d)[(slice(None), *src)] if aligned else window(glyphs(p), dst)
        )
        if blend:
            target = 0.55 * target + 0.45 * window(glyphs(p), dst)
        if name == "fit":
            target = 0.67 * target + 0.33 * window(glyphs(p), dst)
        num[(slice(None), *src)] += d * d * target
        den[src] += d * d
    if not aligned and name not in ("soft", "clean", "mild"):
        return np.rint(num / den)
    # Penalize abrupt differences between the corrections of neighbouring
    # pixels. Bounds also prevent adding dots far outside the original ink.
    strength = 0.65
    if blend:
        base = base * 0.68
        strength = 1.4
    if aligned:
        lo, hi = -base, 255 - base
    else:
        from scipy.ndimage import maximum_filter, minimum_filter

        limit = 125 if name == "soft" else 84
        lo = np.maximum(-limit, minimum_filter(base, (1, 3, 3)) - base)
        hi = np.minimum(limit, maximum_filter(base, (1, 3, 3)) - base)
    if name == "fit":
        lo, hi = np.maximum(lo, -62), np.minimum(hi, 62)
    rhs = num - den * base
    delta = np.zeros_like(base)
    for _ in range(12):
        adj = np.pad(delta, ((0, 0), (1, 1), (1, 1)))
        neighbours = (
            adj[:, 1:-1, :-2] + adj[:, 1:-1, 2:] + adj[:, :-2, 1:-1] + adj[:, 2:, 1:-1]
        )
        delta = np.clip((rhs + strength * neighbours) / (den + 4 * strength), lo, hi)
    if aligned:
        return np.rint(np.rint((base + delta) * 31 / 255) * 255 / 31)
    return np.rint(base + delta)


def metrics(test, ref):
    # Compare alpha to the exact raster for the same target em.
    diff = np.abs(test - ref)
    solid = ref >= 130
    empty = ref <= 25
    return [
        100 * diff.sum() / ref.sum(),
        100 * ((test <= 25) & solid).sum() / solid.sum(),
        100 * ((test >= 130) & empty).sum() / solid.sum(),
        100 * (test.sum() / ref.sum() - 1),
        100 * np.percentile(diff.sum((1, 2)) / ref.sum((1, 2)), 95),
    ]


def prepare(case):
    layout = {}
    paths = []
    print(case, "em  (y,x)  L1% lost% added% inkChange% p95L1%")
    for name, sizes, priority in CASES[case]:
        p0 = sizes[0]
        if name == "raw" or len(sizes) == 1:
            points = {p: ((p0 // p - 1) // 2,) * 2 for p in sizes}
        else:
            points = phases(sizes, priority, name == "phase")
        if name in ("raw", "phase") or len(sizes) == 1:
            source = np.roll(glyphs(p0), points[p0][0], axis=1)
        else:
            source = solve(sizes, points, priority, name)
        path = save(name, source)
        for p in sizes:
            d = p0 // p
            actual = extract(source, p, d, points[p])
            print(p, points[p], *(f"{v:.2f}" for v in metrics(actual, glyphs(p))))
            layout[p] = (len(paths) + 2, d, *points[p], K, 0)
        paths.append(path)
    if case == "fit":
        # Place both native small sizes side by side in slot space.
        small = np.concatenate(
            [glyphs(12), np.pad(glyphs(9), ((0, 0), (1, 1), (1, 1)))]
        )
        paths[1:] = [save("tiny", small, 44)]
        layout[12] = (3, 1, 0, 0, 44, 0)
        layout[9] = (3, 1, 0, 0, 44, 960)
    print("PNG MiB", round(sum(path.stat().st_size for path in paths) / 2**20, 3))
    return layout, paths


if __name__ == "__main__":
    ROOT.mkdir(exist_ok=True, parents=True)
    BANK.mkdir(exist_ok=True)
    for case in sys.argv[1:] or CASES:
        prepare(case)
