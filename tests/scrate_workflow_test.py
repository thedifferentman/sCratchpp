"""Exercise scrate through its real CLI with a fresh, offline project and SDK."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

from scrate_cli import SCRATE


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", required=True)
    parser.add_argument("--clang", required=True)
    parser.add_argument("--sdk", required=True)
    args = parser.parse_args()
    env = dict(os.environ, SCRATCH_LLVM=args.compiler, SCRATCH_CLANG=args.clang, SCRATCH_STDLIB_DIR=args.sdk)
    with tempfile.TemporaryDirectory(prefix="scrate workflow ") as temp:
        root = Path(temp)
        project = root / "中文 project"

        def cli(*command, success=True, cwd=root):
            result = subprocess.run([*SCRATE, *command], cwd=cwd, env=env,
                                    capture_output=True, encoding="utf-8", timeout=90)
            assert (result.returncode == 0) == success, (command, result.stdout, result.stderr)
            assert "Traceback" not in result.stderr, result.stderr
            return result.stdout or result.stderr

        empty = root / "MyGame"
        empty.mkdir()
        assert "  cd " not in cli("new", cwd=empty)
        assert 'name = "mygame"' in (empty / "sCrpp.toml").read_text()
        assert (empty / "src/main.cpp").is_file()
        assert "scrate new <directory>" in cli("new", cwd=empty, success=False)
        hidden = root / "hidden"
        hidden.mkdir()
        (hidden / ".keep").write_text("original")
        assert "not empty" in cli("new", cwd=hidden, success=False)
        assert list(hidden.iterdir()) == [hidden / ".keep"]
        assert (hidden / ".keep").read_text() == "original"
        unnamed = root / "中文 空目录"
        unnamed.mkdir()
        result = json.loads(cli("new", "--json", "--example", "terminal", cwd=unnamed))
        assert result["in_place"] and result["name"] == "project"
        assert "#include <iostream>" in (unnamed / "src/main.cpp").read_text()
        explicit = root / "中文 [demo]"
        data = json.loads(cli("new", explicit, "--name", "demo", "--json"))
        assert Path(data["directory"]) == explicit and not data["in_place"]
        assert Path(cli("new", "fresh", "--print-directory").strip()) == root / "fresh"

        cli("new", project, "--name", "spiral")
        cli("new", root / "bad", "--name", "../oops", success=False)
        assert not (root / "bad").exists()
        cli("new", root / "hello", "--example", "console")
        presets = Path(__file__).resolve().parents[1] / "template/.vscode"
        for folder in (project, root / "hello"):
            for name in ("tasks.json", "launch.json", "extensions.json", "c_cpp_properties.json"):
                assert (folder / ".vscode" / name).read_text() == (presets / name).read_text()
        tasks = json.loads((project / ".vscode/tasks.json").read_text())["tasks"]
        default, = [t for t in tasks if t.get("group") == {"kind": "build", "isDefault": True}]
        assert default["command"] == "scrate" and default["args"] == ["build"]
        launches = json.loads((project / ".vscode/launch.json").read_text())["configurations"]
        assert {c["mode"] for c in launches} == {"run", "debug"}
        assert all(c["preLaunchTask"] in {t["label"] for t in tasks} for c in launches)
        assert 'console = "0.3.0"' in (root / "hello/sCrpp.toml").read_text()
        manifest = ["--manifest", project]
        assert json.loads(cli("doctor", *manifest, "--json"))["ok"]
        source = project / "src/main.cpp"
        source.write_text('#include "length.hpp"\n' +
                          source.read_text().replace("length <= 168", "length <= LIMIT"), encoding="utf-8")
        header = project / "src/length.hpp"
        header.write_text("#define LIMIT 168\n")
        cli("new", project, "--name", "spiral", success=False)
        assert "length.hpp" in source.read_text()

        build = ["build", *manifest, "--offline", "--incremental", "-j", "2"]
        assert "Reused 0/2" in cli(*build)
        output = project / "build/project.sb3"
        original = output.read_bytes()
        assert "Reused 2/2" in cli(*build)
        assert original == output.read_bytes()
        info = json.loads(cli("inspect", *manifest, "--json"))
        with zipfile.ZipFile(output) as archive:
            assert archive.testzip() is None
            assert info["projectCrc32"] == f'{archive.getinfo("project.json").CRC:08x}'
            assert info["blocks"] > 0 and info["bytes"] == len(original)
        header.write_text("#define LIMIT 42\n")
        assert "Reused 1/2" in cli(*build)
        updated = output.read_bytes()
        assert original != updated
        (project / "build/ir/main.bc").write_bytes(b"invalid")
        assert "Reused 1/2" in cli(*build)
        assert output.read_bytes() == updated
        cli(*build, "--debug")
        debug = json.loads(cli("inspect", *manifest, "--debug", "--json"))
        mapping = json.loads((project / "build/debug/project.debug.json").read_text(encoding="utf-8"))
        assert debug["projectCrc32"] == mapping["projectCrc32"]
        header.write_text("#error deliberate failure\n")
        cli(*build, success=False)
        assert output.read_bytes() == updated
        cli("inspect", header, success=False)
        cli("build", *manifest, "-j", "0", success=False)
        env["SCRATCH_CLANG"] = str(root / "missing")
        assert not json.loads(cli("doctor", *manifest, "--json", success=False))["ok"]


if __name__ == "__main__":
    main()
