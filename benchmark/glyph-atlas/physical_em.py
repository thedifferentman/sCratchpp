"""Compare physical-em banks and decimation on the Print Engine character set."""

import sys

import numpy as np

from build import OUT, ROOT

DEMO = ROOT.parent / "scrpp-PrintEngine"
sys.path.insert(0, str(DEMO / "tools"))
import prepare as demo

BANK = OUT / "em-bank"
SIZES = np.arange(9, 25)
QS = np.arange(480, 2049) / 480
WALL = demo.wall()


def tile_size(p):
    return 2 * int(np.ceil(p * 0.56 + 1))


def asset(p):
    name = f"em{p}.png"
    path = BANK / name
    if not path.exists():
        cells = [(c, p, f, color) for c, _, f, color in WALL]
        demo.OUT = BANK
        demo.atlas(cells, 32, tile_size(p), 1, name)
    return path


def choose(e, upper, lower=9):
    # Cover the continuous interval backwards, minimizing the highest required
    # em at every step. Allow half a pixel for the integer rasterizer.
    levels = []
    while upper > lower:
        k = max(lower, int(np.ceil(upper - max(0.5, e * upper) - 1e-9)))
        levels.append(k)
        upper = min(k - 0.5, k / (1 + e))
    return np.array(levels[::-1])


def summary():
    demo.design()
    styles = [
        (c, f, col, round(s * q))
        for group in [*demo.styles, WALL]
        for c, s, f, col in group
        for q in demo.SCALES
    ]
    print("demo keys", len(styles), len(set(styles)))
    target = SIZES[:, None] * QS
    q0 = np.array(demo.SCALES)
    product = np.rint(SIZES[:, None] * q0).astype(int).flatten()
    # The demo moves to the higher resolution on exact midpoints.
    old = np.rint(
        SIZES[:, None] * q0[np.searchsorted((q0[:-1] + q0[1:]) / 2, QS, side="right")]
    )

    def nearest(bank):
        return bank[np.argmin(abs(target[:, :, None] - bank), axis=2)]

    def stats(tag, levels, actual):
        err = abs(actual / target - 1) * 100
        mib = sum(4 * (tile_size(i) * 32) ** 2 for i in levels) / 2**20
        size = sum(asset(i).stat().st_size for i in levels) / 2**20
        print(
            tag,
            len(levels),
            f"PNG MiB {size:.2f} RGBA {mib:.2f}",
            f"mean p95 worst {err.mean():.2f} {np.percentile(err, 95):.2f} {err.max():.2f}",
            f"max pixels {abs(target - actual).max():.3f}",
        )

    stats("legacy", product, old)
    stats("exact legacy union", np.unique(product), old)
    for e in (0, 0.03, 0.05, 0.075, 0.10):
        bank = choose(e, target.max())
        actual = nearest(bank)
        stats(e, bank, actual)
        if e == 0.05:
            print("5% bank", bank)

    def compare():
        e = abs(old / target - 1).max()
        bank = choose(e, target.max())
        stats("same worst", bank, nearest(bank))
        # A new nearest-em bank retaining the demo's nominal 9pt presets
        # keeps those sizes available even on a single preset font.
        anchors = np.unique(old[0]).astype(int)
        merged = np.union1d(choose(0.05, target.max()), anchors)
        stats("anchored", merged, nearest(merged))
        print("anchors", anchors, "merged", merged)

    compare()
    target = target[:1]
    old = old[:1]
    stats("wall old", np.unique(old).astype(int), old)
    for e in (abs(old / target - 1).max(), 0.10, 0.05):
        bank = choose(e, target.max())
        print(bank)
        stats("wall", bank, nearest(bank))
    print(
        "9..48",
        [(e, len(choose(e, 48 * QS.max()))) for e in (0, 0.03, 0.05, 0.075, 0.1)],
    )


if __name__ == "__main__":
    BANK.mkdir(exist_ok=True)
    demo.OUT = BANK
    summary()
