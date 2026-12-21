#include "scratch/assembly.hpp"
#include "scratch/backend.hpp"
#include "scratch/float_lower.hpp"
#include "scratch/frontend.hpp"
#include "scratch/platform.hpp"
#include "scratch/prune.hpp"
#include "scratch/resources.hpp"

#include <charconv>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>

namespace {
using scratch::Error;
using scratch::Json;
using Strings = std::vector<std::string>;
namespace fs = std::filesystem;

constexpr auto help = R"(Usage: scratch-llvm [options] input.ll [more.bc ...] [-o project.sb3] [-- args...]

Output
  -o, --output path           Write an SB3 archive (default out.sb3) or .json
  --store                     Disable SB3 compression
  --dump-ir path.json         Write normalized backend input
  --debug-map path.json       Emit source/IR/block mappings beside the project
  --resources path.json       Link a prepared resource unit (repeatable)
  --turbowarp-settings path   Override stored TurboWarp preferences

Compilation
  --passes pipeline           Run an LLVM optimization pipeline
  --whole-program             Prune exports except required entry points
  --data-layout layout        Supply a missing module layout
  --memory bytes              Program memory, 1024 to 200000 (default 65536)
  --arg value                 Append a UTF-8 program argument (repeatable)
  -- args...                  Pass remaining arguments verbatim

Runtime
  --integer-mode mode         strict (default), fast or ultra
  --float-mode mode           strict (default), fast or ultra
  --float-runtime path        Select integer-only float bitcode
  --runtime-dir dir           Override SCRATCH_RUNTIME_DIR
  -h, --help                  Show this help
  --version                   Print version

Runtime lookup: --float-runtime, --runtime-dir, SCRATCH_RUNTIME_DIR,
then beside the executable and its installed share/scratch-llvm directory.
SoftFloat-LICENSE.txt must accompany the selected runtime.
)";

struct Options {
    Strings inputs, resources;
    std::string output = "out.sb3", dump, debug_map, settings, float_runtime, runtime_dir;
    bool compress = true;
    scratch::FrontendOptions frontend;
    scratch::BackendOptions backend;
};

scratch::NumericMode numeric_mode(const std::string& value) {
    if (value == "strict") return scratch::NumericMode::Strict;
    if (value == "fast") return scratch::NumericMode::Fast;
    if (value == "ultra") return scratch::NumericMode::Ultra;
    throw Error("numeric mode must be strict, fast or ultra");
}

unsigned memory_size(const std::string& text) {
    unsigned size = 0;
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, size);
    if (parsed.ec != std::errc{} || parsed.ptr != end || size < 1024 || size > 200000)
        throw Error("--memory must be an integer between 1024 and 200000");
    return size;
}

std::optional<Options> parse(const Strings& args) {
    Options options;
    options.frontend.entry_points = {"main"};
    options.frontend.asm_validator = scratch::validate_assembly_template;
    for (size_t i = 1; i < args.size(); ++i) {
        const auto& arg = args[i];
        auto value = [&]() -> const std::string& {
            if (++i >= args.size() || (args[i].empty() && arg != "--arg"))
                throw Error("missing value for " + arg);
            return args[i];
        };
        if (arg == "-h" || arg == "--help") {
            std::cout << help;
            return std::nullopt;
        } else if (arg == "--version") {
            std::cout << "scratch-llvm " << SCRATCH_VERSION << '\n';
            return std::nullopt;
        } else if (arg == "--") {
            options.backend.program_args.insert(options.backend.program_args.end(), args.begin() + i + 1, args.end());
            break;
        } else if (arg == "-o" || arg == "--output") options.output = value();
        else if (arg == "--store") options.compress = false;
        else if (arg == "--dump-ir") options.dump = value();
        else if (arg == "--debug-map") options.debug_map = value();
        else if (arg == "--resources") options.resources.push_back(value());
        else if (arg == "--turbowarp-settings") options.settings = value();
        else if (arg == "--passes") options.frontend.passes = value();
        else if (arg == "--whole-program") options.frontend.whole_program = true;
        else if (arg == "--data-layout") options.frontend.default_layout = value();
        else if (arg == "--integer-mode") options.backend.integer_mode = numeric_mode(value());
        else if (arg == "--float-mode") options.backend.float_mode = numeric_mode(value());
        else if (arg == "--float-runtime") options.float_runtime = value();
        else if (arg == "--runtime-dir") options.runtime_dir = value();
        else if (arg == "--memory") options.backend.memory_size = memory_size(value());
        else if (arg == "--arg") options.backend.program_args.push_back(value());
        else if (!arg.empty() && arg.front() == '-') throw Error("unknown option: " + arg);
        else options.inputs.push_back(arg);
    }
    if (options.inputs.empty()) throw Error("no input modules; use --help");
    options.frontend.debug_info = options.backend.debug_info = !options.debug_map.empty();
    return options;
}

