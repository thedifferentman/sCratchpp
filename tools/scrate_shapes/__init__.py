"""Trusted scrate-side generator for the Shapes package (ABI 1)."""

import json
from pathlib import Path

from . import clipping, geometry, paths, polygon
from .blocks import (
    PREFIX,
    append,
    args,
    begin_stroke,
    branch,
    expr,
    ink,
    move,
    pen,
    pen_path,
    probe_fence,
    put,
    repeat,
    reset,
)


class Pack:
    def __init__(self, folder, base):
        self.folder = folder / "resources"
        self.folder.mkdir(parents=True, exist_ok=True)
        self.next = base
        self.rows = ["version=1", "[package]", 'name="__scl_shapes_data"']

    def costume(self, file, center=None, bitmap=False):
        self.rows += ["[[costumes]]", f"file={json.dumps(file)}"]
        if center:
            self.rows.append(f"center={json.dumps(center)}")
        if bitmap:
            self.rows.append("bitmap=true")
        self.next += 1

    def svg(self, name, w, h, body, center=None):
        file = name + ".svg"
        data = (
            f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" '
            f'viewBox="0 0 {w} {h}"><g fill="#ff0000">{body}</g></svg>'
        )
        (self.folder / file).write_text(data, encoding="utf-8")
        self.costume(file, center)

    def table(self, name, values):
        (self.folder / (name + ".txt")).write_text(
            "".join(f"{v}\n" for v in values), encoding="utf-8"
        )
        self.rows += ["[[lists]]", f'file="{name}.txt"', "readonly=true"]


def init(width, height):
    code = 'pen_penUp;looks_hide;looks_cleargraphiceffects;pen_clear;motion_setrotationstyle STYLE="all around";'
    code += "motion_pointindirection DIRECTION=90;" + args("pixels")
    if (width, height) == (480, 360):
        probe = 'looks_switchcostumeto COSTUME="__scl_shapes::stripe";looks_setsizeto SIZE=(operator_divide NUM1=84000 NUM2=1251);'
        # Set 60% on the strip: Scratch would clamp the tiny dot to 100%.
        # Switching costumes retains the requested size.
        probe += (
            move(0, 0)
            + 'pen_stamp;looks_setsizeto SIZE=60;looks_switchcostumeto COSTUME="__scl_shapes::dot";'
        )
        step = move("tree[node]", 0) + put(node="2*node")
        step += (
            "control_if CONDITION=(sensing_touchingcolor COLOR=16711680) SUBSTACK=%{"
            + put(node="node+1")
            + "%};"
        )
        probe += (
            put(node=1) + repeat(11, step) + put(pixels="tree[node]+0") + "pen_clear;"
        )
        code += branch("pixels==0", probe)
    code += put(zoom=f"pixels/{width}") + branch("not zoom>0", put(zoom=1))
    return (
        code
        + probe_fence()
        + put(safeX=f"({width}/2-2)*zoom", safeY=f"({height}/2-2)*zoom")
    )


def mesh(kernel):
    names = ["ax", "ay", "bx", "by", "cx", "cy"]
    load = put(**{name: f"mesh[cursor+{i}]" for i, name in enumerate(names)})
    code = (
        args("batch")
        + put(cursor=1, amount=1)
        + branch("batch==1", put(amount="len(mesh)/6"))
    )
    return code + repeat(
        "amount",
        branch("batch==1", load + put(cursor="cursor+6")) + geometry.triangle(kernel),
    )


def quad(flat):
    if flat:
        code = put(
            dx="bx-ax", dy="by-ay", s="width/(2*sqrt(dx*dx+dy*dy))", u="dy*s", v="-dx*s"
        )
        values = ["ax+u", "ay+v", "bx+u", "by+v", "bx-u", "by-v", "ax-u", "ay-v"]
    else:
        code = ""
        values = ["x", "y", "x+w", "y", "x+w", "y+h", "x", "y+h"]
    return code + reset("mesh") + append("mesh", *values[:6], *values[:2], *values[4:])


