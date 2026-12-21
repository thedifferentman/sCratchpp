"""Analytic pen fills and alpha-safe costume decomposition."""

import math

from .blocks import (
    args,
    begin_stroke,
    branch,
    move,
    pen,
    place,
    put,
    repeat,
    stamp,
    until,
)


def assets(pack, bins, levels, clip):
    first = pack.next
    for k in range(1, 11):
        t = math.pi / 2 ** (k + 1)
        x, y = 128 * math.cos(t), 128 * math.sin(t)
        if k == 1:
            # Align both legs to texels down to the 1/32 mip.
            w = h = 192
            ox = oy = 32
            path = "M32 32h128l-128 128Z"
        else:
            w, h = 320, 64 * math.ceil((y + 48) / 64)
            ox, oy = 160, 16 * round((y + 24) / 16) - y
            path = f"M{ox} {oy}L{ox - x} {oy + y}H{ox + x}Z"
        pack.svg(f"slice{k}", w, h, f'<path d="{path}"/>', (ox, oy))
    # If the next cut continues on the same ray, the two slices share a
    # complete edge and form a single scalene triangle. Its reflected image
    # cannot be obtained by rotation. Both share the original apex pivot.
    for mirror in (False, True):
        for k in range(1, 10):
            t = math.pi / 2 ** (k + 1)
            ratio = 1 + 2 * math.cos(t)
            a, b = (ratio, 1) if mirror else (1, ratio)
            if k == 1:
                ox = oy = 32
                w, h = 64 * math.ceil(1 + 2 * b), 64 * math.ceil(1 + 2 * a)
                path = f"M32 32h{128 * b}L32 {32 + 128 * a}Z"
            else:
                # Rotate by half the base angle to align the long outer
                # edge on all mips, then undo this when placing the stamp.
                y = 128 * math.sin(1.5 * t)
                left, right = 128 * math.cos(1.5 * t), 128 * ratio * math.cos(0.5 * t)
                if mirror:
                    left, right = right, left
                ox, oy = (416 if mirror else 160), 16 * round((y + 24) / 16) - y
                w, h = 576, 64 * math.ceil((y + 48) / 64)
                path = f"M{ox} {oy}L{ox - left} {oy + y}H{ox + right}Z"
            pack.svg(f"pair{int(mirror)}_{k}", w, h, f'<path d="{path}"/>', (ox, oy))
    strips = pack.next
    for k in range(10):
        h = 512 >> k
        pack.svg(f"strip{k}", 512, h, f'<rect width="512" height="{h}"/>')
    ends = pack.next
    for i in range(levels):
        r = 200 * i / (levels - 1)
        path = (
            f"M200 0H{r}A{r} {r} 0 0 0 0 {r}V{400 - r}A{r} {r} 0 0 0 {r} 400H200Z"
            if i
            else "M0 0H200V400H0Z"
        )
        pack.svg(f"end{i}", 200, 400, f'<path d="{path}"/>')
    ellipses = pack.next
    for i in range(bins + 1):
        c = (2 ** (i / bins) + 2 ** ((i + 1) / bins)) / 2 if i < bins else 2
        rx, ry = 256 / c, 256 - 256 / c
        w, h = 2 * math.ceil(rx + 1), 2 * math.ceil(ry + 1)
        pack.svg(
            f"oval{i}",
            w,
            h,
            f'<ellipse cx="{w // 2}" cy="{h // 2}" rx="{rx}" ry="{ry}"/>',
        )
    return {
        "SLICES": slices(first),
        "CAPS": caps(ends, levels) + stripes(strips),
        "OVAL": args("x y rx ry degrees") + clip.ellipse(ellipse(ellipses, bins)),
    }


def ellipse(base, bins):
    code = put(total="rx+ry", major="rx", heading="90-degrees", slot=bins)
    code += branch("ry>rx", put(major="ry", heading="heading-90"))
    code += branch(
        "not rx==ry", put(slot=f"floor({bins / math.log(2)}*ln(total/major))")
    )
    return code + place(f"{base}+slot", "heading", "total*100/256", "x", "y") + stamp()


