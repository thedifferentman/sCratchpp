"""Project creation, toolchain diagnostics and offline SB3 inspection."""
import json
from pathlib import Path
import re
import subprocess
import zipfile

import scrate_build as build
import scrate_run as runner


PEN = """#include <scratch.hpp>

int main() {
    scratch::clear();
    scratch::pen_up();
    scratch::go_to(0, 0);
    scratch::point_in_direction(90);
    scratch::pen_size(2);
    scratch::pen_down();
    for (int length = 4; length <= 168; length += 2) {
        scratch::move(length);
        scratch::turn_right(91);
    }
    scratch::pen_up();
    return 0;
}
"""

CONSOLE = r'''#include <iostream>

int main() {
    std::cout << "Enter two integers: " << std::flush;
    int a, b;
    if (!(std::cin >> a >> b)) return 1;
    std::cout << a + b << std::endl;
    return 0;
}
'''


def create_project(directory, name, example, *, in_place=False):
    """Initialize the empty working directory or create a fresh project directory."""
    if in_place and any(directory.iterdir()):
        raise ValueError("Current directory is not empty. Specify a new directory: scrate new <directory>")
    manifest = f'version = 1\n\n[package]\nname = "{name}"\nversion = "0.1.0"\n\n[dependencies]\n'
    if example == "console":
        if name in {"console", "events", "pte", "triangle"}:
            raise ValueError("Use --name to avoid a name collision with the console dependencies")
        manifest += 'console = "0.3.0"\n'
    files = {
        "sCrpp.toml": manifest,
        "src/main.cpp": CONSOLE if example in ("console", "terminal") else PEN,
        ".gitignore": "/build/\n/.scrate/\n/toolchain.local.json\n",
        ".gitattributes": "sCrpp.toml -text\n",
    }
    # Wheels ship the same four files as the repository's copyable template.
    tools = Path(__file__).resolve().parent
    presets = tools / "scrate_vscode"
    if not presets.is_dir():
        presets = tools.parent / "template/.vscode"
    for filename in ("tasks.json", "launch.json", "extensions.json", "c_cpp_properties.json"):
        files[f".vscode/{filename}"] = (presets / filename).read_text(encoding="utf-8")
    if not in_place:
        directory.mkdir(parents=True, exist_ok=False)
    (directory / "src").mkdir()
    (directory / ".vscode").mkdir()
    for relative, content in files.items():
        with (directory / relative).open("x", encoding="utf-8", newline="\n") as stream:
            stream.write(content)


def shell_init(shell):
    """Print a function for the calling shell. Only the parent can change its cwd."""
    if shell == "powershell":
        # ASCII JSON avoids the native stdout code-page mismatch in Windows PowerShell.
        return r"""function global:scrate {
    $cli = (Get-Command scrate -CommandType Application -ErrorAction Stop).Source
    if ($args.Count -lt 2 -or $args[0] -cne 'new' -or $args -contains '--json' -or
        $args -contains '--print-directory' -or $args -contains '--help' -or $args -contains '-h') {
        if ($MyInvocation.ExpectingInput) { $input | & $cli @args }
        else { & $cli @args }
        return
    }
    $rest = $args[1..($args.Count-1)]
    $result = & $cli new --json @rest
    if ($LASTEXITCODE -ne 0) { return }
    $project = ConvertFrom-Json -InputObject $result
    if (-not $project.in_place) { Set-Location -LiteralPath $project.directory -ErrorAction Stop }
    "Created $($project.name) in $($project.directory)"
    "  scrate build"
    "  scrate run --local --no-build"
}"""
    return r"""scrate() {
    if [ "$#" -lt 2 ] || [ "$1" != new ]; then
        command scrate "$@"
        return
    fi
    local arg dest
    for arg in "$@"; do
        case "$arg" in
            -h|--help|--json|--print-directory) command scrate "$@"; return ;;
        esac
    done
    shift
    dest=$(command scrate new --print-directory "$@") || return
    dest=${dest%$'\r'}
    if [ ! . -ef "$dest" ]; then builtin cd -- "$dest" || return; fi
    printf 'Created project in %s\n  scrate build\n  scrate run --local --no-build\n' "$dest"
}"""