def kernels(pack, settings, options, clip):
    width, height = settings.get("stage_width", 480), settings.get("stage_height", 360)
    if type(width) != int or width <= 0 or type(height) != int or height <= 0:
        raise ValueError("Shapes requires positive integer stage dimensions")
    bins = options.get("ellipse_levels", 208)
    levels = options.get("round_rect_levels", 33)
    if (
        bins not in (64, 128, 208)
        or levels not in (33, 81)
        or type(bins) != int
        or type(levels) != int
    ):
        raise ValueError(
            "ellipse_levels must be 64/128/208 and round_rect_levels 33/81"
        )
    code = geometry.assets(pack, bins, levels, clip)
    color = put(alpha="floor(rgb/16777216)%256") + "pen_penUp;"
    pen_color = pen_path() + f"pen_setPenColorToColor COLOR={expr('rgb')};"
    code["SET_CLIP"] = clip.set_box()
    code["CLEAR_CLIP"] = clip.clear()
    code["INIT"] = clip.clear() + init(width, height)
    code["COLOR"] = args("rgb") + color
    code["INK"] = ink()
    code["TRIANGLE"] = (
        args("ax ay bx by cx cy rgb")
        + color
        + clip.mesh(clipping.points("abc", "0", "0"))
    )
    code["OUTLINE"] = pen_color + mesh(geometry.outline())
    code["SLICES"] = (
        branch("not zoom>0", put(zoom=1))
        + put(pad="alpha/(2550-6.8*alpha)/zoom", limit="1.25/zoom")
        + mesh(code["SLICES"])
    )
    box = (
        args("x y w h radius rgb")
        + color
        + put(minor="w")
        + branch("h<w", put(minor="h"))
    )
    code["BOX"] = (
        box
        + branch("radius<0", put(radius=0))
        + branch("2*radius>minor", put(radius="minor/2"))
    )
    code["FRAME"] = pen_color + geometry.frame()
    code["QUAD"] = (
        args("x y w h rgb")
        + color
        + quad(False)
        + clip.mesh(clipping.outside("x", "y", "x+w", "y+h"))
    )
    line = args("ax ay bx by width rgb") + color
    code["FLAT"] = (
        line + quad(True) + clip.mesh(clipping.points("ab", "abs(u)", "abs(v)"))
    )
    code["LINE"] = line + clip.stroke(
        "ab",
        pen_color
        + pen("width")
        + move("ax", "ay")
        + branch("ax==bx and ay==by", "pen_penDown;", begin_stroke() + move("bx", "by"))
        + "pen_penUp;",
    )
    code["CIRCLE"] = (
        args("x y radius rgb")
        + color
        + clip.circle(
            pen_color + pen("2*radius") + move("x", "y") + "pen_penDown;pen_penUp;"
        )
    )
    code["CURVE"] = (
        args("ax ay bx by cx cy dx dy width rgb geometric")
        + color
        + clip.stroke("abcd", pen_color + pen("width") + geometry.curve())
    )
    code["START"] = args("rgb") + color + reset("xs", "ys") + clip.start_polygon()
    code["PATH_ALPHA"] = f'%0 = data_variable VARIABLE="{PREFIX}alpha";'
    code["STROKE"] = args("width closed") + paths.stroke(clip)
    code["CURVED"] = (
        args("x y w h radius sector start span")
        + put(angle="start*0.00005729577951308232", sweep="span*0.00005729577951308232")
        + branch("sector==0", put(angle=0, sweep=360))
        + paths.curved()
    )
    code["FAN"] = paths.fan(clip)
    code["PUSH"] = (
        args("x y")
        + clip.vertex()
        + branch(
            "len(xs)==0 or not x==xs[len(xs)] or not y==ys[len(ys)]",
            append("xs", "x") + append("ys", "y"),
        )
    )
    code["POLYGON"] = (
        polygon.polygon() + f'%0 = data_variable VARIABLE="{PREFIX}simple";'
    )
    code["BAND"] = (
        branch("band<len(levels)", polygon.trapezoids(), reset("mesh"))
        + put(more=0)
        + branch("band<len(levels)", put(more=1))
        + f'%0 = data_variable VARIABLE="{PREFIX}more";'
    )
    for name in ("OUTLINE", "SLICES"):
        code[name] = clip.draw_mesh(code[name])
    for name in ("FRAME", "CAPS"):
        code[name] = clip.box(code[name])
    return code


def validate(obj, allowed, key):
    if not isinstance(obj, dict) or set(obj) - set(allowed):
        raise ValueError(f"[{key}] accepts only {', '.join(allowed)}")
    return obj


def prepare(root, config, folder, base, builder):
    opts = validate(
        config.get("shapes", {}), ("geometry", "font", "images", "clipping"), "shapes"
    )
    geo = validate(
        opts.get("geometry", {}),
        ("ellipse_levels", "round_rect_levels"),
        "shapes.geometry",
    )
    settings = validate_settings(config.get("turbowarp", {}))
    pack = Pack(folder, base)
    clip = clipping.Clip(opts.get("clipping", "discard"), settings)
    code = kernels(pack, settings, geo, clip)
    images = opts.get("images", [])
    if not isinstance(images, list):  # CLI manifest errors are ValueError.
        raise ValueError("Use [[shapes.images]] for each image")  # noqa: TRY004
    if images:
        from .images import generate

        code.update(generate(pack, root, images, builder, clip))
    if "font" in opts:
        from .fonts import generate, measure

        code["TEXT"] = generate(pack, root, opts["font"], clip)
        code["MEASURE"] = measure(opts["font"])
    # Bounds only. Never stamp this SVG or allocate a large bitmap for it.
    pack.svg("travel", 32768, 32768, '<rect width="32768" height="32768"/>')
    header = [
        f"#define SCRPP_SHAPES_STAGE_WIDTH {clip.width}",
        f"#define SCRPP_SHAPES_STAGE_HEIGHT {clip.height}",
        f"#define SCRPP_SHAPES_IMAGE_COUNT {len(images)}",
        f"#define SCRPP_SHAPES_FONT {int('font' in opts)}",
    ]
    write_changed(
        folder / "scrate_shapes_config.hpp", "#pragma once\n" + "\n".join(header) + "\n"
    )
    header = []
    for name, value in code.items():
        header.append(f'#define SH_{name} R"sh({value})sh"')
    write_changed(folder / "scrate_shapes.inc", "\n".join(header) + "\n")
    manifest = folder / "sCrpp.toml"
    write_changed(manifest, "\n".join(pack.rows) + "\n")
    return builder.prepare_resources(manifest, folder / "prepared")


def validate_settings(settings):
    if not isinstance(settings, dict):
        raise ValueError("[turbowarp] must be a table")  # noqa: TRY004
    return settings


def write_changed(path: Path, data):
    if not path.exists() or path.read_text(encoding="utf-8") != data:
        path.write_text(data, encoding="utf-8")