def stripes(base):
    # Greedy power-of-two strips, reorienting after every cut.
    step = branch(
        "h>w",
        put(horizontal=0, short="w", limit="h"),
        put(horizontal=1, short="h", limit="w"),
    )
    step += put(longer="short", i=0)
    step += until("2*longer>limit or i==9", put(longer="2*longer", i="i+1"))
    step += branch(
        "horizontal==1", put(sw="longer", sh="short"), put(sw="short", sh="longer")
    )
    step += (
        place(f"{base}+i", "180-90*horizontal", "longer*100/512", "x+sw/2", "y+sh/2")
        + stamp()
    )
    step += branch("horizontal==1", put(x="x+sw", w="w-sw"), put(y="y+sh", h="h-sh"))
    return until("w==0 or h==0", step)


def caps(base, levels):
    # A single horizontal half of a rounded square also serves the three
    # other ends. Integer widths leave an integer-sized middle rectangle.
    code = put(capPage=f"{base}+round({2 * (levels - 1)}*radius/minor)")
    code += branch(
        "w>h",
        put(dx="minor/4", dy="minor/2", heading=90),
        put(dx="minor/2", dy="minor/4", heading=0),
    )
    end = place("capPage", "heading", "minor/4", "x+dx", "y+dy") + stamp()
    code += repeat(2, end + put(dx="w-dx", dy="h-dy", heading="heading+180"))
    code += branch(
        "w>h", put(x="x+minor/2", w="w-minor"), put(y="y+minor/2", h="h-minor")
    )
    return branch("radius>0", code)


def frame():
    def start():
        code = pen("2*r") + put(offset=0) + branch("r==0.5 or r==1.5", put(offset=0.5))
        code += put(
            left="x+r-offset",
            right="x+w-r-offset",
            bottom="y+r-offset",
            top="y+h-r-offset",
        )
        return code + move("left", "bottom") + "pen_penDown;"

    code = put(r="minor/2") + start() + move("right", "top") + "pen_penUp;"
    step = put(r="r/4") + branch("r<radius", put(r="radius"))
    step += (
        start()
        + move("right", "bottom")
        + move("right", "top")
        + move("left", "top")
        + move("left", "bottom")
        + "pen_penUp;"
    )
    return code + until("r==radius or r<0.251", step)


def distance(a, b):
    return "+".join(f"({a}{d}-{b}{d})*({a}{d}-{b}{d})" for d in "xy")


def swap(a, b):
    return "".join(put(**{"tmp": a + d, a + d: b + d, b + d: "tmp"}) for d in "xy")


def outline():
    # The incenter weights are the opposite sides. Cross product avoids
    # cancellation in Heron's formula, especially on thin triangles.
    code = put(
        a=f"sqrt({distance('b', 'c')})",
        b=f"sqrt({distance('a', 'c')})",
        c=f"sqrt({distance('a', 'b')})",
        perimeter="a+b+c",
    )
    code += put(
        ix="(ax*a+bx*b+cx*c)/perimeter",
        iy="(ay*a+by*b+cy*c)/perimeter",
        diameter="2*area2/perimeter",
        scale=1,
    )

    def at(v):
        return move(f"{v}x+(ix-{v}x)*scale", f"{v}y+(iy-{v}y)*scale")

    step = put(scale="scale/2") + pen("diameter*scale") + at("a") + "pen_penDown;"
    step += at("b") + at("c") + at("a") + "pen_penUp;"
    return code + repeat(8, step)


