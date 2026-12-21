"""Join experiments for the geometric adaptive forward-difference kernel."""

import importlib.util
import json
import math
import subprocess
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "build/bezier-joins"
spec = importlib.util.spec_from_file_location(
    "bezier", ROOT / "benchmark/bezier/build.py"
)
curve = importlib.util.module_from_spec(spec)
spec.loader.exec_module(curve)
expr, put, branch, move, until = (
    curve.expr,
    curve.put,
    curve.branch,
    curve.move,
    curve.until,
)
MODES = ["pen", "flat", "trap", "fused", "fast"]


def costumes(folder, mode):
    items = []

    def svg(name, w, h, shape, cx, cy):
        (folder / (name + ".svg")).write_text(
            f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}"><path fill="#2355ee" d="{shape}"/></svg>'
        )
        items.append(f'[[costumes]]\nfile="{name}.svg"\ncenter=[{cx},{cy}]\n')

    for k in range(10):
        h = 512 >> k
        svg(f"r{k}", 512, h, f"M0 0H512V{h}H0Z", 256, h / 2)
    svg("end", 128, 256, "M0 0A128 128 0 0 1 0 256Z", 0, 128)
    svg("dot", 256, 256, "M0 128A128 128 0 0 1 256 128A128 128 0 0 1 0 128Z", 128, 128)
    if mode in ("trap", "fused", "fast"):
        # Slope is tan(turn/2). Pivot at the joint on the sloped side.
        for k in range(-32, 33):
            cut = 64 if abs(k) <= 16 else 128
            if mode == "trap":
                svg(
                    f"join{k + 32}",
                    2 * cut,
                    256,
                    f"M0 0H{cut - 4 * k}L{cut + 4 * k} 256H0Z",
                    cut,
                    128,
                )
            else:
                # One filled polygon instead of two separately blended sloped edges.
                beta = math.atan(k / 32)
                c, s = math.cos(beta), math.sin(beta)
                top = (cut * c - 128 * s, cut * s + 128 * c)
                bottom = (cut * c + 128 * s, cut * s - 128 * c)
                points = [
                    (0, 128 / c),
                    top,
                    bottom,
                    (0, -128 / c),
                    (-bottom[0], bottom[1]),
                    (-top[0], top[1]),
                ]
                path = (
                    "M"
                    + "L".join(f"{192 + x:.6f} {192 - y:.6f}" for x, y in points)
                    + "Z"
                )
                svg(f"join{k + 32}", 384, 384, path, 192, 192)
    return "".join(items)


def stamp(costume, angle, x, y, size="width*100/256"):
    return (
        "looks_switchcostumeto COSTUME="
        + expr(costume)
        + ";looks_setsizeto SIZE="
        + expr(size)
        + ";motion_pointindirection DIRECTION="
        + expr(angle)
        + ";"
        + move(x, y)
        + "pen_stamp;"
    )


def body():
    # Body in local coordinates. The same greedy powers of two as rect-stamp,
    # with a subpixel stop and aspect index clamped for real-valued lengths.
    code = put(w="plen-startcut-endcut", h="width", x="startcut", y="0-width/2")
    step = branch(
        "h>w",
        put(horizontal="0", short="w", limit="h"),
        put(horizontal="1", short="h", limit="w"),
    )
    step += put(longer="short", i="0")
    step += until("2*longer>limit or i==9", put(longer="2*longer", i="i+1"))
    step += branch(
        "horizontal==1", put(sw="longer", sh="short"), put(sw="short", sh="longer")
    )
    step += put(mx="x+sw/2", my="y+sh/2")
    step += stamp(
        "i+2",
        "heading+90*(1-horizontal)",
        "px+mx*tx-my*ty",
        "py+mx*ty+my*tx",
        "longer*100/512",
    )
    step += branch("horizontal==1", put(x="x+sw", w="w-sw"), put(y="y+sh", h="h-sh"))
    return code + until("w<0.03125 or h<0.03125", step)


def binary_body():
    # Quantize length in 1/64 of the stroke width. All stripes span the full stroke.
    code = put(offset="startcut")
    code += (
        'data_setvariableto VARIABLE="units" VALUE=(operator_round NUM='
        + expr("64*(plen-startcut-endcut)/width")
        + ");"
    )
    code += put(bit="64", k="0")
    code += until("2*bit>units", put(bit="bit*2", k="k+1"))
    step = put(span="bit*width/64", mid="offset+span/2")
    step += branch(
        "k<0",
        put(longer="width", angle="heading+90"),
        put(longer="span", angle="heading"),
    )
    step += stamp("2+abs(k)", "angle", "px+mid*tx", "py+mid*ty", "longer*100/512")
    step += put(offset="offset+span", units="units-bit")
    return code + until(
        "units<0.5", branch("units>bit-1", step) + put(bit="bit/2", k="k-1")
    )


