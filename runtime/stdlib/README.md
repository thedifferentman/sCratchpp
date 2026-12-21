# Scratch 目标 C/C++ 基础运行库

本目录提供第一批底层实现，全部作为 LLVM bitcode 链接进入项目。它不链接宿主 libc、libc++abi、Windows SDK 或操作系统服务。上层 C++ 实现来自仓库固定版本的 libc++；构建入口为 `tools/build_stdlib.py`。

## 构建和接入

默认 CMake 构建产生 `build/clang/stdlib/`，安装到 `share/scratch-llvm/stdlib/`。也可以单独执行：

```sh
python tools/build_stdlib.py --clang /path/to/clang --output-dir build/stdlib
```

构建需要 Python 3.11+、Clang 22 和同版本 `llvm-link`，全部源码已随仓库提供；不在构建时下载。C++ 用户代码使用 SDK 头文件和 Clang 的资源头文件，通过 `-nostdinc` 排除宿主头文件。VS Code 模板自动完成编译与链接，并将 libc++ 许可证加入 `.sb3`。

SDK 清单的主要字段：

| 字段 | 含义 |
| --- | --- |
| `include_dirs` | libc++ 与基础运行库的头文件目录 |
| `bitcode` / `core_bitcode` | 基础 C/C++ 运行库 `lib/scratch-stdlib.bc` |
| `exception_bitcode` | 启用异常时单独链接的 `lib/scratch-stdlib-eh.bc` |
| `llvm_major` / `target` / `scrpp_abi` | 消费预编译 scrate 包时使用的 ABI 要求 |
| `resources` / `precompiled_packages` | 兼容字段，现为空；可选库改由 scrate 管理 |

清单路径均相对 SDK，复制 SDK 后仍可构建。Console、Events、PTE 是普通 scrate 包，不再随 SDK 自动链接；项目通过 `[dependencies]` 获取这些包。更新旧 SDK 时会清理过去生成的三个库头文件目录、资源目录和合并 bitcode。修改基础 C/C++ 运行库后重建 SDK；修改本地包后重新运行项目构建以更新锁文件。

第一批采用 libc++ 22.1.8、Itanium C++ ABI、LP64、小端、64 位指针。SDK 默认关闭异常，禁用完整 RTTI、线程、wide characters 和文件系统，提供固定 C locale 的窄字符流与数值转换。ABI 2 使用 `-mlong-double-64`，不能与旧 ABI 1 的预编译 bitcode 混用；源码包会重新编译。scrate 根据 console 依赖选择舞台控制台或本机 scratch-io 代理。详见 [iostream](../../docs/IOSTREAM.md)。

## 异常处理

`sCrpp.toml` 的 `[build]` 支持 `exceptions = true`，默认值为 `false`。清单的 `features` 和 `compile_flags` 描述默认模式。直接使用 SDK 时，将 `-fno-exceptions` 换为 `-fexceptions`，保留 `-fno-rtti`，用 `exception_bitcode` 替代 `core_bitcode`。两份 bitcode 不可同时链接。异常跨越的调用链需要一致的编译配置，特别是带析构清理的中间层。

- `src/exceptions.cpp` 实现单线程 C++ 异常对象、捕获栈、重新抛出、`std::uncaught_exceptions()`、`std::exception_ptr`、`std::current_exception()` 和常用标准异常的消息存储。对象由传播、捕获和保存的异常指针共同持有，最后一个引用释放时执行析构。
- 支持精确类型、`catch (...)` 和 Itanium `__si_class_type_info` 描述的公开、非虚、零偏移单继承链。例如 `std::out_of_range` 可以由 `const std::logic_error&` 或 `const std::exception&` 捕获。指针仅保证相同类型的按值捕获。多重或虚继承的基类匹配、复杂指针转换、通用 `dynamic_cast` 和显式 `typeid` 不在范围内。需要这些转换的处理器可能无法匹配，请捕获实际类型或使用兜底处理器。
- 沿虚拟栈逐帧传播，按 Clang 生成的路径清理。未捕获异常到达入口后调用 `std::terminate`，越过 `noexcept` 边界时由 Clang 的终止路径处理。支持 `std::set_terminate`，默认终止处理器触发 trap。这里采用单遍展开，未捕获异常的清理时机可能与宿主系统不同。
- 正常使用目标堆。堆耗尽时可同时容纳一个最多 128 字节的备用异常对象和一个备用捕获记录，备用空间也不足时终止。头部按 16 字节对齐，不保证过度对齐的异常对象。
- 目标是 Clang 的 Itanium C++ 调用接口和此 SDK 的私有异常头布局。未实现通用系统展开库、任意 personality、Windows SEH、SJLJ 或其他语言的异常对象互操作。

