"""Compile one clipping policy into Shapes' existing drawing kernels."""

from .blocks import args, branch, expr, put


def outside(left, bottom, right, top):
    return f"{left}<clipL or {bottom}<clipB or {right}>clipR or {top}>clipT"


def points(names, dx, dy):
    return " or ".join(
        outside(f"{n}x-{dx}", f"{n}y-{dy}", f"{n}x+{dx}", f"{n}y+{dy}") for n in names
    )


class Clip:
    def __init__(self, mode, settings):
        if mode not in ("discard", "turbowarp"):
            raise ValueError("shapes.clipping must be discard or turbowarp")
        self.tw = mode == "turbowarp"
        self.width = settings.get("stage_width", 480)
        self.height = settings.get("stage_height", 360)

    def clear(self):
        return put(clipOn=0) + ("xeltallivclipblend_clearClipbox;" if self.tw else "")

    def set_box(self):
        code = args("clipL clipB clipW clipH")
        code += put(clipR="clipL+clipW", clipT="clipB+clipH")
        for name, edge, op in (
            ("clipL", -self.width / 2, "<"),
            ("clipR", self.width / 2, ">"),
            ("clipB", -self.height / 2, "<"),
            ("clipT", self.height / 2, ">"),
        ):
            code += branch(f"{name}{op}{edge}", put(**{name: edge}))
        empty = "not clipR>clipL or not clipT>clipB"
        if not self.tw:
            return code + branch(empty, put(clipOn=2), put(clipOn=1))
        # The extension sorts corners and truncates physical pixel indices.
        # Collapse empty boxes explicitly. A small positive bias on both
        # framebuffer axes avoids losing a pixel to floating-point roundoff.
        code += put(clipOn=1) + branch(empty, put(clipL=0, clipB=0, clipR=0, clipT=0))
        return code + self.apply_box()

    def apply_box(self, left="clipL", bottom="clipB", right="clipR", top="clipT"):
        return (
            f"xeltallivclipblend_setClipbox X1={expr(left + '+0.0001')} Y1={expr(bottom + '-0.0001')} "
            f"X2={expr(right + '+0.0001')} Y2={expr(top + '-0.0001')};"
        )

    def subimage(self, body):
        # The requested destination is itself a clip. Keep the parent in
        # clipL..clipT, including an explicitly empty parent.
        if not self.tw:
            return branch(
                "sx==0 and sy==0 and sw==atlasW and sh==atlasH", self.box(body)
            )
        code = put(left="x", bottom="y", right="x+w", top="y+h")
        for name, edge, limit, op in (
            ("left", "clipL", -self.width / 2, "<"),
            ("bottom", "clipB", -self.height / 2, "<"),
            ("right", "clipR", self.width / 2, ">"),
            ("top", "clipT", self.height / 2, ">"),
        ):
            code += branch(
                "clipOn==1",
                branch(f"{name}{op}{edge}", put(**{name: edge})),
                branch(f"{name}{op}{limit}", put(**{name: limit})),
            )
        draw = self.apply_box("left", "bottom", "right", "top")
        restore = branch("clipOn==1", self.apply_box(), self.clear())
        return code + branch("right>left and top>bottom", draw + body + restore)

    def guard(self, test, body, setup=""):
        if self.tw:
            return body
        return self.check(test, setup) + branch("clipSkip==0", body)

    def check(self, test, setup=""):
        return put(clipSkip=0) + branch(
            "clipOn>0", setup + branch(f"clipOn==2 or {test}", put(clipSkip=1))
        )

    def box(self, body):
        return self.guard(outside("x", "y", "x+w", "y+h"), body)

    def circle(self, body):
        return self.guard(points([""], "radius", "radius"), body)

    def stroke(self, names, body):
        # Scratch shifts pen diameters 1 and 3 by half a stage unit.
        setup = put(clipOffset=0, clipRadius="width/2")
        setup += branch("width==1 or width==3", put(clipOffset=0.5))
        test = " or ".join(
            outside(
                f"{n}x+clipOffset-clipRadius",
                f"{n}y+clipOffset-clipRadius",
                f"{n}x+clipOffset+clipRadius",
                f"{n}y+clipOffset+clipRadius",
            )
            for n in names
        )
        return self.guard(test, body, setup)

    def ellipse(self, body):
        setup = put(cc="cos(degrees)", ss="sin(degrees)")
        setup += put(
            ex="sqrt(rx*rx*cc*cc+ry*ry*ss*ss)", ey="sqrt(rx*rx*ss*ss+ry*ry*cc*cc)"
        )
        return self.guard(points([""], "ex", "ey"), body, setup)

    def image(self, body):
        setup = put(cc="abs(cos(degrees))", ss="abs(sin(degrees))")
        setup += put(ex="(w*cc+h*ss)/2", ey="(w*ss+h*cc)/2")
        return self.guard(points([""], "ex", "ey"), body, setup)

    # Decide once per source primitive, before its mesh is painted in pieces.
    def mesh(self, test):
        if self.tw:
            return ""
        return self.check(test)

    def start_polygon(self):
        return "" if self.tw else put(clipSkip=0)

    def vertex(self):
        if self.tw:
            return ""
        test = outside("x", "y", "x", "y")
        return branch(f"clipOn>0 and (clipOn==2 or {test})", put(clipSkip=1))

    def draw_mesh(self, body):
        return body if self.tw else branch("clipSkip==0", body)
