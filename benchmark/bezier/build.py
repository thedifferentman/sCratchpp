"""Generate four equivalent-tolerance sCr++ cubic curve kernels."""

import importlib.util
import json
import subprocess
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "build/bezier"
spec = importlib.util.spec_from_file_location(
    "rect", ROOT / "benchmark/rect-stamp/build.py"
)
rect = importlib.util.module_from_spec(spec)
spec.loader.exec_module(rect)
expr, put, branch, move, until = rect.expr, rect.put, rect.branch, rect.move, rect.until

# Each row is a screen-space 4x3 gallery of cubic Beziers.
CASES = {
    "arch": [-230, 78, -230, 180, -130, 180, -130, 78],
    "s": [-111, 78, -112, 235, -8, 5, -9, 162],
    "loop": [22, 82, 170, 201, -50, 201, 98, 82],
    "closed": [180, 74, 14, 192, 346, 192, 180, 74],
    "cusp": [-132, 42, -196, -42, -196, 42, -132, -42],
    "backtrack": [-80, 0, 100, 0, -220, 0, -40, 0],
    "straight": [10, -42, 10, -42, 10, -42, 110, 42],
    "flat": [130, -28, 131, -28, 134, -27, 230, 22],
    "near-loop": [-230, -146, -54, -42, -306, -43, -130, -146],
    "ease": [-110, -155, -110, -155, -10, -155, -10, -75],
    "tiny": [46, -125, 60, -80, 62, -161, 82, -113],
    "point": [180, -120] * 4,
}
MODES = ["dc", "fd", "dcgeom", "fdgeom"]
NAMES = [a + j for a in "abcd" for j in "xy"]


# Scratch arithmetic is binary64. All reference inputs are integers, splits dyadic.
def test(fd, geom, eps):
    # u and v are second differences at the start/end of this subcurve.
    code = ""
    if not fd:
        for z in "xy":
            code += put(**{"u" + z: f"a{z}-2*b{z}+c{z}", "v" + z: f"b{z}-2*c{z}+d{z}"})
    limit = (4 * eps / 3) ** 2
    ok = f"(ux*ux+uy*uy<{limit}) and (vx*vx+vy*vy<{limit})"
    if not geom:
        return code, ok
    # 3(B-A)=D-A-2u-v, 3(D-C)=D-A+u+2v. Require both
    # controls to project onto the chord in order. No division by chord length.
    if not fd:
        code += put(ex="dx-ax", ey="dy-ay")
    extra = put(
        length2="ex*ex+ey*ey",
        p="2*ux+vx",
        q="2*uy+vy",
        s="ux+2*vx",
        t="uy+2*vy",
        m="ex*p+ey*q",
        n="ex*s+ey*t",
        l="ex*q-ey*p",
        r="ex*t-ey*s",
    )
    tol = 9 * eps**2
    conditions = ["length2>0", f"l*l<{tol}*length2", f"r*r<{tol}*length2"]
    # Inclusive projection bounds allow stationary endpoints.
    conditions[1:1] = [
        "(m<length2 or m==length2)",
        "(0-n<length2 or 0-n==length2)",
        "(m-n+length2>0 or m-n+length2==0)",
    ]
    valid = conditions.pop()
    for cond in reversed(conditions):
        valid = f"({cond}) and ({valid})"
    code += branch(
        ok, put(flat="1"), extra + branch(valid, put(flat="1"), put(flat="0"))
    )
    return code, "flat==1"


def casteljau(geom, eps):
    # Keep only the three unsent points of each right sibling on a LIFO.
    setup, ok = test(False, geom, eps)
    split = ""
    for z in "xy":
        split += put(
            **{
                "f" + z: f"(a{z}+b{z})/2",
                "g" + z: f"(b{z}+c{z})/2",
                "h" + z: f"(c{z}+d{z})/2",
                "i" + z: f"(f{z}+g{z})/2",
                "j" + z: f"(g{z}+h{z})/2",
            }
        )
    stack = ["dx", "dy", "hx", "hy", "jx", "jy"]
    for var in stack:
        split += 'data_addtolist LIST="stack" ITEM=' + expr(var) + ";"
    split += put(bx="fx", by="fy", cx="ix", cy="iy", dx="(ix+jx)/2", dy="(iy+jy)/2")
    pop = put(ax="dx", ay="dy")
    for var in ["by", "bx", "cy", "cx", "dy", "dx"]:
        pop += f'data_setvariableto VARIABLE="{var}" VALUE=(data_itemoflist LIST="stack" INDEX="last");data_deleteoflist LIST="stack" INDEX="last";'
    accept = (
        move("dx", "dy")
        + 'control_if_else CONDITION=(operator_gt OPERAND1=(data_lengthoflist LIST="stack") OPERAND2=0) SUBSTACK=%{'
        + pop
        + "%} SUBSTACK2=%{"
        + put(done="1")
        + "%};"
    )
    return put(done="0") + until("done==1", setup + branch(ok, accept, split))


