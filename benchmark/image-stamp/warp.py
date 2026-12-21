"""Compare fixed inverse warps and simple aspect presets on the same test chart."""

import json
from math import log

import numpy as np
from PIL import Image

from build import OUT, build, chart, effect, op, setv, size, stamp

# Horizontal texture span A, vertical tangent-plane span B, calibration f0.
# Only these spans vary. All specimens share the same physical radius and canvas.
MODES = {
    "square128": (128, 128, 1),
    "bend128": (128, 128, 2),
    "square256": (256, 256, 1),
    "bend256": (256, 256, 2),
    "aspect2": (128, 64, 1),
}
SIDE = 4096
D = 1856
RHO = D / (SIDE / 2)
CASES = [
    (160, h) for h in [80, 160, 128, 112, 96, 90, 84, 82, 78, 76, 72, 64, 56, 48, 40]
]
CASES += [
    (w, h)
    for w, h in [
        (80, 160),
        (64, 192),
        (96, 48),
        (128, 64),
        (192, 96),
        (240, 120),
        (171, 87),
        (137, 93),
        (208, 75),
    ]
]
PROBE = "lookup256"


def texture(im, a, b, f0):
    # Invert the calibration shader at each texel centre in a local window.
    # A/B already includes any fixed aspect change.
    n = 352
    y, x = np.indices((n, n)) + 0.5 - n / 2
    y += D
    factor = (np.hypot(x, y) / D) ** (1 / f0 - 1)
    u = (x * factor / a + 0.5) * im.width
    v = ((y * factor - D) * f0 / b + 0.5) * im.height
    ok = (u >= 0) & (u < im.width) & (v >= 0) & (v < im.height)
    assert not (ok[[0, -1], :].any() or ok[:, [0, -1]].any())
    tile = np.zeros((n, n, 4), np.uint8)
    tile[ok] = np.asarray(im)[v[ok].astype(int), u[ok].astype(int)]
    canvas = Image.new("RGBA", (SIDE, SIDE))
    c = (SIDE - n) // 2
    canvas.paste(Image.fromarray(tile), (c, c + D))
    return canvas


def program(method, im):
    a, b, f0 = MODES["bend256" if method == PROBE else method]
    ops = [
        "looks_switchcostumeto COSTUME=2;",
        setv("f", op(op("w", "*", b / a), "/", "h")),
        effect("FISHEYE", op(op("f", "-", 1), "*", 100)),
        setv("r", f'(operator_mathop OPERATOR="e ^" NUM={op(log(RHO), "/", "f")})'),
        setv("s", op(op("w", "*", RHO / a), "/", "r")),
        size(op(op("s", "*", 200), "/", "q")),
        stamp("cx", op("cy", "+", op("w", "*", D / a))),
    ]
    if method == PROBE:
        # Encode the absolute texel address in 24-bit RGB, without premultiplication loss.
        canvas = Image.new("RGBA", (SIDE, SIDE))
        y, x = np.indices((352, 352)) + (SIDE - 352) // 2
        y += D
        tile = np.stack(
            [x % 256, y % 256, x // 256 + 16 * (y // 256), np.full_like(x, 255)], axis=2
        )
        canvas.paste(
            Image.fromarray(tile.astype(np.uint8)), (int(x.min()), int(y.min()))
        )
        return [canvas], ops
    return [texture(im, a, b, f0)], ops


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "warp.json").write_text(json.dumps({"normal": CASES}))
    (OUT / "lookup.json").write_text(json.dumps({"normal": [(160, 64), (160, 96)]}))
    for name in [*MODES, PROBE]:
        build(name, chart(), program)
