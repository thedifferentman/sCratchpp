![s·C·ratch++](logo.svg)

# s·C·ratch++

把 C++ 编译成可以在 Scratch 3 和 TurboWarp 打开的 **`.sb3` 作品**。Clang 生成 LLVM IR，`scratch-llvm` 将运算、访存和控制流编译为官方积木。生成的作品可独立运行。

[安装指南](docs/QUICKSTART.md) · [scrate 命令](docs/SCRATE.md) · [编译器参考](docs/COMPILER.md) · [示例](template/examples) · [调试器](debugger/README.md)

## 第一幅图

安装完整工具链后，在终端中运行以下命令。画笔示例无需下载第三方包。如果已在空目录里，可以直接执行 `scrate new`，详见[原地创建和自动切换目录](docs/SCRATE.md#自动进入新目录)。

```sh
scrate new spiral
cd spiral  # 已启用自动切换目录时跳过这一步
scrate doctor
scrate build --offline
scrate run --local --no-build
```

浏览器会显示蓝色螺旋线。打开 `src/main.cpp`，调整每一步的角度，再运行 `scrate run --local`。

```cpp
for (int length = 4; length <= 168; length += 2) {
    scratch::move(length);
    scratch::turn_right(91);
}
```

输出在 `build/project.sb3`。可直接导入 Scratch 或 TurboWarp，点击绿旗运行。命令行播放器需要 Node.js 20+。用 `scrate inspect` 查看积木数、造型、变量和文件大小。

## 从源码安装

当前为开发者 Alpha。需要 Clang 22.1、LLVM C API、LLD、CMake 3.24+、Ninja 和 Python 3.11+。Windows 独立工具链准备脚本要求 Python 3.14+。在仓库根目录执行下列 PowerShell 命令。

```powershell
python tools/bootstrap_windows.py
. ./build/toolchains/windows/activate.ps1
cmake --preset clang
cmake --build --preset clang --parallel 6
cmake --install build/clang --prefix build/install
python -m pip install .
$env:PATH = (Join-Path $PWD 'build/install/bin') + ';' + $env:PATH
```

新终端中重新激活工具链并设置 PATH。安装时保留整个 `bin/` 和 `share/` 目录。单独执行 `pip install .` 只提供 scrate 客户端。Linux 准备方式、自定义 SDK 和 macOS 验证状态见[跨平台构建](docs/BUILDING.md)。

## 开发流程

| 任务 | 命令 |
| --- | --- |
| 创建宿主终端项目 | `scrate new sums --example terminal` |
| 创建可独立运行的画笔控制台项目 | `scrate new sums --example console` |
| 下载精确版本依赖并保存锁文件 | `scrate install` |
| 检查工具路径与 SDK | `scrate doctor --json` |
| 并行编译，复用未变的 bitcode | `scrate build -j 4 --incremental` |
| 按锁文件离线构建 | `scrate build --offline --locked` |
| 输出源码映射 | `scrate build --debug` |
| 启动 LLDB 源码调试 | `scrate debug` |
| 查看任意本地作品的统计信息 | `scrate inspect path/to/project.sb3 --json` |

使用 VS Code 时，可复制[完整模板](template/README.md)。按 `Ctrl+Shift+B` 构建，安装随附扩展后按 `Ctrl+F5` 运行，按 `F5` 调试。调试还需要 LLDB 和配套工具。

### 库和资源

访问 scrate 默认包仓库 **[scrate.shapy.cn](https://scrate.shapy.cn/)**，可浏览可用的库、查看版本和依赖关系，并复制 TOML 配置。

将配置粘贴到 `sCrpp.toml` 的 `[dependencies]` 下，运行 `scrate install`，将生成的 `scrate.lock` 一并提交。也可使用[本地路径和自托管仓库](docs/SCRATE.md)。

| 包 | 用途 |
| --- | --- |
| [console](include/console/README.md) | 画笔控制台、行输入、滚屏和 [C++ 标准流](docs/IOSTREAM.md)，0.3.0 依赖 events、pte、triangle |
| [events](include/events/README.md) | 键盘、滚轮事件与回调 |
| [nuklear](include/nuklear/README.md) | 即时模式界面，依赖 Shapes 0.1.3，见[日食模拟](examples/nuklear/README.md) |
| [pte](include/pte/README.md) | 用画笔绘制文本 |
| [shapes](include/shapes/README.md) | 独立 SB3 的几何、透明填充、文字和图片，见[绘图示例](examples/shapes/src/main.cpp)和 [Nuklear 交互实验](examples/nuklear/README.md) |
| [triangle](include/triangle/README.md) | 三角形与矩形填充 |
| [var](include/var/README.md) | 在一个虚拟地址槽中存储 Scratch 原生数值 |

[资源清单](docs/RESOURCES.md)可链接造型、列表及事件。资源挂在单个 `Program` 角色上。可通过 `scratch.hpp` 切换造型、移动、盖章，或用 `scratch::set_string` 传递 UTF-8 文本。[资源示例](template/examples/resources.cpp)和[行输入示例](template/examples/console_input.cpp)展示了完整用法。

## 编译器与运行时

已有 LLVM IR 或 bitcode 时，可以绕过项目构建步骤。

```sh
scratch-llvm tests/fixtures/integer.ll -o integer.sb3
scrate inspect integer.sb3
```

示例运行结束后，`Program` 角色的 `__scl_status` 为 `done`，`exit_code` 为 `207`。默认启用可用的 zlib 压缩，`--store` 可生成未压缩的 ZIP 条目。压缩只改变文件体积，积木数量与运行语义保持一致。

- [编译器参考](docs/COMPILER.md)涵盖命令行、LLVM 布局、入口参数、支持范围和诊断边界。
- [共享槽位运行时](docs/SLOT_RUNTIME.md)默认使用字节内存、固定位宽整数和 SoftFloat。在 `[build]` 中可分别为 `integer_mode` 和 `float_mode` 选择 `strict`、`fast` 或 `ultra`。切换前请查看[精度限制和实测性能](docs/SLOT_RUNTIME.md#数值运行时)。[设计文档](DESIGN.md)记录架构和规划。
- [目标 SDK](runtime/stdlib/README.md)包含 libc++ 头文件和基础运行库。在 `sCrpp.toml` 的 `[build]` 中设置 `exceptions = true` 可启用 [C++ 异常](runtime/stdlib/README.md#异常处理)。默认关闭异常，不提供完整 RTTI、线程和通用文件系统。画笔控制台行输入限 ASCII。无 console 依赖时，[标准流](docs/IOSTREAM.md)默认连接支持 UTF-8 的宿主终端。
- 大型标准库和浮点程序可能生成大量积木，首次加载和编译开销较高。可参考[体积测量](docs/SIZE_PIPELINE_RESULTS.md)、[数值对照](docs/VAR_RESULTS.md)和[槽位运行时测量](docs/SLOT_RUNTIME_RESULTS.md)。

## 验证与贡献

在仓库根目录激活工具链，先安装 VM 测试依赖再配置 CMake。部分测试仅在配置时发现 Node.js 和测试依赖后注册。

```sh
npm --prefix tests ci --ignore-scripts
cmake --preset clang
cmake --build --preset clang --parallel 6
ctest --preset clang
```

完整套件包含 C++ 单元测试、工具链和包管理、真实 Scratch VM、TurboWarp、调试映射及诊断负例。无渲染器的 VM 测试只检查执行结果。维护静态仓库时请运行 `python website/build_catalog.py --check`，详见[站点说明](website/README.md)。

## 许可

项目自有代码使用 [MIT](LICENSE)。LLVM、libc++、musl、SoftFloat、nlohmann/json、播放器及其他组件保留各自的许可。使用 SoftFloat 的作品包含 `licenses/SoftFloat.txt`。PTE 混合字库的分发依据仍需补齐，详见[第三方声明](THIRD_PARTY_NOTICES.md)和[发布检查](docs/RELEASE_READINESS.md)。