def slices(base):
    # Split the longest edge AB at H. Each right half is peeled into a
    # sequence of isosceles slices with apex angles 90, 135, 157.5, ...
    code = put(ab=distance("a", "b"), ac=distance("a", "c"), bc=distance("b", "c"))
    code += branch("ac>ab", swap("b", "c") + put(ab="ac"))
    code += branch("bc>ab", swap("a", "c") + put(ab="bc"))
    code += put(
        dx="bx-ax",
        dy="by-ay",
        t="((cx-ax)*dx+(cy-ay)*dy)/ab",
        hx="ax+t*dx",
        hy="ay+t*dy",
    )
    half = put(ox="hx", oy="hy", px="cx", py="cy", qx="ax", qy="ay", i=1)
    step = put(u=distance("o", "p"), v=distance("o", "q"))
    step += branch("u>v", swap("p", "q") + put(tmp="u", u="v", v="tmp"))
    cut = put(
        r="sqrt(u/v)",
        ex="ox+r*(qx-ox)",
        ey="oy+r*(qy-oy)",
        mx="px+ex-2*ox",
        my="py+ey-2*oy",
        angle="atan(my/mx)",
    )
    cut += branch("mx<0", put(angle="angle+180"))
    # Bleed about the incenter, bounded in physical pixels. Never feed the
    # enlarged coordinates back into the next cut.
    cut += branch("i==1", put(offset="0.75*pad", angle="angle-45"), put(offset="pad"))
    cut += put(
        length="sqrt(u)",
        bis="sqrt(mx*mx+my*my)",
        cosine=f"sqrt({distance('p', 'e')})/(2*length)",
        shift="offset/cosine",
        ratio="1+2*cosine",
        slot="i",
        skip=1,
        cap="limit",
        factor="1+cosine",
    )
    # E is the first cut on OQ. If EQ >= PE, the next cut F is also
    # on OQ, with OF = OP + PE. PEF and OPE then tile OPF exactly.
    pair = put(
        slot="i+10",
        skip=2,
        cap="limit/ratio",
        ex="ox+ratio*(ex-ox)",
        ey="oy+ratio*(ey-oy)",
    )
    pair += put(tilt=0) + branch("i>1", put(tilt="acos(cosine)/2"))
    pair += branch(
        "(px-ox)*(qy-oy)<(py-oy)*(qx-ox)",
        put(slot="slot+9", angle="angle+tilt"),
        put(angle="angle-tilt"),
    )
    # Inradius = twice area / perimeter. The angle bisector is unchanged.
    pair += put(factor=f"(1+ratio+sqrt({distance('p', 'e')})/length)/(2*ratio)")
    cut += branch("i<10 and not r*ratio>1", pair)
    cut += put(grow="shift*factor*2*length/bis")
    cut += branch("grow>cap", put(shift="shift*cap/grow", grow="cap"))
    cut += place(
        f"{base - 1}+slot",
        "-angle",
        "(length+grow)*100/128",
        "ox-shift*mx/bis",
        "oy-shift*my/bis",
    )
    cut += stamp() + put(ox="ex", oy="ey", i="i+skip")
    test = f"abs((px-ox)*(qy-oy)-(py-oy)*(qx-ox))>0.25*sqrt({distance('p', 'q')})"
    step += branch(test, cut, put(i=11))
    half += until("i>10", step) + put(ax="bx", ay="by")
    return code + repeat(2, half)


def triangle(kernel):
    return put(area2="abs((bx-ax)*(cy-ay)-(by-ay)*(cx-ax))") + branch("area2>0", kernel)


def curve():
    # Forward differences on dyadic intervals. Only merge adjacent siblings.
    code = put(idx=0, den=1)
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
    setup = branch("ux*ux+uy*uy<1/9 and vx*vx+vy*vy<1/9", put(flat=1), put(flat=0))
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
    valid = (
        "length2>0 and not m>length2 and not -n>length2 and not m-n+length2<0 "
        "and l*l<0.5625*length2 and r*r<0.5625*length2"
    )
    setup += branch("flat==0 and geometric==1", extra + branch(valid, put(flat=1)))
    advance += move("ax", "ay") + put(idx="idx+1")
    advance += branch("idx<den and idx%2==0", double)
    return (
        code
        + move("ax", "ay")
        + begin_stroke()
        + until("idx==den", setup + branch("flat==1", advance, halve))
        + "pen_penUp;"
    )
