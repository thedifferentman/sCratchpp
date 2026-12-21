"""Exercise the real scrate pack selection, numbering and manifest validation."""

import json
import shutil
import sys
import tempfile
import unittest
from importlib.util import find_spec
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import scrate_build
from scrate_shapes import clipping, fonts
from scrate_shapes.fonts import PRESETS, repertoire


class ShapesTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.build = self.root / "out"
        self.manifest = self.root / "sCrpp.toml"
        shutil.copytree(ROOT / "include/shapes", self.root / "dep")
        (self.root / "resources").mkdir()
        shutil.copyfile(
            ROOT / "template/resources/marker.svg", self.root / "resources/logo.svg"
        )

    def prepare(self, options="", dependency=True):
        config = 'version=1\n[package]\nname="test"\n'
        if dependency:
            config += '[dependencies]\nshapes={path="dep",version="0.1.3"}\n'
        self.manifest.write_text(config + options, encoding="utf8")
        flags, _, src, includes, _, _ = scrate_build.prepare_project_resources(
            self.manifest, {}, self.build, {}, offline=True
        )
        self.assertIn(self.root / "dep/shapes.cpp", src)
        self.assertIn(self.build / "generated/shapes", includes)
        pack = json.loads(Path(flags[-1]).read_text(encoding="utf8"))
        return pack, (self.build / "generated/shapes/scrate_shapes.inc").read_text(
            encoding="utf8"
        )

    def test_defaults(self):
        pack, asm = self.prepare()
        self.assertEqual(len(pack["costumes"]), 28 + 10 + 33 + 209 + 1)
        self.assertEqual(pack["lists"], [])
        self.assertIn("sensing_touchingcolor", asm)
        self.assertIn(
            'looks_setsizeto SIZE=60;looks_switchcostumeto COSTUME="__scl_shapes::dot";',
            asm,
        )
        self.assertNotIn("sensing_timer", asm)
        self.assertIn("control_repeat_until", asm)
        self.assertNotIn("__scl_memory", asm)

    def test_nuklear_registry_enables_shapes_transitively(self):
        self.manifest.write_text(
            'version=1\n[package]\nname="test"\n[dependencies]\nnuklear="0.1.2"\n'
            '[shapes]\nclipping="turbowarp"\n',
            encoding="utf8",
        )
        _, _, sources, includes, _, _ = scrate_build.prepare_project_resources(
            self.manifest,
            {},
            self.build,
            {},
            registry=str(ROOT / "website/dist"),
            cache_dir=self.root / "cache",
            offline=True,
        )
        lock = json.loads((self.root / "scrate.lock").read_text(encoding="utf8"))
        self.assertEqual(
            [(pkg["name"], pkg["version"]) for pkg in lock["packages"]],
            [("shapes", "0.1.3"), ("nuklear", "0.1.2")],
        )
        self.assertEqual([p.name for p in sources], ["shapes.cpp"])
        self.assertIn(self.build / "generated/shapes", includes)
        for header in ("nuklear/nuklear.hpp", "nuklear/nuklear.h", "shapes/shapes.hpp"):
            self.assertTrue(any((p / header).is_file() for p in includes), header)
        code = (self.build / "generated/shapes/scrate_shapes.inc").read_text(
            encoding="utf8"
        )
        self.assertIn("xeltallivclipblend_setClipbox", code)

    def test_old_adapter_does_not_silently_ignore_clipping(self):
        self.manifest.write_text(
            'version=1\n[package]\nname="test"\n[dependencies]\nnuklear="0.1.0"\n'
            '[shapes]\nclipping="discard"\n',
            encoding="utf8",
        )
        with self.assertRaisesRegex(ValueError, "Shapes >= 0.1.2"):
            scrate_build.prepare_project_resources(
                self.manifest,
                {},
                self.build,
                {},
                offline=True,
                registry=str(ROOT / "website/dist"),
                cache_dir=self.root / "cache",
            )

    def test_numbering_and_options(self):
        pack, asm = self.prepare("""
[[costumes]]
file="logo.svg"
[shapes.geometry]
ellipse_levels=64
round_rect_levels=81
[[shapes.images]]
file="logo.svg"
[[shapes.images]]
file="dep/resources/dot.png"
""")
        self.assertEqual(len(pack["costumes"]), 28 + 10 + 81 + 65 + 4 + 1)
        self.assertEqual(pack["costumes"][-5]["name"], "__scl_shapes_data::image0")
        self.assertIn(
            "NUM1=189 NUM2=", asm
        )  # blank, two probes, user costume, 184 geometric masks
        self.assertEqual(
            list(map(float, pack["lists"][0]["items"])), [48, 48, 256, 2, 2, 256]
        )
        self.assertTrue(pack["lists"][0]["readonly"])
        self.assertIn("FISHEYE", asm)

    def test_fencing(self):
        pack, asm = self.prepare('[[shapes.images]]\nfile="logo.svg"')
        wide = pack["costumes"][-1]
        self.assertEqual(wide["name"], "__scl_shapes_data::travel")
        self.assertEqual(
            (wide["rotationCenterX"], wide["rotationCenterY"]), (16384, 16384)
        )
        kernels = {line.split()[1]: line for line in asm.splitlines()}
        self.assertIn("looks_size", kernels["SH_INIT"])
        for key in (
            "LINE",
            "CIRCLE",
            "OUTLINE",
            "FRAME",
            "CURVE",
            "SLICES",
            "CAPS",
            "OVAL",
            "IMAGE",
        ):
            with self.subTest(kernel=key):
                code = kernels["SH_" + key]
                self.assertLess(code.index(wide["name"]), code.index("motion_gotoxy"))
                if "pen_stamp" in code:
                    self.assertLess(
                        code.index("motion_gotoxy"),
                        code.index("__scl_shapes_data::strip0"),
                    )
                    self.assertLess(
                        code.index("__scl_shapes_data::strip0"), code.index("pen_stamp")
                    )

    def test_invalid(self):
        for config in (
            "[shapes]\nclipping='ignore'",
            "[shapes]\nclipping=false",
            "[shapes]\nunknown=5",
            "[shapes.geometry]\nellipse_levels=0",
            "[shapes.geometry]\nround_rect_levels=1",
            "[shapes.font]\npreset='Huge'",
            "[shapes.font]\ncharset='ascii'",
            "[shapes.font]\nmode='fast'",
            "[shapes.font]\nmode=false",
            "[shapes.font]\nmode=[]",
            "[shapes]\nimages=17",
            "[[shapes.images]]\nfile='logo.svg'\nmodulate=true",
        ):
            with self.subTest(option=config), self.assertRaises(ValueError):
                self.prepare(config)
        with self.assertRaisesRegex(ValueError, "dependency"):
            self.prepare("[shapes]", False)

    def test_font_repertoires(self):
        self.assertEqual([len(p) for p in PRESETS.values()], [3, 5, 6, 8])
        gb = set(repertoire("gb2312"))
        bmp = set(repertoire("utf8"))
        self.assertTrue(gb < bmp)
        self.assertIn(ord("形"), gb)
        self.assertIn(ord("한"), bmp - gb)
        self.assertNotIn(0xD800, bmp)
        self.assertNotIn(0x1F600, bmp)

    def test_modes_share_the_same_runtime(self):
        # This test runs on the minimal scrate installation without font assets.
        with patch.object(fonts, "atlas") as atlas:
            for mode in (None, "normal", "compat"):
                options = {} if mode is None else {"mode": mode}
                asm = fonts.generate(
                    None, self.root, options, clipping.Clip("discard", {})
                )
                self.assertEqual(atlas.call_args.args[-1], mode or "normal")
                if mode is None:
                    default = asm
                self.assertEqual(asm, default)
                self.assertIn('OPERATOR="atan"', asm)
                self.assertIn("motion_pointindirection", asm)
                self.assertIn("looks_setsizeto", asm)

    def test_clipping_policies(self):
        _, default = self.prepare()
        _, tw = self.prepare('[shapes]\nclipping="turbowarp"')
        _, discard = self.prepare('[shapes]\nclipping="discard"')
        self.assertEqual(default, discard)
        self.assertNotIn("xeltallivclipblend", discard)
        self.assertIn("__scl_sh_clipSkip", discard)
        self.assertNotIn("__scl_sh_clipSkip", tw)
        self.assertIn("xeltallivclipblend_setClipbox", tw)
        self.assertIn("xeltallivclipblend_clearClipbox", tw)

    def test_image_region_and_paths(self):
        for mode in ("discard", "turbowarp"):
            _, asm = self.prepare(
                f'[shapes]\nclipping="{mode}"\n[[shapes.images]]\nfile="logo.svg"'
            )
            kernels = {line.split()[1]: line for line in asm.splitlines()}
            region = kernels["SH_REGION"]
            self.assertIn("__scl_sh_atlasW", region)
            self.assertEqual(region.count("pen_stamp;"), 1)
            for name in ("SH_CURVED", "SH_STROKE", "SH_FAN"):
                self.assertIn("control_repeat", kernels[name])
            if mode == "discard":
                self.assertNotIn("xeltallivclipblend", region)
                self.assertIn("__scl_sh_clipSkip", kernels["SH_STROKE"])
            else:
                self.assertEqual(region.count("xeltallivclipblend_setClipbox"), 2)
                self.assertIn("xeltallivclipblend_clearClipbox", region)
                self.assertNotIn("__scl_sh_clipSkip", kernels["SH_STROKE"])

    def test_switch_modes_in_same_build(self):
        # Use real masks if the optional toolchain has been provisioned.
        if not (fonts.font_dir() / fonts.PRIMARY).is_file():
            self.skipTest("Shapes default font not installed")
        if not all(find_spec(name) for name in ("numpy", "fontTools", "PIL")):
            self.skipTest("Optional Shapes font dependencies not installed")
        from PIL import Image

        config = '[shapes.font]\ncharset="gb2312"\npreset="minimal"\n'

        def build(mode):
            pack, _ = self.prepare(config + (f'mode="{mode}"' if mode else ""))
            pages = [c for c in pack["costumes"] if c["bitmapResolution"] == 2]
            tables = {t["name"].split("::")[-1]: t["items"] for t in pack["lists"]}
            k = 15 if mode == "compat" else 87
            count = 34 if mode == "compat" else 1
            self.assertEqual(tables["pitches"], [str(k)] * 3)
            self.assertEqual(len(pages), count * 3)
            self.assertEqual(tables["first"], [str(284 + i * count) for i in range(3)])
            for i, side in enumerate((16, 24, 30)):
                page = pages[i * count]
                path = self.build / "generated/shapes/prepared" / page["path"]
                with Image.open(path) as image:
                    self.assertEqual(image.size, (side * k, side * k))
                self.assertEqual(page["rotationCenterX"], (side / 2 - 8192) * k)
                self.assertEqual(page["rotationCenterY"], side * k / 2)
            return [page["assetId"] for page in pages]

        normal = build(None)
        build("compat")
        self.assertEqual(build("normal"), normal)


if __name__ == "__main__":
    unittest.main()