## 数学、复数和随机数

- `<cmath>` 和 `<math.h>` 提供三角、双曲、指数、对数、幂、开方、舍入、余数、浮点拆分、相邻浮点值、误差函数和 Gamma 函数。常用运算复用后端浮点原语，私有 musl 实现按可达性从 `scratch-math.bc` 链入。SDK、编译器与数学运行库应配套更新。
- `<complex>` 包含 Clang 需要的单精度和双精度乘除辅助函数。超越函数通常以 binary64 计算再转回目标类型。`long double` 与 double 等宽。不保证超越函数逐位正确舍入，不提供动态浮点环境、完整数学 errno 语义或 NaN 载荷解析。
- `rand/srand` 使用独立、可重现的 32 位线性同余序列。初始种子为 1。libc++ 提供种子序列、随机引擎和分布，覆盖均匀、正态、指数、二项、泊松及 Gamma 分布。
- `std::random_device` 使用 Scratch 原生随机数报告器，可作为普通模拟和游戏的种子来源。`entropy()` 返回 0，不提供安全随机性保证。默认 token、空字符串和 `default` 均可使用。

## 时间

- `<ctime>`、`<chrono>` 的唯一时钟来源为 `sensing_dayssince2000`，在不让出线程的循环内仍然重新采样。先在 Scratch 数值域舍入到毫秒，再拆为两段通过汇编接口传入。读取精度受浏览器限制。
- `system_clock`、`time` 和 `timespec_get(TIME_UTC)` 使用 Unix 纪元。日历按 UTC 公历处理，不读取宿主时区或夏令时。`localtime` 与 `gmtime` 使用相同规则。`mktime` 可规范化越界月份和时分秒。
- `steady_clock` 在绿旗初始化后、全局构造前记录起点，返回不递减的经过时间。系统时间向前跳变会影响读数，回拨时保持上一读数直至追平。Scratch 不提供进程 CPU 用时，`clock()` 返回同一经过时间转换出的时钟刻度，包含等待时间。
- `strftime`、`asctime`、`ctime` 使用固定 C locale。libc++ 的窄字符 `get_time` 和 `put_time` 按需使用经典时间 facet，自定义 facet 优先。普通流不会引入日期格式化表。

## 格式化输入和整数类型

`scanf/fscanf/sscanf` 和对应的 va_list 版本支持窄字符、字符串、扫描集、整数、浮点、指针、`%n`、字段宽度及赋值抑制。支持 `hh/h/l/ll/j/z/t/L` 的常用组合。流输入最多预读一个字节并在返回前回退。`scanf` 需要 Console 或兼容适配器，`sscanf` 可以单独使用。浮点输入复用 SDK 数值转换，长数字可能占用目标堆。未提供宽字符扫描、位置参数和磁盘文件。

`<cinttypes>` 提供 LP64 格式宏、`imaxabs`、`imaxdiv`、`strtoimax` 和 `strtoumax`。宽字符版本不在当前范围内。

## 内存管理

`src/runtime.cpp` 在虚拟字节内存中预留一个静态、`max_align_t` 对齐的堆。`SCRATCH_HEAP_BYTES` 默认为 16384，必须至少 128 且为 `alignof(max_align_t)` 的倍数。此容量包含分配块元数据；它与其他全局对象、栈共同占用编译器的总内存容量，不能把总内存容量全部设置为堆大小。

- `malloc/free` 使用首次适配，分割空闲块并合并物理相邻的空闲块。
- `realloc` 优先缩小或合并后继空闲块，否则分配、复制再释放；失败保留原对象。
- `calloc` 检查乘法溢出并清零。
- `aligned_alloc` 要求二的幂次对齐且大小为对齐值的倍数；`posix_memalign` 另要求对齐至少为指针大小。
- 零大小 `malloc` 按一字节请求处理；`realloc(p, 0)` 释放并返回空指针。
- 分配失败返回空指针和 `ENOMEM`；无效 `aligned_alloc` 参数设置 `EINVAL`。`posix_memalign` 保持原 `errno`，失败不改输出指针。
- 无效释放和重复释放会触发 trap；这些操作在 C/C++ 中本来属于未定义行为。

