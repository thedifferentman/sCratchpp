"""Small expression emitter for Shapes' native Scratch loops.

Inputs here are internal expressions, never user-provided code. Keep subpixel
geometry in Scratch numbers all the way to the pen / sprite transform.
"""

import ast

PREFIX = "__scl_sh_"
OPS = {
    ast.Add: "add",
    ast.Sub: "subtract",
    ast.Mult: "multiply",
    ast.Div: "divide",
    ast.Mod: "mod",
    ast.Gt: "gt",
    ast.Lt: "lt",
    ast.Eq: "equals",
    ast.And: "and",
    ast.Or: "or",
}


def table(name):
    if name == "memory":
        return "__scl_memory"
    if name == "tree":
        return "__scl_shapes::tree"
    if name.startswith("ro_"):
        return "__scl_shapes_data::" + name[3:]
    return PREFIX + name


def expr(node):
    if isinstance(node, (int, float)):
        return str(node)
    if isinstance(node, str):
        return expr(ast.parse(node, mode="eval").body)
    if isinstance(node, ast.Constant):
        return str(node.value)
    if isinstance(node, ast.Name):
        return f'(data_variable VARIABLE="{PREFIX}{node.id}")'
    if isinstance(node, ast.Subscript):
        return (
            f'(data_itemoflist LIST="{table(node.value.id)}" INDEX={expr(node.slice)})'
        )
    if isinstance(node, ast.Call):
        f, a = node.func.id, node.args[0]
        if f == "len":
            return f'(data_lengthoflist LIST="{table(a.id)}")'
        if f == "round":
            return f"(operator_round NUM={expr(a)})"
        if f == "exp":
            f = "e ^"
        return f'(operator_mathop OPERATOR="{f}" NUM={expr(a)})'
    if isinstance(node, ast.UnaryOp):
        if isinstance(node.op, ast.Not):
            return f"(operator_not OPERAND={expr(node.operand)})"
        assert isinstance(node.op, ast.USub)
        return f"(operator_subtract NUM1=0 NUM2={expr(node.operand)})"
    if isinstance(node, ast.BoolOp):
        result = expr(node.values[-1])
        for value in reversed(node.values[:-1]):
            result = f"(operator_{OPS[type(node.op)]} OPERAND1={expr(value)} OPERAND2={result})"
        return result
    if isinstance(node, ast.Compare):
        assert len(node.ops) == 1
        return f"(operator_{OPS[type(node.ops[0])]} OPERAND1={expr(node.left)} OPERAND2={expr(node.comparators[0])})"
    return f"(operator_{OPS[type(node.op)]} NUM1={expr(node.left)} NUM2={expr(node.right)})"


def put(**values):
    return "".join(
        f'data_setvariableto VARIABLE="{PREFIX}{k}" VALUE={expr(v)};'
        for k, v in values.items()
    )


def args(names, start=0):
    return "".join(
        f'data_setvariableto VARIABLE="{PREFIX}{k}" VALUE=%{i};'
        for i, k in enumerate(names.split(), start)
    )


def branch(test, yes, no=""):
    kind = "if_else" if no else "if"
    other = " SUBSTACK2=%{" + no + "%}" if no else ""
    return f"control_{kind} CONDITION={expr(test)} SUBSTACK=%{{{yes}%}}{other};"


def repeat(times, body):
    return f"control_repeat TIMES={expr(times)} SUBSTACK=%{{{body}%}};"


def until(test, body):
    return f"control_repeat_until CONDITION={expr(test)} SUBSTACK=%{{{body}%}};"


def reset(*lists):
    return "".join(f'data_deletealloflist LIST="{table(key)}";' for key in lists)


def append(key, *values):
    return "".join(
        f'data_addtolist LIST="{table(key)}" ITEM={expr(v)};' for v in values
    )


def insert(key, i, v):
    return f'data_insertatlist LIST="{table(key)}" INDEX={expr(i)} ITEM={expr(v)};'


def delete(key, i):
    return f'data_deleteoflist LIST="{table(key)}" INDEX={expr(i)};'


def move(x, y):
    return f"motion_gotoxy X={expr(x)} Y={expr(y)};"


def transform(direction, size):
    return f"motion_pointindirection DIRECTION={expr(direction)};looks_setsizeto SIZE={expr(size)};"


def switch(index):
    return f"looks_switchcostumeto COSTUME={expr(index)};"


