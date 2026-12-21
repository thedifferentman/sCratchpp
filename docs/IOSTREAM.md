# C++ 标准流

## 选择终端

项目始终使用 `#include <iostream>`。scrate 解析直接和间接依赖后，给所有源码编译单元传递同一个宏。

| 依赖 | 宏 | 行为 |
| --- | --- | --- |
| 无 console | `SCRPP_HAS_CONSOLE=0` | 使用宿主代理。在 `scrate run --local` 的终端或 VS Code 的 sCr++ 集成终端输入输出 |
| 有 console | `SCRPP_HAS_CONSOLE=1` | 使用 libc++ 和画笔控制台。SB3 可独立交互 |

SDK 生成时把条件分支写入安装的 `iostream`。直接使用 Clang 而不传宏时保持原有 libc++ 行为。预编译的 bitcode 不会自动切换模式。

## 宿主代理

```sh
scrate new sums --example terminal
cd sums  # 已启用自动切换目录时跳过这一步
scrate run --local
```

输入 `17 25`，按回车得到 `42`。VS Code 推荐使用 0.1.10 或更新的配套扩展。Ctrl+F5 直接运行，F5 调试默认在程序入口暂停。集成终端接受 UTF-8 整行输入，支持退格、粘贴、空行以及空行上的 Ctrl+D 或 Ctrl+Z 发送 EOF。Ctrl+C 停止会话。

从 0.1.10 起，VS Code 的 sCr++ 终端只在程序等待输入时显示光标并接受按键。提交后新敲的字符不会回显或排队。等待读取时一次粘贴多行，已换行的内容会按顺序供后续读取。末行没有换行时，下次出现光标后可以继续编辑并按回车。停止或重启会清空剩余输入。

