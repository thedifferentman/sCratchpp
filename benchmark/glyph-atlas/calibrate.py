"""Generate a two-colour pen width probe and an adaptive phase atlas test."""

import hashlib
import io
import itertools
import json
import zipfile

import numpy as np
from PIL import Image

from build import OUT

STEP = 420 / 1251
SHIFT = 0
DEPTH = 11
N = 2**DEPTH


def tree():
    w = np.arange(480, 2049)[:, None]
    x = np.arange(-207, 208)[None, :]
    # CPU collision samples floor(float32(u) * (width-1)).
    a = (0.5 + x * np.float32(1 / 480).item()).astype(np.float32).astype(float) * (
        w - 1
    )
    # GL viewport truncates the positive origin. Keep this multiplication order.
    y = ((np.floor(a) - np.floor(w / 480 * 240) + 0.5) * 480 / w - SHIFT) / STEP + 625.5
    gap = abs(y - y.round())
    bits = np.floor(y) % 2
    table = [0] * (2 * N - 1)

    def build(ix, node):
        if len(ix) == 1:
            # Duplicate early leaves so each lookup always takes eleven probes.
            lo, hi = node, node + 1
            while lo < N:
                lo *= 2
                hi *= 2
            table[lo - 1 : hi - 1] = [int(ix[0] + 480)] * (hi - lo)
            return
        s = bits[ix].sum(0)
        g = gap[ix].min(0)
        m = np.minimum(len(ix) - s, s) * (g > 0.0012) + np.minimum(0.1, g)
        j = m.argmax()
        assert m[j] >= 1 and node < N, (node, len(ix), m[j])
        table[node - 1] = int(x[0, j])
        for z in (0, 1):
            build(ix[bits[ix, j] == z], node * 2 + z)

    build(np.arange(len(w)), 1)
    return table


