# scrate 0.2

scrate 统一负责包管理、构建、运行和源码调试。默认仓库是
`https://scrate.shapy.cn`，采用静态文件索引。客户端只下载文件；`pack` 只生成本地文件，没有上传命令。

需要 Python 3.11+，运行时不依赖第三方 Python 包。在仓库根目录安装或更新命令，并将 Python 的脚本目录加入 PATH。

```sh
python -m pip install .
scrate --help
```

## 创建项目与检查环境

```sh
scrate new spiral
cd spiral  # 已启用自动切换目录时跳过这一步
scrate doctor
scrate build --offline
scrate inspect
scrate run --local --no-build
```

在空目录运行 `scrate new` 即可原地初始化。目录中已有文件或子目录时（包括隐藏项），命令会提示使用 `scrate new <目录名>`，不会覆盖已有内容。包名默认取小写目录名。原地创建时如果目录名不适合作包名，默认用 `project`，也可通过 `scrate new --name spiral` 指定。

`scrate new spiral` 创建新目录。带空格或中文的目录可以使用 `scrate new "我的作品" --name spiral`。启用下方的终端集成后，只有创建成功才会进入新目录。直接运行可执行文件时仍会显示手动切换目录的命令。

### 自动进入新目录

外部进程无法改变父终端的目录。可以把 `scrate shell-init powershell` 输出的函数保存到 PowerShell 的 `$PROFILE.CurrentUserAllHosts`，然后新开终端。在当前会话中也可以直接加载：

```powershell
scrate shell-init powershell | Out-String | Invoke-Expression
```

Bash 或 Zsh 用户分别在 `~/.bashrc` 或 `~/.zshrc` 中添加 `eval "$(scrate shell-init bash)"` 或 `eval "$(scrate shell-init zsh)"`。集成函数调用 PATH 中的 pip 入口。脚本可用 `scrate new spiral --json` 读取项目元数据，或用 `--print-directory` 只获取路径。这两种输出模式都不会切换目录。

### 示例项目
默认示例用基础 SDK 中的 `scratch.hpp`。`--example terminal` 和 `--example console` 都读取两个整数，前者用命令行或 VS Code 终端，后者在舞台上输入。见[标准流](IOSTREAM.md)。
所有示例都包含与 [template](../template/README.md) 一致的 VS Code 配置。打开工程根目录后，按 `Ctrl+Shift+B` 构建。

`doctor` 按实际构建配置检查编译器、Clang 和 SDK，必需项失败时返回非零。
Node 和播放器仅影响运行。它会调用项目配置的工具查询版本，请仅对可信项目执行。
`inspect [文件.sb3]` 离线统计积木、变量、列表、造型、文件大小及项目 CRC32。
省略文件时读取当前项目的 Release 产物，可用 `--debug` 选择调试版。两个命令均支持 `--json`。

## 构建、运行与调试

在项目目录执行：

```sh
scrate build                         # Release 构建
scrate build --incremental -j 4      # 并行编译，复用内容未变的 bitcode
scrate build --debug                 # Debug 构建与源码映射
scrate run                           # 构建后在 TurboWarp 中运行
scrate debug                         # Debug 构建后启动真实 LLDB 终端调试
scrate build --offline --locked
```

`build` 默认并行度为 CPU 数与 4 的较小值，`-j 1` 可改为串行，`-v` 打印完整命令。
可选的 `--incremental` 每次都让 Clang 预处理源码，结合编译参数、工具文件信息及 bitcode
内容校验决定能否复用已有文件。资源和最终链接始终重新生成。第一次构建有额外的预处理成本。
去掉该选项会重新编译全部单元。构建在临时目录完成打包，编译或链接失败后保留上次成功的
SB3。此时 `--no-build` 会运行旧版本。

`run --local` 通过本机随机端口打开随附的离线播放器，支持重跑、停止和全屏。
加 `--no-open` 仅打印本地地址。关闭页面或按 Ctrl+C 结束。它需要 Node.js 20+，不需要 LLDB。
`--local` 与桌面播放器选择和 DAP 模式互斥。播放器本身不访问公网，首次获取依赖可能仍需网络。

模板直接使用已安装的 `scrate`，不再附带 `scrate.py` 或 `build.py`。请先安装命令并加入 PATH。
从仓库根目录调用 `scrate build --manifest template/sCrpp.toml`。

`run` 和 `debug` 默认先构建，可用 `--no-build` 使用现有产物。
`run --debug` 运行 Debug 产物，仍不启动 LLDB；需要调试时使用 `debug` 子命令。
`--no-open` 输出本地连接地址，供手动打开浏览器；普通运行可用 `--turbowarp` 指定桌面版。
工具路径放在 `toolchain.local.json` 的 `clang`、`scratch_llvm`、`node`、`turbowarp`、
`debugger`、`lldb_dap`、`lldb_python` 中。`debugger` 可指向调试器目录或 `scratch-debug.cjs`。
运行需要 Node 和现有调试器运行文件；调试还需要可用的 LLDB。启动不会自动下载安装它们。

