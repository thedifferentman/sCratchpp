# Scratch LLVM 源码调试

调试使用 **真正的 LLDB（`lldb-dap`）**，程序仍在 TurboWarp 的解释器中执行。无需 Debugger 插件，不修改 SB3 积木。VS Code 随扩展携带 TurboWarp Scaffolding 0.4.0；外部浏览器模式启动时检查所需接口，不兼容时给出错误。

```text
VS Code ─ DAP ─ scratch-debug.cjs ─ DAP ─ lldb-dap
                                            │
                                      DWARF + GDB remote
                                            │
                                     LLVM IR 调试目标
                                            │
                                   本地 WebSocket 桥接
                                            │
                                 TurboWarp 解释器执行钩子
```

LLVM 调试信息描述源码和变量，编译器记录 IR 到积木的映射。宿主生成一个仅供 LLDB 读取的 ELF/DWARF 文件，为 IR 指令赋予虚拟执行地址。该文件的机器码不在宿主 CPU 上执行；真实执行、内存读取和暂停仍由 TW 完成。

## 运行时数据接口

从 0.1.9 开始，本地播放器和浏览器桥在调试、普通运行时均提供变量与列表访问。命令行用 `scrate run --local`，连接日志中的 `Runtime API` 地址。VS Code 在活动会话中运行命令 **sCr++: Copy Runtime WebSocket URL**。地址形如 `ws://127.0.0.1:<port>/<token>/runtime`，只在当前会话有效。请保密，持有地址的本地程序可修改项目数据。

外部客户端使用不带浏览器 Origin 的 WebSocket，等播放器就绪后发送 JSON。以下 Node.js 示例使用内置 WebSocket 和命令行传入的会话地址。

```js
const socket = new WebSocket(process.argv[2]);
socket.onopen = () => socket.send(JSON.stringify({id:1,method:"runtime.list"}));
socket.onmessage = ({data}) => { console.log(JSON.parse(data)); socket.close(); };
```

| method | args 示例 | 返回 |
| --- | --- | --- |
| `runtime.list` | `[]` | 角色、变量与列表的 ID、名称、类型及列表长度 |
| `runtime.read` | `[{"name":"__scl_status"}]` | 当前标量 |
| `runtime.read` | `[{"name":"__scl_memory","offset":0,"count":4}]` | 从零基偏移开始的元素，单次最多 65536 项 |
| `runtime.write` | `[{"name":"score","value":42}]` | 写入的值 |
| `runtime.write` | `[{"name":"items","offset":1,"value":[7,8]}]` | 从第二项开始覆盖两项，返回新长度 |
| `runtime.write` | `[{"name":"items","offset":0,"deleteCount":0,"value":["first"]}]` | 在开头插入，返回新长度 |

返回 `{id,result}` 或 `{id,error}`。同名时用 `{target,id}` 替代 `{name}`，这里的 id 是枚举得到的变量 ID。列表写入默认覆盖与 value 等长的区间，指定 deleteCount 可以插入、删除或替换。内存只允许等长字节写入，客体地址 1 对应 offset 0。运行中需等 VM 让出执行权，若要改动多个相关字段，请自行约定就绪标志。避免改写程序正在使用的栈和 `__scrpp_io_*` 通信变量。

Node 运行器也可使用 `bridge.request(method, options)`，VS Code 可以通过 `session.customRequest(method, options)` 访问同一组方法。接口只操作 Scratch 数据，无法调用调试器命令或启动任意主机程序。直接打开 SB3 时没有这条连接。

## 本地运行

只需要查看作品时，在项目目录运行 `scrate run --local`。Node.js 20+ 会在回环地址的临时端口提供随附的 TurboWarp 播放器，打开浏览器并启动绿旗。可重跑、停止或切换全屏。加 `--no-open` 只显示本地地址，关闭页面或按 Ctrl+C 结束会话。

本地运行复用 VS Code 的播放引擎，只有独立窗口显示工具栏。调试时仍由 VS Code 或 LLDB 控制执行。

## 安装与启动

