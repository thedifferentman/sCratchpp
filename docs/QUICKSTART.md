# 从源码安装并运行第一个项目

本项目目前面向开发者 Alpha 测试。以下从已经克隆的仓库根目录开始；不需要提交或下载他人的 `build/`。

## 1. 准备宿主工具链

- Windows x64：安装 Python **3.14+**，执行下面的准备脚本。它下载并校验独立 Clang 22.1.8、libc++、LLD、LLVM、CMake 和 Ninja，不需要 Visual Studio。
- Linux：使用 [构建说明](BUILDING.md) 中的 Ubuntu 24.04 x86_64 准备流程，或自行配置匹配的 LLVM 22.1 工具链。
- macOS：提供了构建配置，但尚未完成实机验收，不能保证开箱即用。

Windows PowerShell：

```powershell
python tools/bootstrap_windows.py
. ./build/toolchains/windows/activate.ps1
```

激活只作用于当前终端。之后每个新终端都要重新激活，或自行配置工具链 PATH；VS Code 也必须继承这些路径。Windows 准备脚本要求 Python 3.14 是为了读取 Zstandard 压缩包，安装后的 scrate 本身要求 Python 3.11+。

## 2. 构建并安装

```sh
cmake --preset clang
cmake --build --preset clang --parallel 6
cmake --install build/clang --prefix build/install
python -m pip install .
```

安装前缀可以换成自己选择的目录。`build/install` 是便于本地试用的示例，不是模板的固定依赖；使用安装目录时，应保留整个 `bin/` 和 `share/` 布局。目标 SDK 和 SoftFloat 会从仓库随附源码生成。

将安装目录的 `bin` 加入当前终端 PATH：

```powershell
# Windows，仍在仓库根目录
$env:PATH = (Join-Path $PWD 'build/install/bin') + ';' + $env:PATH
scratch-llvm --version
scrate --version
clang++ --version
```

```sh
# Linux/macOS，仍在仓库根目录
export PATH="$PWD/build/install/bin:$PATH"
scratch-llvm --version
scrate --version
clang++ --version
```

scrate 由 pip 安装，需要 Python 3.11+。请确保 Python 的脚本目录已加入 PATH。CMake 负责安装编译器、目标 SDK 和播放器。

## 3. 运行第一个作品

### 画笔项目

在前一步已激活工具链的终端中执行下面的命令。此示例只用基础 SDK，无需访问包仓库。

```sh
scrate new spiral
cd spiral  # 已启用自动切换目录时跳过这一步
scrate doctor
scrate build --offline
scrate inspect
scrate run --local --no-build
```

浏览器中会出现一条蓝色方形螺旋线。点“重新运行”会清屏重绘。关闭页面结束本地会话。
没有 Node.js 时，可直接把 `build/project.sb3` 导入 Scratch 或 TurboWarp。编辑 `src/main.cpp`，
把 `turn_right(91)` 改成 `turn_right(90)`，再运行 `scrate run --local` 看看图案如何变化。

若编译器报告找不到 `scratch.hpp`，请先重新构建并安装本版本的 SDK，并检查 `scrate doctor` 列出的路径。
准备好开始使用控制台或调试功能时，先用 `cd ..` 回到仓库根目录。

### 带 VS Code 配置的控制台模板

复制仓库的 `template/`，或安装目录的 `share/scratch-llvm/template/` 到自己的工程目录。不要复制模板已有的 `build/`、`.scrate/` 或 `toolchain.local.json`。

进入复制后的目录执行：

```sh
scrate build --locked
```

默认模板无需下载依赖。运行 `scrate run --local --no-build`，在启动命令的终端中输入 `17 25` 后回车，应显示 `42`。使用 VS Code 的话，请在 sCr++ 集成终端输入。

要让生成的 SB3 能独立在 Scratch 舞台交互，在 `[dependencies]` 中添加 `console = "0.3.0"`，执行 `scrate build` 更新锁文件。两种模式都使用 `#include <iostream>`。

