"""Original image costume plus an off-axis copy for approximate anisotropy."""

import math
import xml.etree.ElementTree as ET

from . import validate
from .blocks import args, branch, effect, place, put


def generate(pack, root, images, builder):
    base = pack.next
    sizes = []
    for i, entry in enumerate(images):
        validate(entry, ("file",), "shapes.images")
        name = entry.get("file")
        if not isinstance(name, str) or not name:
            raise ValueError("shapes.images.file must name an SVG or PNG")
        source = builder._source_path(root / "sCrpp.toml", name)
        # Retain the standard SVG security checks and PNG embedding.
        data, (w, h) = builder._costume(source, None)
        normal = f"image{i}.svg"
        (pack.folder / normal).write_bytes(data)
        pack.costume(normal)
        # Source center is 1856 units below the pivot on a 4096-square skin.
        # Fit its longest dimension to 256, safely inside the unit disk.
        scale = 256 / max(w, h)
        sizes.extend((w, h, w * scale))
        svg = ET.Element(
            f"{{{builder.SVG}}}svg",
            width="4096",
            height="4096",
            viewBox="0 0 4096 4096",
        )
        # Scratch's SVG import can discard transforms on groups containing
        # nested SVGs. Position the source viewport explicitly instead.
        viewport = ET.fromstring(data)
        viewport.attrib.update(
            x=str(2048 - w * scale / 2),
            y=str(3904 - h * scale / 2),
            width=str(w * scale),
            height=str(h * scale),
        )
        svg.append(viewport)
        warped = f"warp{i}.svg"
        (pack.folder / warped).write_bytes(ET.tostring(svg, encoding="utf-8"))
        pack.costume(warped)
    pack.table("images", sizes)
    code = args("id x y w h alpha degrees") + "pen_penUp;looks_cleargraphiceffects;"
    code += effect("GHOST", "100-alpha*100/255")
    code += put(
        j="3*id+1",
        iw="ro_images[j]+0",
        ih="ro_images[j+1]+0",
        a="ro_images[j+2]+0",
        page=f"{base}+2*id",
        f="w*ih/(h*iw)",
    )
    normal = put(imageSize="100*w/iw")
    warped = effect("FISHEYE", "100*(f-1)")
    warped += put(offset="1856*w/a", r=f"exp({math.log(1856 / 2048)}/f)")
    warped += put(
        page="page+1",
        imageSize="100*w*1856/(2048*a*r)",
        x="x-offset*sin(degrees)",
        y="y+offset*cos(degrees)",
    )
    return (
        code
        + branch("abs(f-1)<0.0000001", normal, warped)
        + place("page", "90-degrees", "imageSize", "x", "y")
        + "pen_stamp;looks_cleargraphiceffects;"
    )