def joins(mode):
    # Save just one pending chord. Its outgoing join becomes the next start.
    emit = put(endcut="0", slope="0")
    if mode in ("trap", "fused", "fast"):
        ok = put(tanhalf="(tx*ny-ty*nx)/(1+dot)")
        ok += (
            'data_setvariableto VARIABLE="slope" VALUE=(operator_round NUM='
            + expr("32*tanhalf")
            + ");"
        )
        ok += branch(
            "abs(slope)>0",
            branch("abs(slope)>16", put(endcut="width/2"), put(endcut="width/4")),
        )
        ok += branch("2*endcut>plen or 2*endcut>nextlen", put(endcut="0", slope="0"))
        emit += branch("last==0", branch("dot>0 or dot==0", ok))
        if mode == "trap":
            emit += branch(
                "startcut>0", stamp("46-startslope", "heading+180", "px", "py")
            )
            emit += branch("endcut>0", stamp("46+slope", "heading", "jx", "jy"))
        else:
            emit += branch(
                "endcut>0", stamp("46+slope", "heading-atan(slope/32)", "jx", "jy")
            )
    emit += branch("first==1", stamp("12", "heading+180", "px", "py"))
    emit += branch("last==1", stamp("12", "heading", "jx", "jy"))
    emit += binary_body() if mode == "fast" else body()
    emit += put(first="0", startcut="endcut", startslope="slope")
    # ax,ay are the new sample. jx,jy are the previous sample.
    sample = put(gx="ax-jx", gy="ay-jy", nextlen="sqrt(gx*gx+gy*gy)")
    forward = put(nx="gx/nextlen", ny="gy/nextlen")
    forward += branch("plen>0", put(dot="tx*nx+ty*ny") + emit)
    forward += put(
        px="jx",
        py="jy",
        tx="nx",
        ty="ny",
        plen="nextlen",
        jx="ax",
        jy="ay",
        heading="90-atan(ty/tx)",
    )
    forward += branch("tx<0", put(heading="heading-180"))
    sample += branch("nextlen>0", forward)
    init = put(jx="ax", jy="ay", plen="0", startcut="0", first="1", last="0")
    # Flush the pending segment once the final sample has been accepted.
    base = curve.difference(True, 0.25)
    old = move("ax", "ay")
    assert base.count(old) == 1
    final = put(last="1") + branch("plen>0", emit, stamp("13", "90", "jx", "jy"))
    return init + base.replace(old, sample) + final


def build(mode, width, batches):
    name = f"{mode}-{width}" + (f"-x{batches}" if batches > 1 else "")
    project = OUT / name
    for d in ("resources", "src"):
        (project / d).mkdir(parents=True, exist_ok=True)
    manifest = """version=1
[package]
name="curves"
version="0.1.0"
[turbowarp]
high_quality_pen=true
remove_limits=true
[[lists]]
file="points.txt"
readonly=true
"""
    (project / "resources/points.txt").write_text(
        "".join(f"{v}\n" for case in curve.CASES.values() for v in case)
    )
    kernel = "pen_penUp;pen_clear;" + put(width=str(width))
    if mode == "pen":
        kernel += f"pen_setPenSizeTo SIZE={width};pen_setPenColorToColor COLOR=2315758;"
    else:
        manifest += costumes(project / "resources", mode)
        kernel += 'looks_seteffectto EFFECT="GHOST" VALUE=49.80392156862745;'
    kernel += f"control_repeat TIMES={batches} SUBSTACK=%{{" + put(pos="0")
    kernel += 'control_repeat TIMES=(operator_divide NUM1=(data_lengthoflist LIST="curves::points") NUM2=8) SUBSTACK=%{'
    for var in curve.NAMES:
        kernel += 'data_changevariableby VARIABLE="pos" VALUE=1;'
        kernel += f'data_setvariableto VARIABLE="{var}" VALUE=(operator_add NUM1=0 NUM2=(data_itemoflist LIST="curves::points" INDEX=(data_variable VARIABLE="pos")));'
    if mode == "pen":
        kernel += (
            move("ax", "ay")
            + 'pen_setPenColorParamTo COLOR_PARAM="transparency" VALUE=100;pen_penDown;pen_setPenColorParamTo COLOR_PARAM="transparency" VALUE=49.80392156862745;'
        )
        kernel += curve.difference(True, 0.25) + "pen_penUp;"
    else:
        kernel += joins(mode)
    kernel += "%};%};"
    (project / "sCrpp.toml").write_text(manifest)
    (project / "src/main.cpp").write_text(
        'int main(){asm volatile(R"asm(' + kernel + ')asm" ::: "memory");}\n'
    )
    subprocess.run(["scrate", "build"], cwd=project, check=True)
    sb = project / "build/project.sb3"
    with zipfile.ZipFile(sb) as z:
        data = json.loads(z.read("project.json"))
    print(
        name,
        sum(len(t["blocks"]) for t in data["targets"]),
        sb.stat().st_size,
        flush=True,
    )


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    for mode in MODES:
        for width in (2, 6):
            for count in (1, 8):
                build(mode, width, count)
