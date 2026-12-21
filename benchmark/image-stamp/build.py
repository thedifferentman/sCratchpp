"""Build standalone image-stretch probes. W and H are physical pen pixels."""

import json
import subprocess
import zipfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "build/image-stamp"
N = 64
K = 16
CASES = [
    (160, 80),
    (128, 128),
    (171, 63),
    (91, 147),
    (246, 42),
    (42, 210),
    (113, 87),
    (33, 31),
    (63, 128),
    (192, 96),
    (96, 64),
    (240, 96),
    (128, 80),
    (80, 80),
    (120, 75),
    (213, 121),
]
# For t=2,4,1,5,8 the 320 px square appears at (320/t, 320/(t+2)).
MOSAIC = [(160, 80), (80, 160 / 3), (320, 320 / 3), (64, 320 / 7), (40, 32)]


def chart():
    y, x = np.indices((64, 64))
    data = np.stack((20 + x * 2, 48 + y * 2, 140 + x, 78 + y * 2), axis=2).astype(
        "uint8"
    )
    im = Image.fromarray(data)
    d = ImageDraw.Draw(im)
    for i in range(8, 64, 8):
        d.line((0, i, 63, i), fill="#c2ecff82")
        d.line((i, 0, i, 63), fill="#c2ecff82")
    d.rectangle((0, 0, 63, 63), outline="#142c55df", width=2)
    d.ellipse((6, 6, 57, 57), outline="#ffcb56ee", width=2)
    d.polygon([(18, 16), (50, 32), (18, 48)], fill="#14cfb4d0")
    d.ellipse((23, 23, 35, 35), fill="#00000000")
    d.line((6, 52, 56, 9), fill="#fff9faed")
    d.rectangle((44, 45, 58, 54), fill="#f35b5bc0")
    return im


def var(s):
    return f'(data_variable VARIABLE="{s}")'


def expr(x):
    if isinstance(x, str):
        return x if x.startswith("(") else var(x)
    return str(x)


def op(a, sign, b):
    key = {"+": "add", "-": "subtract", "*": "multiply", "/": "divide", "%": "mod"}[
        sign
    ]
    return f"(operator_{key} NUM1={expr(a)} NUM2={expr(b)})"


def setv(key, value):
    return f'data_setvariableto VARIABLE="{key}" VALUE={expr(value)};'


def effect(key, value):
    return f'looks_seteffectto EFFECT="{key}" VALUE={expr(value)};'


def size(value):
    return f"looks_setsizeto SIZE={expr(value)};"


def stamp(x, y):
    return (
        f"motion_gotoxy X={expr(op(x, '/', 'q'))} Y={expr(op(y, '/', 'q'))}; pen_stamp;"
    )


def floor(x):
    return f'(operator_mathop OPERATOR="floor" NUM={expr(x)})'