- 支持 `cin/cout/cerr/clog`、链式输入输出、布尔、字符、常用有符号和无符号整数、浮点、指针、C 字符数组、string、string_view 输出、quoted 和 getline。
- 支持 `get/peek/ignore/read/readsome/gcount/putback/unget/put/write/flush/endl/ends/ws`，以及状态位、clear、setstate、格式标志、宽度、精度、填充、对齐、进制、科学计数法、boolalpha。开启 C++ 异常时可用 `exceptions()`。
- `scratch-io` 在本机使用原生 C++ 流进行格式化和解析。播放器只在写入专用变量时复制参数，普通输出按批发送。读取、显式 flush 和状态查询需要返回值，等待期间用空白思考 0 秒让出执行权。请求完成后先写回数据，最后清除等待标志。绿旗重启会重置宿主流。
- 代理流有独立的轻量类型。函数参数可写成模板或 `decltype(std::cout)&`。依赖真正的 `std::ostream&`、自定义 streambuf、locale 或只为原版流重载的 `operator<<` 时，请选择 console。stringstream 仍走 SDK 的原版 libc++。printf/scanf 等 C 接口仍需底层适配器。
- 按字节处理 UTF-8，单次 string 提取默认上限为 8192 字节，超限置 failbit。仅允许一个同步请求，避免在事件回调中重入。输入等待期间不会占用浏览器主线程。普通输出按顺序及时发送，tie 记录绑定关系，不模拟额外缓冲时序。
- 宿主模式需要配套播放器和编译器旁的 `scratch-io`。直接打开 SB3 或使用桌面版直接启动时没有宿主，流操作返回错误状态。外部程序访问 Scratch 变量和列表见[运行时接口](../debugger/README.md#运行时数据接口)。

## 画笔控制台

先重新构建并安装最新编译器及基础 SDK。Console 0.3.0 已发布到默认注册表，包含标准流适配及局部擦除；
本仓库的模板和 `examples/iostream/` 均可通过包名安装。
项目使用本地包时可填写实际相对路径，例如模板目录中：

```toml
[dependencies]
console = { path = "../include/console", version = "0.3.0" }
```

当前推荐直接使用 `console = "0.3.0"`。旧的 0.1.0 包不含适配器，旧版本文件继续保留。

```cpp
#include <iostream>
#include <string>
int main() {
    std::cout << "Name: ";
    std::string name;
    if (std::getline(std::cin, name)) std::cout << "Hello, " << name << "!\n";
}
```

无需显式调用 Console 初始化或刷新。`cin` 的绑定流在读取前刷新；`endl/flush`、
`cerr` 的 unitbuf、正常返回和 `exit()` 会刷新。单独输出换行不保证立即绘制。
`abort`、trap、`_Exit`、Scratch 停止按钮不保证退出刷新。

## 范围

- `cin/cout/cerr/clog`、整数/float/double、字符串和 `getline`。
- 常用 `hex/dec/oct`、`boolalpha`、`fixed/scientific/hexfloat/defaultfloat`、
  精度、宽度、填充、对齐、符号及 showbase/showpoint。
- `stringstream/istringstream/ostringstream`、内存流 seek、peek/get/unget、流状态。
- 固定 C locale 的字符分类、数值标点及 `locale::classic()`；C/POSIX 名称可用。
  窄字符 `get_time/put_time` 按需提供 C locale 时间 facet，不提供货币、消息目录或系统地区数据库。自定义 facet 可按 libc++ 接口安装。
- 窄字符数值转换使用 LLVM libc 的精确解析；浮点输出使用 musl 1.2.5 精确转换核心。
  libc++ charconv 源码也随 SDK 提供。转换不使用 Scratch 宿主数值字符串格式。
- 最小 FILE 支持标准流读写、单字节回退、EOF/error、清除状态、刷新和缓冲模式。
  printf 家族支持窄字符串、字符、整数、指针及浮点；不支持 `%n`、位置参数或宽字符格式。
  scanf 家族支持窄字符、扫描集、整数、浮点、字段宽度和赋值抑制。`sscanf` 无需链接 Console。文件流仍未实现。

stdout/stderr 显示到同一 Console，但保留各自 FILE 和 C++ 流状态。实现单执行上下文；
禁止在事件回调中阻塞读取。未链接终端提供者时，最终编译会明确报错，提示链接 Console 0.2.0；不再静默进入失败状态。
仅使用 stringstream 不需要 Console 包或字体资源。

## Console 新能力

`InputStatus` 区分 idle、pending、line、cancelled、eof、busy。
`read_line_result(text, prompt, max_bytes)` 阻塞等待明确结果；
`try_read_line_result(text)` 非阻塞消费结果；空字符串的 line 是合法空行。
只有 line 会覆盖 text。原有 read_line/try_read_line 接口继续保留。

`close_input()` 放弃当前编辑并设置持久 EOF；`reopen_input()` 允许重新开始输入。
已经进入 FILE 缓冲区的字节仍会先被读完；重新打开后，使用者应执行 `std::clearerr(stdin)` 和 `std::cin.clear()`，清除两层 EOF/错误状态。
没有新增 EOF 键盘快捷键。`cancel_input()` 返回取消，回调重入或已有输入占用返回忙碌。
标准流适配把每个提交行追加 `\n` 后提供字节，支持一行内连续多次提取。
标准输入默认一行最多 1024 字节；沿用现有 ASCII 编辑、TW Shift/Backspace 支持。

## ABI 与容量

SDK ABI 升为 2：所有源码使用 `-mlong-double-64`，long double 为 64 位；不提供 x86
80 位扩展精度。float/double 的 IEEE 位级语义保持不变，异常默认关闭，可通过 `[build]` 的 `exceptions = true` 启用。完整 RTTI 和线程仍禁用。
旧 ABI 预编译 bitcode 必须重建；源码依赖自动使用当前 SDK 重新编译。

SDK 建议虚拟内存为 200000 字节，scrate 自动采用；可在 `[build]` 用 `memory_bytes`
覆盖（1024～200000），但流和数值库需要足够静态区及栈空间。直接调用 scratch-llvm
构建 SDK 程序时使用 `--whole-program`，完整流程序再加 `--memory 200000`。堆仍默认 16384 字节。

普通库不包含 `<iostream>` 时不会额外初始化标准流；流运行时按最终可达性裁剪。
whole-program 流水线在链接优化前后均执行裁剪，以免优化完全无用的库函数。

## 验证入口

- `tests/iostream_test.py`：真实 libc++ 的格式化、提取、字符串流、边界值和退出顺序。
- `tests/console_input_test.py`：真实键盘及输入状态，覆盖原版和 TW 两种执行方式。
- `examples/iostream/`：真实画笔终端交互示例。
- `build/validation/iostream-prompt.png`、`iostream-completed.png`：浏览器实际画面。

功能测试不代表大型 iostream 程序已经轻量化。TW 首次编译生成的积木仍有开销；
原版解释器执行复杂数值格式测试明显较慢，测试记录会单独保留时限和结果。

## 2026-09-19 验证结果

- 完整 30 项流/数字检查在 TW 和原版 Scratch 通过，包括最大 double、最小次正规数、
  ties-to-even 舍入、整数范围错误、经典 locale、全局构造输出与析构后的刷新。
  当前记录：`build/validation/iostream-final/report.json`；TW 总执行约 5.8 秒（含首次编译），
  原版解释执行约 214 秒。原版综合测试默认时限提高至 600 秒，避免把已知解释开销误判为挂死。
- Console 输入状态：原版、TW 编译、TW 解释模式各连续两次绿旗通过。
- 基础内存、new 对齐、析构/exit/quick_exit 等 7 项回归在双 VM 通过。
- 新增 invariant 标记、cttz.elts 固定向量支持，以及既有浮点最终链接裁剪，在双 VM 通过。
- 已安装布局中的 SDK 与 scrate 能构建独立 iostream 示例的 Release 和 Debug。
- 实际浏览器完成姓名与浮点输入，并在 main 返回后显示未显式 flush 的最终一行。

这是功能验收，尚未覆盖完整 C++ 标准库一致性、全部 printf 格式或新版 Linux/macOS 实机运行。


Console 0.3.0 改为白底字符区域局部擦除，新增 Triangle 0.1.1 依赖。标准流接口不变；更新包后重建项目即可。

2026-09-20 起 scrate Release 最终链接默认使用 `default<Oz>,mergefunc`；整数输入输出模板
由 251158 块降至 199611 块，完整流测试通过。见 [体积优化验证](SIZE_PIPELINE_RESULTS.md)。