1. 安装可用的 `lldb-dap`、Clang 和 `ld.lld`。可通过 `lldbDap`、`clang` 配置路径，也可使用 PATH。模板的 `toolchain.local.json` 中 `clang` 会被读取。
2. Windows 的某些 LLDB 发行版还需要 Python 3.11。根目录运行 `python tools/bootstrap_debugger.py --prepare-python` 可明确下载并准备私有运行时；调试启动本身不联网安装依赖。也可配置 `lldbPython`，或在 `toolchain.local.json` 中设置 `lldb_python`。不修改系统环境变量。
3. 根目录运行 `python debugger/pack_extension.py`。
4. 在 VS Code 的扩展菜单选择“从 VSIX 安装”，选择 `debugger/dist/scratch-llvm-debugger-0.1.10.vsix`。
5. 打开 `template/`，选择 **Scratch: Debug** 并按 F5。预启动任务会生成 `build/debug/project.sb3` 和匹配的 `project.debug.json`。
6. VS Code 内自动打开 sCr++ 舞台，无需在线编辑器或本地扩展授权。F5 关闭 TW 编译并在入口停住，Ctrl+F5 在同一舞台正常运行。

VS Code 内嵌模式使用 `127.0.0.1` 随机端口、会话 token 和 Origin 检查；仅提供本次项目及播放器资源。命令行旧浏览器启动仍使用端口 8000。

直接运行请选择 **Scratch: Run in TurboWarp** 或按 Ctrl+F5，都会打开内嵌舞台，不需要 LLDB。命令行 scrate run 仍保留原有浏览器/桌面版入口。

```json
{
  "type": "scratch-llvm",
  "request": "launch",
  "name": "Scratch: Debug",
  "project": "${workspaceFolder}/build/debug/project.sb3",
  "debugMap": "${workspaceFolder}/build/debug/project.debug.json",
  "preLaunchTask": "Scratch: Debug",
  "stopOnEntry": true
}
```

可选配置包括 `lldbDap`、`lldbPython`、`clang`、`node`、`scrate` 和 `connectTimeout`。Node 默认复用 VS Code 自带运行时，不需 npm 安装依赖。

## 首版范围

也可以在项目目录运行 `scrate debug`：它先构建 Debug 产物，再提供真正使用 LLDB 的终端界面。
用 `help` 查看断点、单步、调用栈、局部变量和只读表达式命令；`quit`、EOF、Ctrl+C 均会清理会话。
`scrate run` 构建后直接启动 TurboWarp。`--no-build` 可跳过构建，`--no-open` 可手动连接浏览器。
模板 F5 由扩展直接调用已安装的 `scrate debug --dap --no-build`，不读取项目启动脚本。需要 scrate 在 PATH 中，或在 launch.json 用 `scrate` 指定其可执行文件路径。

- 源码断点可以运行时增加、删除；收到设置后下一次执行到该位置生效。
- 暂停、继续、源码进入/跳过/跳出，以及函数调用栈由 LLDB 与 IR 目标协作处理。
- 基本局部变量和参数由 DWARF 类型、位置表达式及实际内存读取显示。未提供充分调试信息的值可能不可用；不会凭旧槽位内容推测变量。
- 容器美化查看、完整 C++ 表达式求值、写变量、数据断点、多线程、反向调试不属于首版。尤其不支持调试表达式调用被调试程序中的函数。
- 首版符号适配使用 64 位小端指针的虚拟目标；不代表在宿主上原生运行 x86-64 程序。
- Debug 构建减少 LLVM 优化；关闭 TW 编译本身不会恢复被 LLVM 优化掉的源码信息。
- Warp 程序通过调试执行钩子定期让出时间片，保证页面和外部暂停请求可处理。调试执行会比 Release 慢。

`project.debug.json` 的 `projectCrc32` 必须与 SB3 的 `project.json` 匹配；更改项目后应重新运行 Debug 构建。符号辅助产物 `project.debug.elf`、`.s`、`.o`、`.json` 与项目放在一起，可以随构建目录删除。

## 实现与验证入口

