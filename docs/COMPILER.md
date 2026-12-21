# 编译器参考

## 直接使用 LLVM IR

本文命令在仓库根目录运行。已安装命令行工具时，也可直接使用 `scratch-llvm`。

```sh
./build/clang/scratch-llvm tests/fixtures/integer.ll -o build/integer.sb3
./build/clang/scratch-llvm first.ll second.bc -o build/linked.sb3
```

本文通用命令在 Windows 上给可执行文件加 `.exe` 后缀即可。

在 Scratch 或 TurboWarp 中上传生成的 `.sb3`，点击绿旗。程序完成后，执行角色中可检查：

- `__scl_status`：`done` 或具体错误状态。
- `return_bytes`：`main` 返回值的低字节优先位模式。
- `exit_code`：不超过四字节的返回值按无符号数汇总；更宽的返回值以 `return_bytes` 为准。

每次绿旗重新初始化内存和执行状态。内部列表和变量默认没有监视器，以免监视器更新干扰运行。

支持 `main()` 和 `main(i32, ptr)` 入口。后者的 `argv[0]` 为 `program`，字符串按 UTF-8 字节写入内存，指针数组以空指针结尾：

```sh
./build/clang/scratch-llvm program.ll -o build/program.sb3 --arg "你好" --arg 123
./build/clang/scratch-llvm program.ll -o build/program.sb3 -- "你好" 123
```

其他选项：

```text
--store                 以未压缩的 ZIP 条目写入 SB3
--dump-ir path.json    导出规范化、完成必要降级的后端输入
--debug-map path.json  导出源码、IR、槽位和积木位置映射，不插入调试积木
--resources path.json 链接已准备的独立资源包，可重复传入
--turbowarp-settings path.json 覆盖 SB3 中保存的 TurboWarp 设置（与模板 [turbowarp] 同名字段）
--passes pipeline     指定 LLVM 优化流水线；默认不额外执行用户优化
--whole-program       最终程序内部化和全局死代码裁剪；自动保留入口及所需浮点辅助函数
--data-layout layout  为缺失布局的模块显式提供布局
--memory bytes        程序内存容量，1024～200000，默认65536
--integer-mode mode   整数运行时，strict（默认）、fast 或 ultra
--float-mode mode     浮点运行时，strict（默认）、fast 或 ultra
--float-runtime path  指定兼容的浮点运行时bitcode
--runtime-dir path    指定同时包含bitcode和许可证的目录
--version             查看编译器版本
--help                查看帮助
```

默认构建会在找到 zlib 时压缩 SB3，压缩无法节省空间的成员仍按原样保存。
`--store` 可用于对照。传入 `-o project.json` 可直接查看 Scratch JSON，造型文件和许可只随 SB3 打包。
调试映射的 CRC32 对应解压后的 `project.json`。可用 `scrate inspect path/to/project.sb3 --json` 核对。

输入缺少 DataLayout 时会明确报错。普通输入模块需具有匹配的布局与目标配置；编译器自己的浮点运行时在逐类型验证兼容后才归一布局并参与 LLVM 链接。

scrate 的 Release 构建在源码阶段使用 Clang `-Oz -fno-slp-vectorize`，链接后默认使用 `--passes 'default<Oz>,mergefunc' --whole-program`，以减少积木数量并合并等价函数。Debug 保留 `-O0 -g`，不运行这条流水线。该模式在每次 LLVM 链接与优化后，从实际入口集合生成内部化保留名单，再执行 `globaldce`；包括浮点降级前暂时没有调用者的辅助入口。它面向完整程序，不能用于需要继续向外导出任意函数的库构建。未启用时保持原有保守裁剪行为。

支持 `cmake --install build/clang --prefix ...`。程序从实际可执行位置或安装数据目录查找运行时，不再依赖当前工作目录；也可用 `SCRATCH_RUNTIME_DIR` 指定。显式错误路径会报错，不能静默加载另一份运行时。

## 从 C 生成输入

VS Code 用户可复制 [template/](../template/README.md) 作为 C++ 工程，配置工具路径后按 `Ctrl+Shift+B` 生成 `.sb3`；模板包含画笔示例、多源文件构建及代码补全配置。

