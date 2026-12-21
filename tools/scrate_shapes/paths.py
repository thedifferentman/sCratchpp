"""Build curved paths in native Scratch loops using the polygon vertex lists."""

from .blocks import (
    append,
    begin_stroke,
    branch,
    expr,
    move,
    pen,
    pen_path,
    put,
    repeat,
    reset,
    until,
)
from .clipping import outside


def curved():
    # Four quarter circles for a box, one elliptical arc otherwise.
    # Angles are in degrees, CCW on stage.
    code = put(cx="x+w/2", cy="y+h/2", rx="w/2", ry="h/2", count=1)
    corners = branch("radius>rx", put(radius="rx")) + branch(
        "radius>ry", put(radius="ry")
    )
    corners += put(rx="radius", ry="radius", count=4, angle=0, sweep=90)
    code += branch("not radius<0", corners)
    code += branch("sector==1", append("xs", "cx") + append("ys", "cy"))
    # Sagitta about 1/4 physical pixel. Keep quadrant endpoints on small radii.
    code += put(major="rx") + branch("ry>rx", put(major="ry"))
    code += put(n="ceiling(abs(sweep)*sqrt(major*zoom)/80)")
    code += branch("n<1", put(n=1))
    code += branch("count==1 and abs(sweep)==360", put(n="4*ceiling(n/4)"))
    code += put(step="sweep/n", corner=0, samples="n+1")
    code += branch("sector==0 and count==1", put(samples="n"))
    code += branch("radius==0", put(samples=1))
    center = put(cx="x+w-rx", cy="y+h-ry")
    center += branch("corner==1 or corner==2", put(cx="x+rx"))
    center += branch("corner>1", put(cy="y+ry"))
    point = append("xs", "cx+rx*cos(t)") + append("ys", "cy+ry*sin(t)")
    arc = branch("count==4", center) + put(t="angle")
    arc += repeat("samples", point + put(t="t+step"))
    return code + repeat("count", arc + put(corner="corner+1", angle="angle+90"))


def stroke(clip):
    code = put(n="len(xs)")
    if not clip.tw:
        # The padding includes the half-unit pen offset for sizes 1 and 3.
        check = put(i=1, r="width/2", shift=0)
        check += branch("width==1 or width==3", put(shift=0.5))
        vertex = put(x="xs[i]+shift", y="ys[i]+shift", i="i+1")
        vertex += branch(outside("x-r", "y-r", "x+r", "y+r"), put(clipSkip=1))
        code += branch("clipOn>0", check + repeat("n", vertex))
    draw = pen_path() + f"pen_setPenColorToColor COLOR={expr('rgb')};" + pen("width")
    draw += move("xs[1]", "ys[1]") + begin_stroke() + put(i=2)
    draw += repeat("n-1", move("xs[i]", "ys[i]") + put(i="i+1"))
    draw += branch("closed==1", move("xs[1]", "ys[1]")) + "pen_penUp;"
    return code + clip.draw_mesh(branch("n>1 and alpha>0", draw))


def fan(clip):
    code = reset("mesh")
    if not clip.tw:
        code += branch(
            "clipOn>0",
            put(i=1)
            + repeat("len(xs)", put(x="xs[i]", y="ys[i]", i="i+1") + clip.vertex()),
        )
    # Start with at most four radii. Bisect each remaining circular
    # segment, rounding to the existing samples so both sides of a
    # shared edge use exactly the same vertices. O(n), no recursion.
    code += put(parts="ceiling(abs(sweep)/90)", first=1)
    code += branch("parts<1", put(parts=1))
    step = put(a="2+round(n*i/parts)", b="2+round(n*(i+1)/parts)", c=1)
    step += branch("first==0", put(c="2+round(n*(2*i+1)/(2*parts))"))
    step += branch(
        "not c==a and not c==b",
        append("mesh", "xs[c]", "ys[c]", "xs[a]", "ys[a]", "xs[b]", "ys[b]"),
    )
    level = put(i=0) + repeat("parts", step + put(i="i+1"))
    level += branch("first==0", put(parts="parts*2"), put(first=0))
    return code + until("not parts<n and first==0", level)
