"""Minimal SB3 for non-colour resize probes. Run after calibrate.py."""

import copy
import hashlib
import json
import zipfile

from build import OUT

dest = OUT / "resize-probe"
dest.mkdir(exist_ok=True)
with zipfile.ZipFile(OUT / "cal-only/build/project.sb3") as z:
    p = json.loads(z.read("project.json"))
    stage, dot = p["targets"]
    dot["costumes"] = dot["costumes"][-1:]
    assets = {
        c["md5ext"]: z.read(c["md5ext"]) for t in p["targets"] for c in t["costumes"]
    }
for t in p["targets"]:
    for key in ("lists", "variables", "blocks", "broadcasts"):
        t[key] = {}
dot.update(name="Dot", currentCostume=0, visible=True, x=0, y=0, size=60)
edge = copy.deepcopy(dot)
svg = b'<svg xmlns="http://www.w3.org/2000/svg" width="8" height="8" viewBox="0 0 8 8"><rect width="4" height="8"/></svg>'
h = hashlib.md5(svg).hexdigest()
assets[h + ".svg"] = svg
edge.update(
    name="Edge",
    layerOrder=2,
    x=0,
    size=100,
    costumes=[
        {
            "name": "half",
            "dataFormat": "svg",
            "assetId": h,
            "md5ext": h + ".svg",
            "bitmapResolution": 1,
            "rotationCenterX": 4.2,
            "rotationCenterY": 4,
        }
    ],
)
p["targets"].append(edge)
b = dot["blocks"]


def block(name, opcode, parent=None, **inputs):
    b[name] = {
        "opcode": opcode,
        "inputs": inputs,
        "fields": {},
        "topLevel": parent is None,
        "parent": parent,
        "next": None,
        "shadow": False,
    }
    if parent is None:
        b[name].update(x=50, y=50)
    return b[name]


prev = "flag"
block(prev, "event_whenflagclicked")


def append_block(name, code, **inputs):
    global prev
    b[prev]["next"] = name
    v = block(name, code, prev, **inputs)
    prev = name
    return v


def record(k, op, obj=None):
    dot["variables"][k] = [k, 0]
    val = k + "value"
    append_block(k, "data_setvariableto", VALUE=[2, val])["fields"]["VARIABLE"] = [k, k]
    r = block(val, op, k)
    if obj:
        menu = k + "menu"
        r["inputs"]["TOUCHINGOBJECTMENU"] = [1, menu]
        m = block(menu, "sensing_touchingobjectmenu", val)
        m["shadow"] = True
        m["fields"]["TOUCHINGOBJECTMENU"] = [obj, None]


def move(x, y):
    append_block(
        "move" + str(x), "motion_gotoxy", X=[1, [4, str(x)]], Y=[1, [4, str(y)]]
    )


move(0, 0)
record("svg", "sensing_touchingobject", "Edge")
record("mx", "sensing_mousex")
record("my", "sensing_mousey")
move(60, 0)
record("hit", "sensing_touchingobject", "_mouse_")
# Allocate the pen and dirty it after sensing, so the next run sees prior drawing.
append_block("stamp", "pen_stamp")
with zipfile.ZipFile(dest / "project.sb3", "w", 8) as z:
    z.writestr("project.json", json.dumps(p))
    for k, v in assets.items():
        z.writestr(k, v)
print(len(b), "blocks")
