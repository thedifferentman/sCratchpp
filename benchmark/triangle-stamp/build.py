"""Build matched sCr++ Triangle and SVG stamp experiments. Run from repo root."""

import ast
import json
import math
import subprocess
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "build" / "stamp"
CASES = [
    [-220, 12, -151, 164, 59, 19],
    [81, 22, 219, 22, 81, 160],
    [-214, -138, -67, -74, 211, -125],
    [23, -53, 58, -12, 76, -56],
    [127, -55, 138, -38, 149, -55],
    [175, -36, 183, -44, 175, -52],
]
LEVELS = 10
# Translate scalar geometry directly into native Scratch reporters.
OPS = {
    ast.Add: "add",
    ast.Sub: "subtract",
    ast.Mult: "multiply",
    ast.Div: "divide",
    ast.Gt: "gt",
    ast.Lt: "lt",
    ast.Eq: "equals",
    ast.And: "and",
    ast.Or: "or",
}


def expr(node):
    if isinstance(node, str):
        return expr(ast.parse(node, mode="eval").body)
    if isinstance(node, ast.Name):
        return f'(data_variable VARIABLE="{node.id}")'
    if isinstance(node, ast.Constant):
        return str(node.value)
    if isinstance(node, ast.Call):
        return f'(operator_mathop OPERATOR="{node.func.id}" NUM={expr(node.args[0])})'
    if isinstance(node, ast.Compare):
        op, left, right = node.ops[0], node.left, node.comparators[0]
    elif isinstance(node, ast.BoolOp):
        op, (left, right) = node.op, node.values
    else:
        op, left, right = node.op, node.left, node.right
    key = "NUM" if isinstance(node, ast.BinOp) else "OPERAND"
    return f"(operator_{OPS[type(op)]} {key}1={expr(left)} {key}2={expr(right)})"


def put(**values):
    return "".join(
        f'data_setvariableto VARIABLE="{k}" VALUE={expr(v)};' for k, v in values.items()
    )


def branch(test, yes, no=""):
    kind = "if_else" if no else "if"
    other = " SUBSTACK2=%{" + no + "%}" if no else ""
    return f"control_{kind} CONDITION={expr(test)} SUBSTACK=%{{{yes}%}}{other};"


def swap(a, b):
    return "".join(put(**{"tmp": a + d, a + d: b + d, b + d: "tmp"}) for d in "xy")


def distance(a, b):
    return "+".join(f"({a}{d}-{b}{d})*({a}{d}-{b}{d})" for d in "xy")


def kernel(adaptive, stamp=None):
    code = "".join(
        f'data_setvariableto VARIABLE="{v}" VALUE=%{i};'
        for i, v in enumerate(["ax", "ay", "bx", "by", "cx", "cy"])
    )
    # Select the longest edge AB, project C onto AB at H.
    code += put(ab=distance("a", "b"), ac=distance("a", "c"), bc=distance("b", "c"))
    code += branch("ac>ab", swap("b", "c") + put(ab="ac"))
    code += branch("bc>ab", swap("a", "c") + put(ab="bc"))
    code += put(dx="bx-ax", dy="by-ay")
    # If AC was swapped, old BC is still BC.
    code += (
        "control_if CONDITION=" + expr("abs(dx*(cy-ay)-dy*(cx-ax))>0") + " SUBSTACK=%{"
    )
    code += put(t="((cx-ax)*dx+(cy-ay)*dy)/ab", hx="ax+t*dx", hy="ay+t*dy")
    code += "control_repeat TIMES=2 SUBSTACK=%{"
    code += put(ox="hx", oy="hy", px="cx", py="cy", qx="ax", qy="ay", i="1")
    # O is the current apex. Cut OD = OP on OQ. The SVG apex is its pivot.
    code += "control_repeat_until CONDITION=" + expr(f"i>{LEVELS}") + " SUBSTACK=%{"
    code += put(u=distance("o", "p"), v=distance("o", "q"))
    code += branch("u>v", swap("p", "q") + put(tmp="u", u="v", v="tmp"))
    body = put(
        r="sqrt(u/v)",
        ex="ox+r*(qx-ox)",
        ey="oy+r*(qy-oy)",
        mx="px+ex-2*ox",
        my="py+ey-2*oy",
        angle="atan(my/mx)",
    )
    body += branch("mx<0", put(angle="angle+180"))
    body += "looks_switchcostumeto COSTUME=" + expr("i+1") + ";"
    if stamp is None:
        body += "looks_setsizeto SIZE=" + expr("sqrt(u)*100/128") + ";"
        body += "motion_pointindirection DIRECTION=" + expr("0-angle") + ";"
        body += "motion_gotoxy X=" + expr("ox") + " Y=" + expr("oy") + ";pen_stamp;"
    else:
        body += stamp
    body += put(ox="ex", oy="ey", i="i+1")
    test = "u>0.00000001"
    if adaptive:
        # Stop when the entire missing sliver lies within 0.25 stage units of PQ.
        test = (
            "abs((px-ox)*(qy-oy)-(py-oy)*(qx-ox))>0.25*sqrt(" + distance("p", "q") + ")"
        )
    code += branch(test, body, put(i=str(LEVELS + 1)))
    return code + "%};" + put(ax="bx", ay="by") + "%};%};"