模板同时提供 `Scratch: Debug` 任务和 F5 调试配置，以及 `Scratch: Run in TurboWarp` 直接运行配置。安装随附的 VSIX 后，真实 LLDB 通过 IR 远程目标控制 TW 解释器，支持动态源码断点、暂停/继续、源码单步、调用栈及基本变量。调试自动关闭 TW 编译，不依赖 Debugger 插件。VS Code 使用随扩展提供的 TurboWarp Scaffolding 0.4.0；外部浏览器入口在连接时检查接口兼容性。安装及首版限制见 [调试器说明](../debugger/README.md)。

C 示例无需系统头文件或标准库：

```sh
cmake -E make_directory build/examples
clang --target=x86_64-unknown-linux-gnu -S -emit-llvm -O1 examples/fibonacci.c -o build/examples/fibonacci.ll
./build/clang/scratch-llvm build/examples/fibonacci.ll -o build/examples/fibonacci.sb3
```

`fibonacci.sb3` 的结果为 144。画笔示例使用同样流程：

```sh
clang --target=x86_64-unknown-linux-gnu -S -emit-llvm -O1 examples/pen_spiral.c -o build/examples/pen_spiral.ll
./build/clang/scratch-llvm build/examples/pen_spiral.ll -o build/examples/pen_spiral.sb3
```

Scratch 汇编使用官方 opcode，不加额外前缀；可使用命名输入、嵌套 reporter、条件与循环子脚本。详见 [汇编接口](ASSEMBLY.md)。机器汇编即使位于不可达函数中，也会在优化前被拒绝。

## 当前支持范围

需要显式使用 Scratch 原生数值时，可链接 [var 包](../include/var/README.md)：
`scratch::var` 每个对象只占一个虚拟地址槽，支持小数、数组、容器及原生算术。
它使用 Scratch 数值语义，不替换普通 C++ 类型的精确实现。使用与限制见包说明。

默认构建同时提供 `build/clang/stdlib/`：固定 libc++ 22.1.8 的目标头文件和基础 C/C++ 运行库。它在 LLVM 层链接，不使用宿主标准库二进制。VS Code 模板自动发现 SDK，可以直接包含 `<vector>`、`<string>`、`<map>`、`<algorithm>` 等头文件；`<console/console.hpp>` 等可选包头文件由 scrate 依赖提供。工具链需要 Python 3.11+；修改基础运行时后重建 SDK，修改本地包则重新构建项目以更新锁文件。

这批实现包括可回收的 16 KiB 堆、对齐分配、`new/delete`、基础内存和窄字符串函数、全局/局部静态对象生命周期、`atexit/exit` 与终止式错误处理。异常可按项目启用，完整 RTTI 和线程仍禁用。已提供固定 C locale 的窄字符标准流、格式化输入、数学与复数运算、随机分布及毫秒精度时钟。文件系统仍未实现。独立的画笔控制台通过自身接口提供输入输出。具体接口、容量和限制见 [目标基础运行库](../runtime/stdlib/README.md)。

可单独执行 `python tools/build_stdlib.py --clang /path/to/clang --output-dir build/stdlib`。CMake 可用 `-DSCRATCH_BUILD_STDLIB=OFF` 关闭 SDK 构建；`SCRATCH_HEAP_BYTES` 控制目标堆容量。标准库测试为 `ctest --test-dir build/clang -R '^stdlib$' --output-on-failure`。

