"""Fixed-grid PNG interleaving experiment. Run after build.py wall-single."""

import hashlib
import io
import json
import zipfile

import numpy as np
from PIL import Image, ImageDraw, ImageFont

from build import FONT, OUT, paths


def generate(k, grid=False, quality=2):
    src = OUT / "wall-single"
    name = f"wall-gridstep{k}" if grid else f"wall-phase{k}"
    if quality != 2:
        name += f"-q{quality:g}"
    dst = OUT / name
    (dst / "build").mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(src / "build/project.sb3") as z:
        p = json.loads(z.read("project.json"))
        t = p["targets"][1]
        blank = t["costumes"][0]
        assets = {blank["md5ext"]: z.read(blank["md5ext"])}
    t["costumes"] = [blank]
    n = 2 * round(7 * quality)
    font = ImageFont.truetype(str(FONT), round(12 * quality))
    glyphs = paths()[0]
    count = k if grid else k * k
    base = 2 * k
    pitches = [base + (j + 0.25) / n for j in range(k)]
    width, height = (
        (n * base + k + 2, 2 * n * base + 2 * k + 2) if grid else (n * k, n * k)
    )
    for page in range(0, 960, count):
        a = np.zeros((height, width), np.uint8)
        for j, c in enumerate(glyphs[page : page + count]):
            mask = Image.new("L", (n, n))
            ImageDraw.Draw(mask).text(
                (n // 2, n // 2 + round(4.5 * quality)),
                c,
                fill=255,
                font=font,
                anchor="ms",
            )
            if grid:
                indices = np.floor((np.arange(2 * n) + 0.5) * pitches[j]).astype(int)
                a[np.ix_(indices[n:], indices[:n])] = mask
            else:
                a[j // k :: k, j % k :: k] = mask
        img = Image.new("RGBA", a.shape[::-1], "#1c3658")
        img.putalpha(Image.fromarray(a))
        data = io.BytesIO()
        img.save(data, format="PNG")
        raw = data.getvalue()
        h = hashlib.md5(raw).hexdigest()
        assets[h + ".png"] = raw
        t["costumes"].append(
            {
                "assetId": h,
                "name": f"p{page}",
                "md5ext": h + ".png",
                "dataFormat": "png",
                "bitmapResolution": 2,
                "rotationCenterX": 0 if grid else n * k / 2,
                "rotationCenterY": 0 if grid else n * k / 2,
            }
        )
    b = t["blocks"]

    def op(code, **args):
        i = "phase" + str(len(b))
        b[i] = {
            "opcode": code,
            "inputs": {},
            "fields": {},
            "parent": None,
            "next": None,
            "shadow": False,
            "topLevel": False,
        }
        inputs(i, **args)
        return i

    def inputs(i, **args):
        for key, v in args.items():
            if isinstance(v, str):
                if v in b:
                    b[v]["parent"] = i
                    value = [2, v]
                else:
                    value = [
                        3,
                        [
                            12,
                            v,
                            next(uid for uid, x in t["variables"].items() if x[0] == v),
                        ],
                        [4, "0"],
                    ]
            else:
                value = [1, [4, str(v)]]
            b[i]["inputs"][key] = value

    def div(x, y):
        return op("operator_divide", NUM1=x, NUM2=y)

    def sub(x, y):
        return op("operator_subtract", NUM1=x, NUM2=y)

    def mod(x, y):
        return op("operator_mod", NUM1=x, NUM2=y)

    def floor(x):
        i = op("operator_mathop", NUM=x)
        b[i]["fields"] = {"OPERATOR": ["floor", None]}
        return i

    def offset(a):
        return div(sub(a, (k - 1) / 2), quality * k)

    def snap(v):
        if quality == int(quality):
            return v
        return div(
            op("operator_round", NUM=op("operator_multiply", NUM1=v, NUM2=quality)),
            quality,
        )

    for i in list(b):
        block = b[i]
        code = block["opcode"]
        if code == "data_setvariableto" and block["fields"]["VARIABLE"][0] in (
            "next",
            "slot",
        ):
            inputs(
                i,
                VALUE=floor(div("id", count))
                if block["fields"]["VARIABLE"][0] == "next"
                else mod("id", count),
            )
        if grid and code == "looks_setsizeto":

            def pitch():
                return op(
                    "operator_add",
                    NUM1=base,
                    NUM2=div(op("operator_add", NUM1="slot", NUM2=0.25), n),
                )

            inputs(i, SIZE=div(100, pitch()))
            fx = op(
                "looks_seteffectto", VALUE=op("operator_multiply", NUM1=5, NUM2=pitch())
            )
            b[fx]["fields"] = {"EFFECT": ["PIXELATE", None]}
            b[fx]["parent"] = i
            b[fx]["next"] = block["next"]
            b[block["next"]]["parent"] = fx
            block["next"] = fx
        elif code == "looks_setsizeto":
            inputs(i, SIZE=200 / (quality * k))
        if grid and code == "motion_gotoxy":
            inputs(
                i,
                X=sub("x", n / 4 + 0.01),
                Y=op("operator_add", NUM1="y", NUM2=3 * n / 4 + 0.01),
            )
            continue
        if code == "motion_gotoxy":
            inputs(
                i,
                X=sub(snap("x"), offset(mod("slot", k))),
                Y=op(
                    "operator_add", NUM1=snap("y"), NUM2=offset(floor(div("slot", k)))
                ),
            )
    used = set()

    def visit(i):
        if not isinstance(i, str) or i in used:
            return
        used.add(i)
        visit(b[i]["next"])
        for v in b[i]["inputs"].values():
            for x in v[1:]:
                visit(x)

    for i in b:
        if b[i]["topLevel"]:
            visit(i)
    t["blocks"] = {i: b[i] for i in b if i in used}
    out = dst / "build/project.sb3"
    with zipfile.ZipFile(out, "w", 8) as z:
        z.writestr("project.json", json.dumps(p))
        for key, value in assets.items():
            z.writestr(key, value)
    meta = json.loads((src / "meta.json").read_text())
    meta.update(
        pages=len(t["costumes"]) - 1,
        blocks=sum(len(x["blocks"]) for x in p["targets"]),
        w=width,
        h=height,
        size=out.stat().st_size,
        cols=1 if grid else k,
        rows=k,
        quality=quality,
    )
    (dst / "meta.json").write_text(json.dumps(meta))
    print(name, meta["blocks"], meta["pages"], meta["size"])


if __name__ == "__main__":
    for k in (1, 8, 32):
        generate(k)

    for k in (4, 8):
        generate(k, True)

    for q in (1, 2.5, 3, 2048 / 480):
        for k in (1, 32):
            generate(k, quality=q)