def build(mode, alpha, batches=1):
    project = OUT / (f"{mode}-{alpha}" + (f"-x{batches}" if batches > 1 else ""))
    for sub in ["src", "resources"]:
        (project / sub).mkdir(parents=True, exist_ok=True)
    manifest = """version=1
[package]
name="stampstudy"
version="0.1.0"
[turbowarp]
high_quality_pen=true
remove_limits=true
"""
    src = "#include <scratch.hpp>\n"
    if mode != "pen":
        for k in range(1, LEVELS + 1):
            angle = math.pi / 2 ** (k + 1)
            x, y = 128 * math.cos(angle), 128 * math.sin(angle)
            h = math.ceil(y) + 4
            svg = (
                f'<svg xmlns="http://www.w3.org/2000/svg" width="260" height="{h}" viewBox="0 0 260 {h}">'
                f'<path fill="#2355ee" d="M130 2 L{130 - x} {2 + y} H{130 + x} Z"/></svg>'
            )
            (project / "resources" / f"t{k}.svg").write_text(svg)
            manifest += f'[[costumes]]\nfile="t{k}.svg"\ncenter=[130,2]\n'
        src += "__attribute__((noinline)) void draw(int a,int b,int c,int d,int e,int f){\n"
        src += (
            "asm volatile("
            + json.dumps(kernel(mode == "adaptive"))
            + ' : : "r"(a),"r"(b),"r"(c),"r"(d),"r"(e),"r"(f) : "memory");}\n'
        )
    else:
        manifest += '[dependencies]\ntriangle={path="../../../include/triangle",version="0.1.1"}\n'
        src += "#include <triangle/triangle.hpp>\n"
    src += "int main(){scratch::pen_up();scratch::clear();\n"
    if mode != "pen":
        src += (
            "asm volatile("
            + json.dumps(
                f'looks_seteffectto EFFECT="GHOST" VALUE={100 - alpha * 100 / 255};'
            )
            + ' ::: "memory");\n'
        )
    # Keep a single loop for timing, default 1 batch for standalone viewing.
    src += f'int batches;asm volatile("operator_add NUM1={batches} NUM2=0" : "=r"(batches));\n'
    src += "for(int j=0;j<batches;++j){\n"
    for case in CASES:
        args = ",".join(map(str, case))
        src += (
            f"draw({args});\n"
            if mode != "pen"
            else f"scratch::triangle::draw({args},0x{alpha:02x}2355eeu);\n"
        )
    src += "}}\n"
    (project / "sCrpp.toml").write_text(manifest)
    (project / "src/main.cpp").write_text(src)
    subprocess.run(["scrate", "build"], cwd=project, check=True)
    sb = project / "build/project.sb3"
    data = json.loads(zipfile.ZipFile(sb).read("project.json"))
    print(
        project.name,
        sum(len(t["blocks"]) for t in data["targets"]),
        sb.stat().st_size,
        flush=True,
    )


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "cases.json").write_text(json.dumps(CASES))
    for mode in ("stamp", "pen", "adaptive"):
        for alpha in (64, 128, 192, 255):
            build(mode, alpha)
            if alpha in (128, 255):
                build(mode, alpha, 16)