void write_json(const std::string& path, const Json& value) {
    if (path.empty()) return;
    std::ofstream out(fs::u8path(path), std::ios::binary);
    if (!out) throw Error("cannot write " + path);
    out << value.dump(2) << '\n';
    out.close();
    if (!out) throw Error("failed writing " + path);
}

void build(const std::string& executable, Options& options) {
    auto settings = Json::object();
    if (!options.settings.empty()) {
        std::ifstream stream(fs::u8path(options.settings));
        if (!stream) throw Error("cannot read TurboWarp settings: " + options.settings);
        settings = Json::parse(stream);
    }

    auto& frontend = options.frontend;
    auto module = scratch::prune_module(scratch::read_modules(options.inputs, frontend));
    const bool native = options.backend.float_mode != scratch::NumericMode::Strict;
    auto roots = scratch::floating_dependencies(module, native);
    std::string license, math_license;
    if (!roots.empty()) {
        const auto runtime = scratch::platform::find_float_runtime(
            scratch::platform::executable_path(executable), options.float_runtime, options.runtime_dir,
            scratch::platform::environment("SCRATCH_RUNTIME_DIR").value_or(""));
        // First discover the SoftFloat calls reachable *inside* the selected
        // math functions. Ordinary floating arithmetic never links libm.
        Strings math_roots;
        for (const auto& root : roots)
            if (root.rfind("__sclr_math_", 0) == 0) math_roots.push_back(root);
        if (!math_roots.empty()) {
            const auto dir = runtime.bitcode.parent_path();
            std::ifstream copyright(dir / "musl-COPYRIGHT.txt", std::ios::binary);
            if (!copyright || !fs::is_regular_file(dir / "scratch-math.bc"))
                throw Error("math intrinsics require scratch-math.bc and musl-COPYRIGHT.txt in " + dir.u8string());
            math_license.assign(std::istreambuf_iterator<char>(copyright), std::istreambuf_iterator<char>());
            frontend.runtime_paths.push_back((dir / "scratch-math.bc").u8string());
            math_roots.push_back("main");
            frontend.entry_points = math_roots;
            module = scratch::prune_module(scratch::read_modules(options.inputs, frontend), math_roots);
            roots = scratch::floating_dependencies(module, native);
        }
        frontend.runtime_paths.push_back(runtime.bitcode.u8string());
        roots.push_back("main");
        frontend.entry_points = roots;
        module = scratch::prune_module(scratch::read_modules(options.inputs, frontend), roots);
        std::ifstream file(runtime.license, std::ios::binary);
        if (!file) throw Error("cannot read SoftFloat license: " + runtime.license.u8string());
        license.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }
    module = scratch::lower_floating(std::move(module), native);
    write_json(options.dump, module);
    auto project = scratch::compile(module, options.backend);
    module.clear();
    project.turbowarp_settings = std::move(settings);
    scratch::link_resources(project, options.resources);
    if (!license.empty()) project.files["licenses/SoftFloat.txt"] = std::move(license);
    if (!math_license.empty()) project.files["licenses/musl-COPYRIGHT.txt"] = std::move(math_license);
    project.save(options.output, options.compress);
    write_json(options.debug_map, project.debug_map);
    std::cout << "Wrote " << options.output << '\n';
}
} // namespace

int main(int argc, char** argv) {
    try {
        const auto args = scratch::platform::arguments(argc, argv);
        if (auto options = parse(args)) build(args.front(), *options);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "scratch-llvm: error: " << e.what() << '\n';
        return 1;
    }
}