def difference(geom, eps):
    # Current chord e, scaled second derivatives u,v. Parameter interval
    # [idx/den,(idx+1)/den]. Coarsen only at a dyadic sibling boundary.
    code = put(idx="0", den="1")
    halve = put(idx="2*idx", den="2*den")
    advance = ""
    double = put(idx="idx/2", den="den/2")
    for z in "xy":
        a, b, c, d, e, u, v = [x + z for x in "abcdeuv"]
        code += put(**{e: f"{d}-{a}", u: f"{a}-2*{b}+{c}", v: f"{b}-2*{c}+{d}"})
        halve += put(**{e: f"{e}/2-0.375*({u}+{v})", v: f"({u}+{v})/8", u: f"{u}/4"})
        advance += put(
            **{a: f"{a}+{e}", e: f"{e}+6*{v}", "tmp": v, v: f"2*{v}-{u}", u: "tmp"}
        )
        double += put(**{e: f"2*{e}+6*{v}", v: f"8*{v}-4*{u}", u: f"4*{u}"})
    setup, ok = test(True, geom, eps)
    advance += move("ax", "ay") + put(idx="idx+1")
    # At the next interval try one doubling. A failed test
    # causes a split before drawing, so no interval is skipped.
    if not geom:
        double = branch(f"ux*ux+uy*uy<{(eps / 3) ** 2}", double)
    advance += (
        "control_if CONDITION=(operator_and OPERAND1=(operator_lt OPERAND1="
        + expr("idx")
        + " OPERAND2="
        + expr("den")
        + ") OPERAND2=(operator_equals OPERAND1=(operator_mod NUM1="
        + expr("idx")
        + " NUM2=2) OPERAND2=0)) SUBSTACK=%{"
        + double
        + "%};"
    )
    return code + until("idx==den", setup + branch(ok, advance, halve))


def build(mode, alpha, batches, eps=0.25):
    name = f"{mode}-{alpha}" + (f"-x{batches}" if batches > 1 else "")
    project = OUT / name
    for folder in ("src", "resources"):
        (project / folder).mkdir(parents=True, exist_ok=True)
    (project / "sCrpp.toml").write_text("""version=1
[package]
name="curves"
version="0.1.0"
[turbowarp]
high_quality_pen=true
remove_limits=true
[[lists]]
file="points.txt"
readonly=true
""")
    (project / "resources/points.txt").write_text(
        "".join(f"{v}\n" for case in CASES.values() for v in case)
    )
    kernel = (
        "pen_penUp;pen_clear;pen_setPenSizeTo SIZE=2;pen_setPenColorToColor COLOR="
        + str((alpha << 24) | 0x2355EE)
        + ";"
    )
    if mode.startswith("dc"):
        kernel += 'data_deletealloflist LIST="stack";'
    kernel += f"control_repeat TIMES={batches} SUBSTACK=%{{" + put(pos="0")
    kernel += 'control_repeat TIMES=(operator_divide NUM1=(data_lengthoflist LIST="curves::points") NUM2=8) SUBSTACK=%{'
    for var in NAMES:
        kernel += 'data_changevariableby VARIABLE="pos" VALUE=1;'
        kernel += f'data_setvariableto VARIABLE="{var}" VALUE=(operator_add NUM1=0 NUM2=(data_itemoflist LIST="curves::points" INDEX=(data_variable VARIABLE="pos")));'
    kernel += move("ax", "ay")
    if alpha != 255:
        kernel += (
            'pen_setPenColorParamTo COLOR_PARAM="transparency" VALUE=100;pen_penDown;'
            + f'pen_setPenColorParamTo COLOR_PARAM="transparency" VALUE={100 - alpha * 100 / 255};'
        )
    else:
        kernel += "pen_penDown;"
    if mode != "base":
        method = difference if mode.startswith("fd") else casteljau
        kernel += method(mode.endswith("geom"), eps)
    else:
        kernel += move("dx", "dy")
    kernel += "pen_penUp;%};%};"
    (project / "src/main.cpp").write_text(
        'int main(){asm volatile(R"asm(' + kernel + ')asm" ::: "memory");}\n'
    )
    subprocess.run(["scrate", "build"], cwd=project, check=True)
    sb = project / "build/project.sb3"
    with zipfile.ZipFile(sb) as archive:
        data = json.loads(archive.read("project.json"))
    print(
        name,
        sum(len(t["blocks"]) for t in data["targets"]),
        sb.stat().st_size,
        flush=True,
    )


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "cases.json").write_text(json.dumps(CASES))
    build("base", 255, 1)
    for mode in MODES:
        build(mode, 255, 1)
        build(mode, 255, 8)
        build(mode, 128, 1)