def make(demo, cache=False):
    name = "cal-cached" if cache else "cal-show" if demo else "cal-only"
    with zipfile.ZipFile(OUT / "wall-phase32/build/project.sb3") as z:
        p = json.loads(z.read("project.json"))
        t = p["targets"][1]
        assets = {c["md5ext"]: z.read(c["md5ext"]) for c in t["costumes"]}
    b = t["blocks"]
    t["lists"]["tree"] = ["tree", tree()]
    for k in ["node", "width", "q"]:
        t["variables"][k] = [k, 0]

    def costume(label, img):
        buf = io.BytesIO()
        img.save(buf, format="PNG")
        data = buf.getvalue()
        h = hashlib.md5(data).hexdigest()
        assets[h + ".png"] = data
        t["costumes"].append(
            {
                "assetId": h,
                "name": label,
                "md5ext": h + ".png",
                "dataFormat": "png",
                "bitmapResolution": 2,
                "rotationCenterX": img.width / 2,
                "rotationCenterY": img.height / 2,
            }
        )

    strip = Image.new("RGB", (1251, 24), "#00ffff")
    for x in range(1, 1251, 2):
        strip.paste("#ff0000", (x, 0, x + 1, 24))
    costume("strip", strip)
    costume("dot", Image.new("RGB", (2, 2), "black"))

    def put(i, k, v):
        if isinstance(v, str) and v in b:
            b[v]["parent"] = i
            val = [2, v]
        elif isinstance(v, str):
            uid = next(uid for uid, x in t["variables"].items() if x[0] == v)
            val = [3, [12, v, uid], [4, "0"]]
        else:
            val = [1, [4, str(v)]]
        b[i]["inputs"][k] = val

    def op(code, **args):
        i = "cal" + str(len(b))
        b[i] = {
            "opcode": code,
            "next": None,
            "parent": None,
            "inputs": {},
            "fields": {},
            "shadow": False,
            "topLevel": False,
        }
        for k, v in args.items():
            put(i, k, v)
        return i

    def chain(*ids):
        for i, j in itertools.pairwise(ids):
            b[i]["next"] = j
            b[j]["parent"] = i
        return ids[0]

    def setv(k, v):
        i = op("data_setvariableto", VALUE=v)
        b[i]["fields"]["VARIABLE"] = [k, k]
        return i

    def lookup():
        i = op("data_itemoflist", INDEX="node")
        b[i]["fields"]["LIST"] = ["tree", "tree"]
        return i

    def div(a, c):
        return op("operator_divide", NUM1=a, NUM2=c)

    def mul(a, c):
        return op("operator_multiply", NUM1=a, NUM2=c)

    def add(a, c):
        return op("operator_add", NUM1=a, NUM2=c)

    def floor(v):
        i = op("operator_mathop", NUM=v)
        b[i]["fields"]["OPERATOR"] = ["floor", None]
        return i

    def sub(a, c):
        return op("operator_subtract", NUM1=a, NUM2=c)

    def center(axis):
        # gl.viewport truncates after adding the snapped edge. On some widths
        # the fractional part of q*240 or q*180 is almost one, then rounds up.
        horizontal = axis == "x"
        half = 240 if horizontal else 180
        sign = 2 if horizontal else -2
        idx = (
            op("operator_mod", NUM1="slot", NUM2=32)
            if horizontal
            else floor(div("slot", 32))
        )
        edge = add(mul(axis, sign), floor(sub(-14, div(sub(idx, 15.5), 32))))
        pos = add(mul("q", half), edge)
        # The distance between the stamp center and its snapped left/top is
        # 14 or 15. Recover this by subtracting the snapped edge from the center.
        idx2 = (
            op("operator_mod", NUM1="slot", NUM2=32)
            if horizontal
            else floor(div("slot", 32))
        )
        inset = floor(sub(-14, div(sub(idx2, 15.5), 32)))
        origin = floor(mul("q", half))
        adjust = sub(add(mul(axis, sign), add(origin, inset)), floor(pos))
        return div(add(mul(axis, 2), mul(1 if horizontal else -1, adjust)), "q")

    touch = op("sensing_touchingcolor")
    b[touch]["inputs"]["COLOR"] = [1, [9, "#ff0000"]]
    loop = chain(
        op("motion_gotoxy", X=lookup(), Y=0),
        setv("node", mul("node", 2)),
        op("control_if", CONDITION=touch, SUBSTACK=setv("node", add("node", 1))),
    )
    first = chain(
        op("pen_clear"),
        op("looks_switchcostumeto", COSTUME=3),
        op("looks_setsizeto", SIZE=200 * STEP),
        op("motion_gotoxy", X=SHIFT, Y=0),
        op("pen_stamp"),
        op("looks_switchcostumeto", COSTUME=4),
        op("looks_setsizeto", SIZE=60),
        setv("node", 1),
        op("control_repeat", TIMES=DEPTH, SUBSTACK=loop),
        setv("width", lookup()),
        setv("q", div("width", 480)),
    )
    old = next(
        i
        for i, v in b.items()
        if v["opcode"] == "pen_clear" and not i.startswith("cal")
    )
    if cache:
        # Benchmark only. Green flags reuse the calibration at a fixed viewport.
        first = op(
            "control_if",
            CONDITION=op("operator_equals", OPERAND1="q", OPERAND2=0),
            SUBSTACK=first,
        )
    chain(b[old]["parent"], first)
    last = first
    while b[last]["next"]:
        last = b[last]["next"]
    chain(last, old)
    if not demo:
        for v in t["lists"].values():
            if v[0] == "atlas::text":
                v[1] = []
    else:
        for i in list(b):
            if b[i]["opcode"] == "looks_setsizeto" and not i.startswith("cal"):
                put(i, "SIZE", div(200, mul("q", 32)))
            if b[i]["opcode"] == "operator_divide" and b[i]["inputs"]["NUM2"] == [
                1,
                [4, "64"],
            ]:
                put(i, "NUM2", mul("q", 32))
            if i.startswith("phase") and b[i]["opcode"] in (
                "operator_add",
                "operator_subtract",
            ):
                arg = b[i]["inputs"]["NUM1"][1]
                if isinstance(arg, list) and arg[1] in ("x", "y"):
                    put(i, "NUM1", center(arg[1]))
    dest = OUT / name / "build"
    dest.mkdir(exist_ok=True, parents=True)
    with zipfile.ZipFile(dest / "project.sb3", "w", 8) as z:
        z.writestr("project.json", json.dumps(p))
        for k, v in assets.items():
            z.writestr(k, v)
    print(name, len(b))


if __name__ == "__main__":
    make(False)
    make(True)
    make(True, cache=True)
