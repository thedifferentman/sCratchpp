"""Test repeated use of a single, shared SVG silhouette at successive mip levels."""

import hashlib
import json
import zipfile

from build import OUT

dest = OUT / "svg-rearm"
dest.mkdir(exist_ok=True)
with zipfile.ZipFile(OUT / "resize-probe/project.sb3") as z:
    p = json.loads(z.read("project.json"))
    stage, dot, edge = p["targets"]
    assets = {
        c["md5ext"]: z.read(c["md5ext"]) for t in (stage, dot) for c in t["costumes"]
    }
svg = b'<svg xmlns="http://www.w3.org/2000/svg" width="1" height="1" viewBox="0 0 1 1"><rect width=".5" height="1"/></svg>'
h = hashlib.md5(svg).hexdigest()
assets[h + ".svg"] = svg
edge["costumes"][0].update(
    assetId=h, md5ext=h + ".svg", rotationCenterX=0.5, rotationCenterY=0.5
)
edge["costumes"].append(dot["costumes"][0])
edge.update(visible=False)
dot.update(blocks={}, variables={})
stage["variables"] = {
    k: [k, v] for k, v in (("scale", 100), ("hit", 0), ("copyHit", 0), ("count", 0))
}
b = edge["blocks"]
prev = None


def add(key, opcode, **inputs):
    global prev
    b[key] = {
        "opcode": opcode,
        "next": None,
        "parent": prev,
        "topLevel": not prev,
        "inputs": inputs,
        "fields": {},
        "shadow": False,
    }
    if prev:
        b[prev]["next"] = key
    else:
        b[key].update(x=25 if key == "flag" else 500, y=30)
    prev = key
    return b[key]


def num(n):
    return [1, [4, str(n)]]


def var(k):
    return [3, [12, k, k], [4, "0"]]


def sense(k):
    add(k, "data_setvariableto", VALUE=[2, k + "touch"])["fields"]["VARIABLE"] = [k, k]
    b[k + "touch"] = {
        "opcode": "sensing_touchingobject",
        "inputs": {"TOUCHINGOBJECTMENU": [1, k + "menu"]},
        "fields": {},
        "parent": k,
        "next": None,
        "topLevel": False,
        "shadow": False,
    }
    b[k + "menu"] = {
        "opcode": "sensing_touchingobjectmenu",
        "inputs": {},
        "fields": {"TOUCHINGOBJECTMENU": ["Dot", None]},
        "parent": k + "touch",
        "next": None,
        "topLevel": False,
        "shadow": True,
    }


add("flag", "event_whenflagclicked")
add("hide", "looks_hide")
add("switch", "looks_switchcostumeto", COSTUME=num(2))
add("shrink", "looks_setsizeto", SIZE=num(1))
add("back", "looks_switchcostumeto", COSTUME=num(1))
add("set", "looks_setsizeto", SIZE=var("scale"))
add("move", "motion_gotoxy", X=num(-0.2), Y=num(0))
add("ghost", "looks_seteffectto", VALUE=num(100))["fields"]["EFFECT"] = ["GHOST", None]
add("stamp", "pen_stamp")
add("show", "looks_show")
sense("hit")
add("clone", "control_create_clone_of", CLONE_OPTION=[1, "menu"])
b["menu"] = {
    "opcode": "control_create_clone_of_menu",
    "inputs": {},
    "fields": {"CLONE_OPTION": ["_myself_", None]},
    "parent": "clone",
    "next": None,
    "topLevel": False,
    "shadow": True,
}
add("hide2", "looks_hide")
prev = None
add("hat", "control_start_as_clone")
sense("copyHit")
add("inc", "data_changevariableby", VALUE=num(1))["fields"]["VARIABLE"] = [
    "count",
    "count",
]
add("delete", "control_delete_this_clone")
prev = None
add("space", "event_whenkeypressed")["fields"]["KEY_OPTION"] = ["space", None]
add("double", "data_changevariableby", VALUE=var("scale"))["fields"]["VARIABLE"] = [
    "scale",
    "scale",
]
with zipfile.ZipFile(dest / "project.sb3", "w", 8) as z:
    z.writestr("project.json", json.dumps(p))
    for k, v in assets.items():
        z.writestr(k, v)
print(len(b), "blocks")