def program(method, im):
    c = []
    assets = []
    if method in ["rows", "single", "quad", "pair"]:
        k = {"rows": K, "single": 1, "quad": 4, "pair": 2}[method]
        length = 448 if method == "pair" else k * 256
        # Only a single destination pixel centre intersects each compressed strip.
        pix = np.repeat(np.asarray(im), length // N, axis=1)
        for y in range(0, N, k):
            assets.append(Image.fromarray(pix[y : y + k]))
        # Pixelate just below 1 texel breaks exact half-way ties towards +x.
        c += [
            setv("s", op("w", "/", length)),
            size(op(op("s", "*", 200), "/", "q")),
            effect("PIXELATE", 4.9998),
            setv("i", 0),
            "control_repeat TIMES=" + var("h") + " SUBSTACK=%{",
            setv("j", floor(op(op(op("i", "+", 0.5), "*", N), "/", "h"))),
            "looks_switchcostumeto COSTUME=" + op(2, "+", floor(op("j", "/", k))) + ";",
            setv("dy", op(op(op("j", "%", k), "-", (k - 1) / 2), "*", "s")),
            stamp(
                "cx",
                op(op("cy", "+", op(op("h", "-", 1), "/", 2)), "-", op("i", "-", "dy")),
            ),
            'data_changevariableby VARIABLE="i" VALUE=1; %};',
        ]
    else:
        c += ["looks_switchcostumeto COSTUME=2;"]
        if method in ["fish", "far"]:
            big = method == "far"
            side, span, offset = (4096, 64, 1920) if big else (2048, 128, 1536)
            rho = offset / 2048
            tex = Image.new("RGBA", (side, 4096))
            tex.paste(
                im.resize((span, span), 0),
                ((side - span) // 2, 2048 + offset - span // 2),
            )
            assets = [tex]
            c += [
                setv("f", op("w", "/", "h")),
                effect("FISHEYE", op(op("f", "-", 1), "*", 100)),
                setv(
                    "r",
                    f'(operator_mathop OPERATOR="e ^" NUM={op(float(np.log(rho)), "/", "f")})',
                ),
                setv("s", op(op("w", "*", rho / span), "/", "r")),
                size(op(op("s", "*", 200), "/", "q")),
                stamp("cx", op("cy", "+", op(op("r", "*", 2048), "*", "s"))),
            ]
        elif method == "mosaic":
            tex = Image.new("RGBA", (1024, 1022))
            tex.paste(im.resize((320, 320), 0), (352, 351))
            assets = [tex]
            c += [
                setv("a", op(1024, "+", op(320, "/", "w"))),
                setv("m", op(2, "*", floor(op(op("w", "/", 2), "+", 2)))),
                effect("MOSAIC", op(op("m", "-", 1), "*", 10)),
                size(op(op("m", "*", 200), "/", op("a", "*", "q"))),
                stamp("cx", "cy"),
            ]
        elif method == "preset":
            assets = [im.resize((128, 64), 0)]
            c += [
                size(op(op("w", "*", 200), "/", op(128, "*", "q"))),
                effect("PIXELATE", 4.9998),
                stamp("cx", "cy"),
            ]
        else:
            raise ValueError(method)
    return assets, c


def build(method, im, generator=program):
    dest = OUT / method
    src, res = dest / "src", dest / "resources"
    src.mkdir(parents=True, exist_ok=True)
    res.mkdir(exist_ok=True)
    assets, ops = generator(method, im)
    manifest = """version = 1
[package]
name = "stretch"
[turbowarp]
high_quality_pen = true
remove_limits = true
offscreen_sprites = true
[[lists]]
file = "params.txt"
readonly = true
"""
    for i, asset in enumerate(assets):
        asset.save(res / f"p{i}.png")
        manifest += f'[[costumes]]\nfile="p{i}.png"\nbitmap=true\n'
    (dest / "sCrpp.toml").write_text(manifest)
    (res / "params.txt").write_text("160\n80\n2\n1\n0\n0\n")
    pre = [
        setv(
            key,
            f'(operator_add NUM1=0 NUM2=(data_itemoflist LIST="stretch::params" INDEX={i}))',
        )
        for i, key in enumerate(["w", "h", "q", "count", "cx", "cy"], 1)
    ]
    code = """
#include <scratch.hpp>
int main(){
    scratch::pen_up();
    scratch::point_in_direction(90);
    asm volatile(R"asm(
      looks_hide;
      pen_clear;
      looks_cleargraphiceffects;
      @PRE@
      control_repeat TIMES=(data_variable VARIABLE="count") SUBSTACK=%{
        @OPS@
      %};
    )asm" ::: "memory");
}
"""
    (src / "main.cpp").write_text(
        code.replace("@PRE@", "\n".join(pre)).replace("@OPS@", "\n".join(ops))
    )
    subprocess.run(["scrate", "build"], cwd=dest, check=True, stdout=subprocess.DEVNULL)
    sb3 = dest / "build/project.sb3"
    with zipfile.ZipFile(sb3) as z:
        targets = json.loads(z.read("project.json"))["targets"]
    print(
        method,
        len(assets),
        sum(a.width * a.height * 4 for a in assets),
        sb3.stat().st_size,
        sum(len(t["blocks"]) for t in targets),
        flush=True,
    )


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    im = chart()
    (OUT / "chart.bin").write_bytes(im.tobytes())
    im.save(OUT / "chart.png")
    (OUT / "cases.json").write_text(json.dumps({"normal": CASES, "mosaic": MOSAIC}))
    for method in ["rows", "pair", "quad", "single", "mosaic", "fish", "far", "preset"]:
        build(method, im)