| 范围 | 实现情况 |
| --- | --- |
| 输入 | `.ll/.bc`、LLVM Verifier、多模块链接、可达性裁剪、别名与弱外部引用 |
| 布局 | 小端、字节内存、结构体/packed结构体/数组、未对齐访问、GEP索引宽度 |
| 整数 | 任意固定 iN 的加减乘除余、比较、转换、位运算、移位；已测至257位 |
| 浮点 | half、bfloat、float、double 及固定向量的基础运算、16 种比较、FMA、sqrt、min/max、分类、任意位宽整数转换和饱和转换 |
| 控制流 | 分支、switch、循环、phi并行复制、基本块状态分派、blockaddress/indirectbr |
| 调用 | 普通调用、递归、函数指针、聚合返回、sret/byval、有限栈空间的musttail转移 |
| 异常 | Itanium `invoke`、`landingpad`、`resume`、`llvm.eh.typeid.for`，支持 cleanup、catch、filter 及 [SDK 的 C++ 异常](../runtime/stdlib/README.md#异常处理) |
| 栈 | 动态alloca、stacksave/stackrestore，与SSA存储分开回收 |
| 变参 | SysV x86_64标量ABI，va_start/va_arg/va_copy/va_end，支持寄存器区域及溢出参数区域 |
| 地址提取 | `ptrtoaddr` 支持默认地址空间的标量、固定向量和常量表达式，逐元素提取 DataLayout 指定的低位索引 |
| 内存与全局 | load/store、memcpy/memmove/memset、全局初始化、构造/析构入口、TLS |
| 原子 | 单执行上下文的整数 `atomicrmw` 包含 `uinc_wrap`、`udec_wrap`、`usub_cond`、`usub_sat`。浮点支持 fadd、fsub、fmin、fmax、fminimum、fmaximum。保留 volatile 访问，返回更新前的值 |
| 向量 | 固定整数向量、通道操作、shuffle、整数intrinsic、整数和浮点归约、字节对齐通道的 masked 访存 |
| 访存提示 | `llvm.prefetch` 不访问内存。`llvm.launder.invariant.group` 和 `llvm.strip.invariant.group` 在运行时保留原指针值 |
| intrinsic | 位计数、字节/位反转、整数min/max、溢出/饱和算术、funnel shift等 |
| 汇编与项目 | 官方积木方言、空汇编屏障、画笔扩展、单执行角色、warp、确定性SB3与许可附件 |

### 数值模式

整数和浮点可独立配置。默认的双严格模式保留逐字节内存，下文的精度说明以该模式为准。
例如，`--integer-mode strict --float-mode fast` 保留严格整数运算并加速常见浮点计算。
非严格模式可能在内存列表中写入类型标记，并改变舍入、溢出和特殊值行为。
使用内联汇编直接检查字节时请保留双严格模式。各模式的表示、精度边界、`fp128` 限制与基准见[数值运行时](SLOT_RUNTIME.md#数值运行时)。

### 浮点运算范围

- 支持 `sitofp`、`uitofp`、`fptosi`、`fptoui`、`llvm.fptosi.sat` 和 `llvm.fptoui.sat`。位宽受项目内存与帧大小限制。普通浮点转整数向零截断，超出可表示范围的结果遵循 LLVM poison 约定。饱和转换将 NaN 转为零，越界值钳制到目标范围。
- 固定向量逐元素运算及 `llvm.vector.reduce.fadd/fmul` 使用 Scratch 循环，按索引从低到高处理。归约保留起始值和每一步的目标精度。`fmin/fmax` 对应 minnum/maxnum，`fminimum/fmaximum` 传播 NaN。单线程下浮点原子更新返回写入前的值。
- 支持 `sin/cos/sincos/tan/asin/acos/atan/atan2`、`sinh/cosh/tanh`、`exp/exp2/exp10`、`log/log2/log10`、`pow/powi/ldexp`、`frexp/modf` 和 `lround/llround/lrint/llrint` 等 LLVM intrinsic。`powi` 使用至多 i64 的有符号指数，`ldexp` 至多 i32。三角函数以弧度为单位。数学库使用 binary64 中间结果，最后转回目标类型，不保证超越函数逐位正确舍入。常用 C/C++ 数学函数由目标 SDK 提供。
- 需要数学库的程序自动从浮点运行时同目录加载 `scratch-math.bc` 和 `musl-COPYRIGHT.txt`，并将许可写入 SB3。详见[浮点运行时](../runtime/README.md)。

当前边界包括：大端和非普通地址空间、函数prefix/prologue、地址零有效配置、自定义异常 personality、Windows funclet、SJLJ、preallocated/inalloca、callbr、部分operand bundle、变参聚合分类和变参musttail、特殊浮点格式和constrained FP、GC及其他延后机制。它们需要独立实现与验收；当前遇到会给出诊断。

未提供的普通函数定义不会被按名字伪装成运行时实现。标准库、文件系统、线程、网络等接口需要另外链接或适配，不能因为 IR 能解析就宣称对应库可运行。完整 Clang 自举尚未验证。