def doctor(manifest):
    info = build.project_info(manifest)
    root = info["root"]
    checks = []

    def check(name, probe, required=True):
        try:
            result = probe()
            checks.append(dict(name=name, required=required, ok=True, detail=result))
            return result
        except (OSError, ValueError, subprocess.SubprocessError) as error:
            checks.append(dict(name=name, required=required, ok=False, detail=str(error)))
            return None

    def version(value, pattern):
        path = build.tool(value, root)
        output = subprocess.check_output([path, "--version"], cwd=root, timeout=10,
                                         encoding="utf-8", errors="replace", stderr=subprocess.STDOUT)
        match = re.search(pattern, output)
        if not match:
            raise ValueError(f"Unexpected version output from {path}: {output[:100]}")
        return dict(path=path, version=match[1])

    compiler = check("scratch-llvm", lambda: version(info["compiler"], r"scratch-llvm (\S+)"))
    clang = check("clang", lambda: version(info["clang"], r"clang version ([0-9.]+)"))
    if compiler:
        info["compiler"] = compiler["path"]

    def sdk():
        directory, data = build.stdlib_sdk(info["config"], info["compiler"], root)
        if not isinstance(data, dict):
            raise ValueError("Invalid SDK manifest")
        includes = build.sdk_paths(directory, data, "include_dirs", ["include/c++/v1", "include"], directories=True)
        core = build.runtime_bitcode(directory, data, info["exceptions"])
        if not core or not includes:
            raise ValueError(f"Empty SDK: {directory}")
        major = data.get("llvm_major", 22)
        if clang and clang["version"].split(".")[0] != str(major):
            raise ValueError(f"SDK requires Clang {major}, found {clang['version']}. Set SCRATCH_CLANG.")
        return dict(path=str(directory), abi=data.get("scrpp_abi", "1"), target=data.get("target"))

    def node():
        details = version(info["config"].get("node", "node"), r"v([0-9.]+)")
        if int(details["version"].split(".")[0]) < 20:
            raise ValueError("Running a project requires Node.js 20 or newer")
        return details

    def player():
        entry = runner.debugger_entry(info)
        for relative in ("llvmdbg.cjs", "runtime.js", "terminal.cjs", "player/index.html", "player/player.js",
                         "player/vendor/scaffolding-with-music.js"):
            if not (entry.parent / relative).is_file():
                raise ValueError(f"Missing player file: {relative}")
        return str(entry)

    check("SDK", sdk)
    if compiler:
        check("scratch-io", lambda: runner.stream_host(info), False)
    check("node", node, False)
    check("player", player, False)
    return {"ok": all(item["ok"] or not item["required"] for item in checks), "checks": checks}


def inspect_project(path):
    """Read only the project member. Do not extract assets or run project code."""
    with zipfile.ZipFile(path) as archive:
        entries = [entry for entry in archive.infolist() if entry.filename == "project.json"]
        if len(entries) != 1:
            raise ValueError("Expected exactly one project.json in the SB3 archive")
        member = entries[0]
        if member.file_size > 256 * 1024 * 1024:
            raise ValueError("project.json exceeds the 256 MiB inspection limit")
        project = json.loads(archive.read(member))
    if not isinstance(project, dict) or not isinstance(project.get("targets"), list) or not project["targets"]:
        raise ValueError("Missing Scratch targets")
    totals = dict(blocks=0, variables=0, lists=0, costumes=0)
    for target in project["targets"]:
        if not isinstance(target, dict):
            raise ValueError("Invalid Scratch target")
        for key in totals:
            values = target.get(key, [] if key == "costumes" else {})
            if not isinstance(values, list if key == "costumes" else dict):
                raise ValueError(f"Invalid target field: {key}")
            totals[key] += len(values)
    return dict(project=str(path), bytes=path.stat().st_size, jsonBytes=member.file_size,
                projectCrc32=f"{member.CRC:08x}", targets=len(project["targets"]), **totals)


def report(command, args):
    if command == "doctor":
        data = doctor(args.manifest)
        if args.json:
            print(json.dumps(data, ensure_ascii=False, indent=2))
        else:
            for item in data["checks"]:
                state = "OK" if item["ok"] else "ERROR" if item["required"] else "OPTIONAL"
                detail = item["detail"]
                if isinstance(detail, dict):
                    detail = "  ".join(str(v) for v in detail.values())
                print(f"{state:8} {item['name']:14} {detail}")
        return 0 if data["ok"] else 1

    path = args.project or build.project_info(args.manifest, args.debug)["project"]
    data = inspect_project(path)
    if args.json:
        print(json.dumps(data, ensure_ascii=False, indent=2))
    else:
        print(f"{path}  ({data['bytes']:,} bytes)")
        print(f"  {data['blocks']:,} blocks   {data['targets']} targets   {data['costumes']} costumes")
        print(f"  {data['variables']} variables   {data['lists']} lists")
        print(f"  project.json  {data['jsonBytes']:,} bytes   CRC32 {data['projectCrc32']}")
    return 0