终端调试支持 `break file:line`、`delete file:line`、`clear`、`continue`、`pause`、
`next`、`step`、`finish`、`bt`、`locals`、`print expression`、`quit`。
表达式仅用于只读查看，不支持调用被调试程序函数或执行宿主 LLDB 命令。
连接过程中也可以输入 `quit`，退出、EOF 和 Ctrl+C 会清理 LLDB 及本地桥接。
`--command` 可重复传入命令，用于自动化调试；执行完这些命令后退出会话。

VS Code 的 F5 仍使用 Scratch LLVM Debugger 扩展；模板预任务调用 scrate 构建，
扩展直接调用已安装的 scrate，通过 `scrate debug --dap --no-build` 启动协议后端。
`run --dap --no-build` 对应不启用 LLDB 的运行模式。DAP 的 stdout 只承载协议帧。

项目可选构建配置：

```toml
[build]
source_dir = "src"
include_dirs = ["include"]
output_dir = "build"
cpp_standard = "c++17"
exceptions = false
integer_mode = "strict"
float_mode = "strict"
```

从 scrate 0.2.3 起，配合支持数值模式的新编译器，整数和浮点分别支持 `strict`、`fast`、`ultra`，省略时均为 `strict`。先试用 `float_mode = "fast"` 可以保留原有整数语义。需要位级复现、精确舍入或在外部直接查看字节时请保留严格模式。数值表示由最终链接阶段统一选择，适用于整个项目。修改清单后用 `scrate build` 更新锁文件。详见[数值运行时](SLOT_RUNTIME.md#数值运行时)。

需要 `try`、`catch` 或标准库异常时，在项目的 `sCrpp.toml` 中将 `[build]` 下的 `exceptions` 设为 `true`。默认关闭以节省积木。scrate 为项目和源码依赖统一选择编译参数和对应的 SDK 运行库，Debug 和 Release 均生效。修改清单后首次构建请用 `scrate build` 更新锁文件。预编译依赖需要自行保证异常 ABI 一致。完整 RTTI、复杂继承匹配和跨语言异常互操作见[支持范围](../runtime/stdlib/README.md#异常处理)。

默认构建 `src/**/*.cpp`。Release 使用 Clang `-Oz -fno-slp-vectorize` 编译项目源码、生成的源码及源码依赖，预编译 bitcode 保持原样。最终链接运行 `default<Oz>,mergefunc`，并保留 `--whole-program` 的前后裁剪。Debug 使用 `-O0 -g`，不传 `--passes`，产物放在输出目录的 `debug/` 下。

升级时需要同时更新 scratch-llvm 和已安装的 scrate：重新构建并安装编译器；再运行 `python -m pip install .`。不需要修改每个模板的 tasks/launch。
支持 C++17/20/23，输出目录必须位于项目内，不能通过链接逃逸；不执行包或项目的自定义构建脚本。

### Shapes 裁剪

使用 scrate 0.2.5 和配套的 scratch-llvm，安装 Shapes 0.1.3，或通过 Nuklear 0.1.2 间接引入。裁剪策略在编译时选定。修改项目的 `sCrpp.toml` 后运行 `scrate build`。

```toml
[shapes]
clipping = "discard" # 或 "turbowarp"
```

默认的 `discard` 仅在图元完整落入裁剪框时绘制，无自定义扩展依赖。`turbowarp` 使用 Clipping & Blending 对画笔和图章做矩形裁剪，SB3 会声明扩展来源。新版内置播放器使用本地副本，外部播放器需允许该非沙盒扩展。

Nuklear 会自动转发裁剪命令。直接使用 Shapes 时调用 `scratch::shapes::set_clip(x, y, w, h)` 设置左下角与宽高，调用 `clear_clip()` 解除。参见 [Shapes 的范围判定与示例](../include/shapes/README.md#裁剪)。

### Shapes 在原版 Scratch 上的定位

从 scrate 0.2.2 起，使用 Shapes 或通过 Nuklear 间接使用 Shapes 的项目可以关闭 TurboWarp 的“角色可穿过边缘”。更新本机 scrate 并重新构建 SB3 即可。原有 C++ 接口、字体模式和包版本都可以沿用。

```toml
[turbowarp]
offscreen_sprites = false
```

`scratch::shapes::init()` 在画笔校准后尝试把 1×1 的小点缩到 50%。若被限制在 100%，后续移动就借用一个大正方形的边界，缩放时按目标大小选择造型，再切回实际图案。该过程只增加一个 SVG，图章不会印出这个辅助造型。画笔路径只在起笔前准备一次，连续文字在安全范围内仍会复用当前字页。运行中切换边缘限制后，再调用一次 `init()` 并重画。

兼容范围以原版 480×360 舞台为准。仅 Shapes 绘制内部使用该方法。手写的移动和缩放积木仍服从运行器的设置。画笔本身的粗细限制、高清画笔开关和列表容量各自独立。参见[越界回归测试](../benchmark/shapes/README.md#角色移动和缩放限制)。

## 项目依赖

```toml
version = 1

[package]
name = "my-app"
version = "0.1.0"

[dependencies]
console = "0.3.0"
```

```sh
scrate install
scrate build
```

模板构建会自动解析包依赖，接入头文件、源码或 bitcode，以及图片、列表、事件等资源。
Console 通过自己的清单依赖 Events、PTE 和 Triangle，应用只需声明 Console。
基础 SDK 继续自动提供 C++ 标准库和底层运行时；可选包通过清单接入。

第一版只接受精确的 `x.y.z` 版本，不解析 `^`、`~`、区间或 `latest`。
一个依赖图内，同一个包只允许一个版本和来源；冲突及依赖循环会报告错误。

本地开发使用路径依赖：

```toml
[dependencies]
console = { path = "../include/console", version = "0.3.0" }
```

路径相对于声明它的清单。默认模板使用注册表版本。改用路径依赖后，重新生成锁文件即可从本地源码构建。
`version` 对本地依赖可省略；准备打包发布时必须填写，并与本地包的版本一致。

## 锁文件与离线构建

`scrate install` 生成 `scrate.lock`，记录解析后的依赖图、来源、确切版本和 SHA-256。
请提交锁文件；包缓存无需提交。本地包也记录内容哈希，修改源码或资源后需要更新锁文件。

```sh
scrate install --offline --locked
scrate build --offline --locked
scrate list
```

`--offline` 禁止网络下载，使用已验证缓存或本地包；缺少所需内容时明确失败。
`--locked` 要求锁文件已存在且无需更改，不会自动接受依赖或本地包内容变化。
已有锁文件固定下载地址与内容哈希，避免同一版本在后续构建中悄悄换包。

可用 `--cache-dir` 指定 scrate 缓存，或设置 `SCRATE_CACHE_DIR`。
模板的 `toolchain.local.json` 也接受 `package_cache`、`registry` 和 `scrate`（客户端脚本路径）。

## 静态仓库

默认地址无需配置。测试或自托管时可指定：

```sh
scrate install --registry http://127.0.0.1:8080
scrate install --registry /path/to/local-registry --offline
```

项目也可配置 `[registry] url = "https://scrate.shapy.cn"`，环境变量为 `SCRATE_REGISTRY`。

静态目录协议：

```text
index/console/0.1.0.json
index/events/0.1.0.json
index/pte/0.1.0.json
packages/console/0.1.0/console-0.1.0.zip
packages/events/0.1.0/events-0.1.0.zip
packages/pte/0.1.0/pte-0.1.0.zip
```

每个索引 JSON 包含 `schemaVersion: 1`、`name`、`version`、`url`、`sha256`。
`url` 相对于仓库根目录，SHA-256 校验整个 ZIP。ZIP 根目录必须有 `sCrpp.toml`。
无需动态服务、账号系统或安装脚本即可提供下载。

```sh
scrate pack --manifest include/events/sCrpp.toml --output-dir build/scrate-registry
scrate pack --manifest include/pte/sCrpp.toml --output-dir build/scrate-registry
scrate pack --manifest include/triangle/sCrpp.toml --output-dir build/scrate-registry
scrate pack --manifest include/console/sCrpp.toml --output-dir build/scrate-registry
```

这些命令生成可供网站托管的目录，**不会上传**。打包具有确定性，拒绝把不同内容写入已经生成的相同包版本。
`pack` 会把带版本的本地依赖转换为精确版本依赖。注册表包不能依赖本机路径，文件也不能逃出包目录。
以后发布新内容应增加版本号；不覆盖旧版本。

## 包清单与预编译代码

```toml
version = 1
[package]
name = "example-lib"
version = "0.1.0"
resource_namespace = "example-lib"

[library]
sources = ["src/library.cpp"]
include_dirs = ["include"]
```

包名与资源命名空间独立。现有包使用 `console/events/pte` 作为包名，保留
`__scl_console/__scl_events/__scl_pte` 作为资源命名空间，所以原生汇编中的列表名称不变。

预编译包使用以下字段，模板优先链接 bitcode，不再编译同一个包的 `sources`：

```toml
[library]
bitcode = ["lib/library.bc"]
include_dirs = ["include"]

[toolchain]
llvm_major = 22
target = "x86_64-unknown-linux-gnu"
scrpp_abi = "2"
```

三项 ABI 必须与消费方 SDK 一致。模板自动提供 SDK 信息；独立安装预编译包时使用
`--llvm-major 22 --target x86_64-unknown-linux-gnu --scrpp-abi 2`。
第一版不在 scrate 中运行编译或安装脚本，源码编译仍由项目构建流程负责。

## 验证

`tests/scrate_workflow_test.py` 检查项目创建、工具链诊断、头文件变更、缓存恢复、调试映射和失败后的产物保留。
`tests/test_scrate.py` 验证解析、锁文件、缓存、版本冲突、ABI 和归档处理；
`tests/scrate_pipeline_test.py` 使用本地 HTTP 仓库打包三个真实库，验证 Release/Debug、
断网后的锁定构建、无依赖项目与本地路径依赖，并在原版 Scratch/TW 中执行。
测试不会访问 `scrate.shapy.cn`。