DOT = 'looks_switchcostumeto COSTUME="__scl_shapes::dot";'
SQUARE = 'looks_switchcostumeto COSTUME="__scl_shapes_data::strip0";'
WIDE = 'looks_switchcostumeto COSTUME="__scl_shapes_data::travel";'


def probe_fence():
    # Both VMs use the same fencing option for motion and size. A 1x1
    # costume cannot shrink below 100% while fencing is active.
    return (
        DOT
        + "looks_setsizeto SIZE=50;"
        + f'data_setvariableto VARIABLE="{PREFIX}probe" VALUE=(looks_size);'
        + put(free=0)
        + branch("probe==50", put(free=1))
    )


def travel():
    # Switching skins preserves the transform. Set the scale on the dot
    # first, then borrow the wide square's bounds for an entire pen path.
    return DOT + "looks_setsizeto SIZE=1000;" + WIDE


def pen_path():
    return branch("not free==1", travel())


def scale_skin():
    # The 32768, 512 and 1 unit squares have overlapping legal scale
    # intervals on a 480x360 stage. Travel before shrinking the square.
    return branch("pct>100", DOT, branch("not pct<1", SQUARE))


def place(costume, direction, size, x, y):
    # In an unfenced VM we can move and resize on any skin. Share the
    # actual transform and switch to the artwork only once it is ready.
    code = pen_path() + move(x, y) + put(pct=size)
    code += branch("not free==1", scale_skin())
    return code + transform(direction, "pct") + switch(costume)


def effect(key, value):
    return f'looks_seteffectto EFFECT="{key}" VALUE={expr(value)};'


def pen(width):
    return f"pen_setPenSizeTo SIZE={expr(width)};"


def begin_stroke():
    # A pen-down event emits a dot. Suppress that extra alpha at the start.
    param = 'pen_setPenColorParamTo COLOR_PARAM="transparency" VALUE='
    return param + "100;pen_penDown;" + param + expr("100-alpha*100/255") + ";"


def stamp():
    # White undercoat and chromatic foreground. The two opacities compose
    # to the requested alpha on solid texels. Avoid a second stamp on axes.
    white = effect("BRIGHTNESS", 100) + effect("GHOST", "under") + "pen_stamp;"
    white += effect("BRIGHTNESS", "light") + effect("GHOST", "ghost")
    return branch("under<100", white) + "pen_stamp;"


def ink():
    # For a red mask, hue + clamped brightness spans every RGB color on
    # the boundary min=0 or max=255. Lift the remainder with white underneath.
    code = put(
        red="floor(rgb/65536)%256",
        green="floor(rgb/256)%256",
        blue="rgb%256",
        hi="red",
        lo="red",
    )
    for channel in ("green", "blue"):
        code += branch(channel + ">hi", put(hi=channel)) + branch(
            channel + "<lo", put(lo=channel)
        )
    code += put(under=100, ghost="100-alpha*100/255", hue=0)
    # For interior colors subtract the common white, then rescale to 0..255.
    mix = put(
        front="alpha*(255-lo)/255",
        ghost="100-front*100/255",
        under="100-100*(alpha-front)/(255-front)",
    )
    mix += put(
        red="255*(red-lo)/(255-lo)",
        green="255*(green-lo)/(255-lo)",
        blue="255*(blue-lo)/(255-lo)",
        hi="255*(hi-lo)/(255-lo)",
        lo=0,
    )
    code += branch("lo>0 and hi<255", mix)
    chroma = put(light="hi-255") + branch("hi==255", put(light="lo"))
    # Choose the hue before clipping. For positive brightness the middle
    # channel is lowered by lo, for negative it is raised by 255-hi.
    for dominant, second, third, sector in [
        ("red", "green", "blue", 0),
        ("green", "blue", "red", 2),
        ("blue", "red", "green", 4),
    ]:
        mid = branch(
            f"{second}>{third}",
            put(hue=f"{sector}+({second}-light)/255"),
            put(hue=f"{sector}-({third}-light)/255"),
        )
        chroma += branch(f"{dominant}==hi", mid)
    chroma += put(hue="hue*200/6", light="light*100/255")
    code += branch("hi==lo", branch("hi==255", put(light=100), put(light=-100)), chroma)
    code += (
        "looks_cleargraphiceffects;"
        + effect("COLOR", "hue")
        + effect("BRIGHTNESS", "light")
        + effect("GHOST", "ghost")
    )
    return code