若找不到工具，复制 `toolchain.example.json` 为 `toolchain.local.json` 并填写实际路径。若报 SDK 缺失，请检查完整安装布局，不要改为宿主标准库头文件。更多选项见 [模板说明](../template/README.md)。

## 4. 在 VS Code 中运行和调试

在仓库根目录生成扩展安装包：

```sh
python debugger/pack_extension.py
code --install-extension debugger/dist/scratch-llvm-debugger-0.1.10.vsix
```

也可通过 VS Code 的“从 VSIX 安装”菜单选择该文件。打开包含 `sCrpp.toml` 的工程目录。复制模板和 `scrate new` 创建的工程均已配置构建任务。

按 `Ctrl+Shift+D` 打开“运行和调试”，从顶部下拉框选择 Scratch 配置。C/C++ 扩展在编辑器右上角提供的“调试 C/C++ 文件”只针对本机程序。如果看到 g++、clang++ 或 cl.exe，请按 Esc 退出该菜单。

- `Ctrl+Shift+B`：构建 SB3。
- 选择 **Scratch: Run in TurboWarp** 后启动，或 `Ctrl+F5`：在内嵌舞台运行，不需要 LLDB。舞台在程序结束后保留。
- `F5` / **Scratch: Debug**：需要额外安装 `lldb-dap`（或兼容的 `lldb-vscode`）、Clang 和 `ld.lld`，使用 LLDB 调试源码。Windows 工具链准备脚本不替代 LLDB 安装。

VS Code 内嵌模式使用自带的 Node 运行时；命令行 `scrate run/debug` 需要额外的 Node.js 20+，并保留外部浏览器/桌面启动方式。Windows 某些 LLDB 发行版还需要配套 Python DLL，诊断及准备命令见 [调试器说明](../debugger/README.md)。

修改 PATH 后完全退出并重新启动 VS Code，以免扩展继承旧环境。

### 启动后找不到输入位置

未依赖 `console` 的项目第一次读写标准流时，VS Code 会在底部“终端”面板打开 **sCr++ · 配置名**。执行到 `cin` 等待输入时，光标会切到该终端。如果代码直接从 `cin` 开始，终端可能只有一个光标。直接输入 `17 25` 并按回车即可。“调试控制台”和构建任务的终端都不接收程序输入。

- **刚升级扩展**。标准流终端需要 Scratch LLVM Debugger 0.1.9 或更高版本。已打开的窗口可能仍在运行旧版。按 `Shift+F5` 停止会话，在命令面板执行 `Developer: Reload Window`（重新加载窗口），再按 `Ctrl+F5`。
- **按 F5 后停在入口**。再次按 `F5` 继续执行到读写语句。若仅调试报 `LLDB DAP exited (3221225781)`，检查 Windows 上 LLDB 所需的 DLL。需要 Python 3.11 时，可在工程的 `toolchain.local.json` 中将 `lldb_python` 指向包含 `python311.dll` 的目录，详见[调试器说明](../debugger/README.md)。

## 5. 验证和边界

维护者运行测试还需安装测试专用依赖：

```sh
npm --prefix tests ci --ignore-scripts
cmake --preset clang
cmake --build --preset clang --parallel 6
ctest --preset clang
```

当前配套版本为编译器 0.1.0、scrate 0.2.3、SDK ABI 2、扩展 0.1.10、Console 0.3.0。在 `[build]` 中设置 `exceptions = true` 可启用 [C++ 异常](../runtime/stdlib/README.md#异常处理)，也可独立配置[整数和浮点运行时](SLOT_RUNTIME.md#数值运行时)。暂不提供完整 RTTI、线程、文件系统、完整数学库或容器调试美化。画笔控制台行输入限 ASCII，显示可用随包字库。

最新发布检查、验证范围和尚需维护者确认的分发材料见 [RELEASE_READINESS.md](RELEASE_READINESS.md)。
