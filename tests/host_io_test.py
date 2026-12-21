"""Build the actual SDK proxy and exercise the player/host protocol on both VMs."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

from scrate_cli import SCRATE

root = Path(__file__).resolve().parents[1]
compiler, clang, sdk, host, node = sys.argv[1:]
env = dict(os.environ, SCRATCH_LLVM=compiler, SCRATCH_CLANG=clang, SCRATCH_STDLIB_DIR=sdk,
           SCRPP_IO_HOST=host)


def run(*args, **extra):
    subprocess.run(args, env={**env, **extra}, check=True, cwd=root, timeout=90)


with tempfile.TemporaryDirectory(prefix="scrate host io ") as tmp:
    project = Path(tmp) / "streams"
    run(*SCRATE, "new", project, "--example", "terminal")
    for rich in (False, True):
        if rich:
            (project / "src/main.cpp").write_bytes((root / "tests/host_streams.cpp").read_bytes())
        for debug in (False, True):
            run(*SCRATE, "build", "--manifest", project, "--offline", "--debug" if debug else "--release")
            sb = project / "build" / ("debug" if debug else "") / "project.sb3"
            with zipfile.ZipFile(sb) as z:
                targets = json.loads(z.read("project.json"))["targets"]
            blocks = [b for t in targets for b in t["blocks"].values()]
            print(sb, len(blocks), "blocks", flush=True)
            assert not any(b["opcode"] in ("sensing_timer", "sensing_resettimer") for b in blocks)
            if not rich and not debug:
                assert len(blocks) < 5500
            for mode in (["debug"] if debug else ["compiled", "scratch"]):
                if rich:
                    args = ["-12 9223372036854775807 ff true 1.25 A test", "\u4e2d\u6587 line", "bad", "XYZabc", "end"]
                    expected = '00042 FF 1.25 true 9223372036854775807\n"\u4e2d\u6587 line"\nok\n'
                else:
                    args, expected = ["17\n25"], "Enter two integers: 42\n"
                run(node, root / "debugger/tests/host_io.cjs", sb, mode, *args,
                    EXPECT_OUT=expected, EXPECT_ERR="error\nlog\n" if rich else "")