- `scratch-debug.cjs`：公开启动入口、真实 LLDB DAP 转发和会话生命周期。
- `llvmdbg.cjs`：本地传输、浏览器引导及内部测试用协议工具；文件名不是额外的 LLDB 实现。
- `symbols.cjs`：从 LLVM 调试映射生成 DWARF。
- `ir-target.cjs`、`rsp.cjs`：IR 执行目标与 LLDB 的 GDB remote 协议。
- `engine.js`：TW 解释器能力检查、执行边界、暂停恢复与 IR 地址转换。
- `vscode/`：VS Code 扩展。

```text
node --test debugger/tests/transport.test.cjs
node debugger/tests/lldb_dap_e2e.cjs
node debugger/tests/lldb_dap_e2e.cjs --running
```

第二项需要先生成 `build/validation/debugger/program.sb3` 及调试映射，并提供可用 LLDB/Clang。它使用真实 LLDB、WebSocket 和 TW VM；浏览器许可与扩展自动加载需另行进行浏览器验证。

`--running` 独立编译一个长循环测试，验证程序实际运行期间增加断点并命中、删除断点后继续执行、外部暂停和主动断开。它不等待长循环跑完；暂停响应有 2 秒验收上限，单次实测约 0.14 秒，不构成所有宿主的实时性能保证。报告分别位于 `build/validation/debugger/lldb-dap-report.json` 和 `build/validation/debugger-running/lldb-dap-report.json`。

接口依据：[TurboWarp URL 参数](https://docs.turbowarp.org/url-parameters)、[无沙箱扩展](https://docs.turbowarp.org/development/extensions/unsandboxed)、[LLDB DAP](https://lldb.llvm.org/use/lldbdap.html)。

## VS Code 内嵌舞台（0.1.5）

扩展使用随包携带的 TurboWarp Scaffolding 0.4.0，不加载在线 editor。
Ctrl+F5/Run 开启 TW 编译器；F5 连接现有 LLDB/IR 调试链路并关闭 TW 编译器。
两者均在首次执行前关闭循环计时器，并读取 SB3 的帧率、高清画笔等原生设置。

舞台点击后接收键盘输入和滚轮；切回代码时释放已按下的键。舞台不显示按钮、标题栏或底栏；控制统一交给 VS Code 调试工具栏。
普通运行结束后保留舞台及最后画面，手动停止会话或关闭面板后才清理。面板隐藏时保留播放器上下文，关闭面板则终止
对应会话。自定义舞台尺寸保持比例缩放。播放器禁用从项目自动加载外部扩展代码。
Shapes 的 TurboWarp 裁剪模式使用播放器自带的 Clipping & Blending，在作品引用该扩展时才初始化，离线可用。

播放器、音频资源及许可文件位于 debugger/player/，随 VSIX 和 CMake 安装目录打包。
它们不依赖用户的 node_modules 或 CDN。来源版本、下载完整性和文件 SHA256 记录在
player/vendor/SOURCE.json。此版本验证桌面 VS Code 本机运行；远程容器/SSH 端口转发尚未验收。

验证记录：build/validation/vscode-extension-report.json（真实 Webview + LLDB，含 F5、
Run、Ctrl+F5 和关闭面板清理），embedded-player.png、embedded-player-input-shift.png
（真实渲染/键盘输入）。测试用独立 VS Code 配置目录，不修改用户工作区源码。

0.1.7 修复高清画笔随窗口缩放反复采样而丢失笔迹：播放器为每种舞台尺寸选择稳定的
高清画笔纹理分辨率，受渲染器和 GPU 纹理上限约束；窗口缩放只改变呈现尺寸。
保持高清设置，不重新执行用户代码；可能比小窗口自适应纹理占用更多显存。
连续 300/1400/420/1000 像素窗口宽度验证后，纹理对象不变，恢复原尺寸截图逐像素一致。

0.1.8：播放器加载时显示简短状态（初始化、读取作品、加载造型、准备运行/连接调试器），
进入运行或暂停后隐藏，不新增控制按钮。关键同步加载前让浏览器先绘制状态；网络错误显示具体原因。
对应 Console 0.2.1 在输入等待期间绘制约 500 ms 闪烁下划线，由 flush 重绘可见区域。
