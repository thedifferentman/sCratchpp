"""Even-odd polygon fill. All vertex-dependent work becomes Scratch loops."""

from .blocks import append, branch, delete, insert, put, repeat, reset, until


# Keep the input vertices intact for a scan conversion fallback. Indices are
# 1-based in Scratch. The winding is sign(area), including clockwise input.
def vertex(v, i):
    return put(**{v + "x": f"xs[{i}]", v + "y": f"ys[{i}]"})


def sorted_y(value):
    # Insert a distinct event in ascending order.
    walk = until("pos==0 or not levels[pos]>event", put(pos="pos-1"))
    return (
        put(event=value, pos="len(levels)")
        + walk
        + branch("pos==0 or not levels[pos]==event", insert("levels", "pos+1", "event"))
    )


def classify():
    code = reset("levels", "order", "mesh") + put(n="len(xs)", simple=1, i=1, area=0)
    edge = vertex("a", "i") + vertex("b", "i%n+1")
    edge += put(dx="bx-ax", dy="by-ay", area="area+ax*by-ay*bx", j="i+2")
    edge += append("order", "i") + sorted_y("ay")
    # Adjacent edges can also turn back and overlap.
    edge += vertex("c", "(i+1)%n+1")
    edge += branch("dx*(cy-by)==dy*(cx-bx) and dx*(cx-bx)+dy*(cy-by)<0", put(simple=0))
    pair = vertex("c", "j") + vertex("e", "j%n+1")
    pair += put(
        ux="ex-cx", uy="ey-cy", det="dx*uy-dy*ux", cross="(cx-ax)*dy-(cy-ay)*dx"
    )
    meet = put(t="((cx-ax)*uy-(cy-ay)*ux)/det", u="cross/det")
    meet += branch(
        "not t<0 and not t>1 and not u<0 and not u>1",
        put(simple=0) + branch("t>0 and t<1 and u>0 and u<1", sorted_y("ay+t*dy")),
    )
    overlap = (
        "cross==0 and abs(ax+bx-cx-ex)<abs(dx)+abs(ux)+1 "
        "and abs(ay+by-cy-ey)<abs(dy)+abs(uy)+1"
    )
    pair += branch("det==0", branch(overlap, put(simple=0)), meet)
    edge += until("j>n or (i==1 and j==n)", pair + put(j="j+1"))
    return code + repeat("n", edge + put(i="i+1")) + branch("area==0", put(simple=0))


def ears():
    code = put(sign=1, k=1, misses=0, left="n") + branch("area<0", put(sign=-1))
    step = put(ia="order[(k-2)%left+1]", ib="order[k]", ic="order[k%left+1]")
    step += vertex("a", "ia") + vertex("b", "ib") + vertex("c", "ic")
    step += put(turn="sign*((bx-ax)*(cy-ay)-(by-ay)*(cx-ax))", ear=0)
    inside = " and ".join(
        f"not sign*(({v}x-{u}x)*(py-{u}y)-({v}y-{u}y)*(px-{u}x))<0"
        for u, v in ("ab", "bc", "ca")
    )
    check = (
        put(ip="order[j]")
        + branch(
            "not ip==ia and not ip==ib and not ip==ic",
            vertex("p", "ip") + branch(inside, put(ear=0)),
        )
        + put(j="j+1")
    )
    step += branch("turn>0", put(ear=1, j=1) + until("j>left or ear==0", check))
    accept = branch("ear==1", append("mesh", "ax", "ay", "bx", "by", "cx", "cy"))
    accept += delete("order", "k") + put(left="left-1", misses=0, k="(k-2)%left+1")
    step += branch("ear==1 or turn==0", accept, put(k="k%left+1", misses="misses+1"))
    code += until("left<3 or misses==left", step)
    # A degenerate or numerically ambiguous ear must never spin or cause
    # already accepted triangles to be painted a second time.
    return code + branch("left>2", reset("mesh") + put(simple=0))


def polygon():
    clean = branch(
        "len(xs)>1 and xs[1]==xs[len(xs)] and ys[1]==ys[len(ys)]",
        delete("xs", "len(xs)") + delete("ys", "len(ys)"),
    )
    return clean + classify() + branch("simple==1", ears()) + put(band=1)


def trapezoids():
    # No crossings inside a band. Sort the active edges by midpoint x and
    # pair neighbors. Stream one band at a time to bound the mesh scratch list.
    code = reset("mesh", "low", "high", "mid") + put(
        y0="levels[band]", y1="levels[band+1]", ym="(y0+y1)/2", i=1
    )
    edge = vertex("a", "i") + vertex("b", "i%n+1")
    cut = put(
        slope="(bx-ax)/(by-ay)",
        bottom="ax+(y0-ay)*slope",
        top="ax+(y1-ay)*slope",
        x="(bottom+top)/2",
        j="len(mid)",
    )
    cut += until("j==0 or not mid[j]>x", put(j="j-1"))
    for key, v in (("low", "bottom"), ("high", "top"), ("mid", "x")):
        cut += insert(key, "j+1", v)
    edge += branch("(ay<ym and by>ym) or (by<ym and ay>ym)", cut) + put(i="i+1")
    code += repeat("n", edge) + put(i=1)
    pair = append(
        "mesh",
        "low[i]",
        "y0",
        "low[i+1]",
        "y0",
        "high[i+1]",
        "y1",
        "low[i]",
        "y0",
        "high[i+1]",
        "y1",
        "high[i]",
        "y1",
    )
    return code + repeat("floor(len(mid)/2)", pair + put(i="i+2")) + put(band="band+1")
