"""Startup binary search with fresh SVG costumes. Run after svg_rearm.py."""

import hashlib
import itertools
import json
import sys
import zipfile

from build import OUT

adaptive = "--adaptive" in sys.argv
dest = OUT / ("svg-adaptive" if adaptive else "svg-search")
dest.mkdir(exist_ok=True)
with zipfile.ZipFile(OUT / "svg-rearm/project.sb3") as z:
    p = json.loads(z.read("project.json"))
    stage, dot, edge = p["targets"]
    assets = {
        c["md5ext"]: z.read(c["md5ext"]) for t in (stage, dot) for c in t["costumes"]
    }
    c = edge["costumes"][0]
    svg = z.read(c["md5ext"])
edge["costumes"] = []
for j in range(11):
    data = svg.replace(b"<rect", f'<rect id="mark{j}"'.encode())
    h = hashlib.md5(data).hexdigest()
    assets[h + ".svg"] = data
    edge["costumes"].append(dict(c, assetId=h, md5ext=h + ".svg", name=f"mark{j}"))
stage["variables"] = {k: [k, 0] for k in ["lo", "hi", "pivot", "index", "width", "q"]}
b = edge["blocks"] = {}


def op(code, **inputs):
    i = "s" + str(len(b))
    b[i] = {
        "opcode": code,
        "inputs": {},
        "fields": {},
        "shadow": False,
        "topLevel": False,
        "parent": None,
        "next": None,
    }
    for k, v in inputs.items():
        if isinstance(v, list):
            arg = v
        elif v in b:
            b[v]["parent"] = i
            arg = [2, v]
        elif v in stage["variables"]:
            arg = [3, [12, v, v], [4, "0"]]
        else:
            arg = [1, [4, str(v)]]
        b[i]["inputs"][k] = arg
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


def add(a, c):
    return op("operator_add", NUM1=a, NUM2=c)


def div(a, c):
    return op("operator_divide", NUM1=a, NUM2=c)


mid = op("operator_mathop", NUM=div(add("lo", "hi"), 2))
b[mid]["fields"]["OPERATOR"] = ["floor", None]
menu = op("sensing_touchingobjectmenu")
b[menu].update(shadow=True, fields={"TOUCHINGOBJECTMENU": ["Dot", None]})
hit = op("sensing_touchingobject", TOUCHINGOBJECTMENU=menu)
b[hit]["inputs"]["TOUCHINGOBJECTMENU"][0] = 1
ghost = op("looks_seteffectto", VALUE=100)
b[ghost]["fields"]["EFFECT"] = ["GHOST", None]


def factor():
    i = op("data_itemoflist", INDEX="index")
    b[i]["fields"]["LIST"] = ["factors", "factors"]
    return i


above = setv("lo", add("pivot", 1))
base = 96000
if adaptive:
    stage["lists"]["factors"] = ["factors", [1] * 11]
    base = op("operator_multiply", NUM1=base, NUM2=factor())
    bump = op(
        "data_replaceitemoflist",
        INDEX="index",
        ITEM=op("operator_multiply", NUM1=2, NUM2=factor()),
    )
    b[bump]["fields"]["LIST"] = ["factors", "factors"]
    chain(above, bump)
loop = chain(
    setv("pivot", mid),
    op("looks_switchcostumeto", COSTUME="index"),
    op("looks_setsizeto", SIZE=div(base, add("pivot", 0.5))),
    op("motion_gotoxy", X=div(-192, add("pivot", 0.5)), Y=0),
    op("pen_stamp"),
    op("looks_show"),
    op(
        "control_if_else",
        CONDITION=hit,
        SUBSTACK=setv("hi", "pivot"),
        SUBSTACK2=above,
    ),
    op("looks_hide"),
    setv("index", add("index", 1)),
)
flag = chain(
    op("event_whenflagclicked"),
    op("looks_hide"),
    ghost,
    setv("lo", 480),
    setv("hi", 2048),
    setv("index", 1),
    op("control_repeat", TIMES=11, SUBSTACK=loop),
    setv("width", "lo"),
    setv("q", div("width", 480)),
)
b[flag].update(topLevel=True, x=40, y=40)
# Run every probe in one compiled warp call. Do not present intermediate costumes.
body = b[flag]["next"]
proto = op("procedures_prototype")
definition = op("procedures_definition", custom_block=proto)
b[definition]["inputs"]["custom_block"][0] = 1
b[definition].update(topLevel=True, x=340, y=40)
call = op("procedures_call")
mutation = {
    "tagName": "mutation",
    "children": [],
    "proccode": "Measure width",
    "argumentids": "[]",
    "warp": "true",
}
b[proto].update(
    shadow=True, mutation=dict(mutation, argumentnames="[]", argumentdefaults="[]")
)
b[call]["mutation"] = mutation
chain(flag, call)
if adaptive:
    stage["variables"]["remaining"] = ["remaining", 10]
    guard = op(
        "control_if_else",
        CONDITION=op("operator_gt", OPERAND1="remaining", OPERAND2=0),
        SUBSTACK=chain(setv("remaining", add("remaining", -1)), body),
        SUBSTACK2=chain(setv("width", -1), setv("q", -1)),
    )
    chain(definition, guard)
else:
    chain(definition, body)
with zipfile.ZipFile(dest / "project.sb3", "w", 8) as z:
    z.writestr("project.json", json.dumps(p))
    for k, v in assets.items():
        z.writestr(k, v)
print(len(b), "blocks")