分配、释放与合并的最坏开销与现有块数成正比。没有并发、压缩移动、操作系统申请内存或文件系统依赖。

`src/operators.cpp` 提供 C++ 标量/数组、带大小、对齐及 `nothrow` 的分配释放接口，以及 `new_handler`。有处理器时分配失败会调用处理器并重试；无处理器时普通 `new` 在默认模式下终止，在异常模式下抛出 `std::bad_alloc`，`nothrow new` 返回空指针。

分配释放定义可被用户强符号替换。仅在默认的无异常模式下，**替换普通 `new` 时必须同时替换相应 `nothrow new`**。默认 `nothrow` 实现检测不匹配替换并终止，以免从错误的堆分配、再交给用户释放函数。数组路径也检查它所依赖的标量分配器。

## 基础函数与生命周期

实现字节复制/移动/填充/比较、常用窄字符字符串处理、基础整数绝对值/商余数、二分查找与不分配内存的堆排序。`strcoll/strxfrm` 目前仅采用经典字节序比较；没有可变 locale。

单执行上下文的 `errno`、断言、`abort`、`terminate`、纯虚函数失败均有实现。默认终止处理器使用 LLVM trap，断言目前不输出动态诊断文本。

全局初始化沿用 LLVM `global_ctors`，局部静态初始化提供 Itanium ABI 的 `__cxa_guard_*`，递归初始化触发 trap。析构登记提供 `__cxa_atexit/__cxa_finalize/atexit`；默认最多 128 项未清理登记，可通过 `SCRATCH_ATEXIT_CAPACITY` 修改。顺序为后登记先调用；回调中新增登记和重入清理不会重复执行同一条目。

- `main` 正常返回：编译器执行 `global_dtors`，本库的 finalizer 清理所有登记析构。
- `exit`：清理登记析构并刷新标准输出后报告退出码、停止 Scratch 项目。
- `_Exit`：直接报告退出码并停止，不执行析构。
- `quick_exit`：仅执行独立的 `at_quick_exit` 登记，再停止。

显式 `exit` 暂不调用与登记表无关的 GNU `__attribute__((destructor))` 函数；这种扩展仍会在 `main` 正常返回时由编译器运行。没有线程退出析构、动态库卸载和完整 RTTI。

## 范围与编译约束

`scratch_platform.hpp` 提供 `bool scratch::is_turbowarp()`（模板的 `scratch.hpp` 同样声明此函数）。它调用兼容的布尔参数报告器 `is turbowarp?`，不加载 TW 扩展；原版返回假，TW 编译和解释模式均返回真。库通过这个接口选择控制台的键盘编辑行为。

这不是完整 libc。头文件中为 libc++ 解析而提供的转换、格式化、环境等声明，**不代表已有实现**；若用户实际调用未提供的符号，最终链接/编译应报告未解析符号。尚未提供命名地区数据库、文件系统、环境变量和外部进程。

运行库必须用 `-ffreestanding -fno-builtin` 构建，防止内存函数循环被优化为调用自身。SDK 的所有模块使用相同的 x86_64 LP64、小端、64 位指针布局和 libc++ 配置，两种模式都禁用完整 RTTI 和线程，不能混入宿主目标的二进制库。

普通用户代码不加 `-ffreestanding`，可直接写 `int main()`；这不表示目标拥有完整 hosted 标准库。生成的指令仍须在编译器支持范围内。Clang 为对齐分配产生的 `llvm.assume` 的 `align` 附加信息，以及别名分析提示 `llvm.experimental.noalias.scope.decl` 已接受，不生成运行操作；其他带状态的 call operand bundle 继续拒绝。

集成测试见 [tests/stdlib](../../tests/stdlib/README.md)。目前复杂 STL 模板可能生成很大的积木图：组合 vector/deque/list/string 的测试曾产生约 90 MB 项目并超过原版 VM 的 60 秒测试限时。独立功能通过不代表大型组合程序已经达到实用性能；测试保留了该压力用例。
