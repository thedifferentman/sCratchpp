# Release 体积优化与等价函数合并

日期：2026-09-20。Windows x64，Clang / LLVM 22.1.8，SDK ABI 2。

## 当时的构建参数

下文记录原始测试环境。当前 scrate 的 Release 源码参数已改为 `-Oz -fno-slp-vectorize`，详见 [scrate 构建文档](SCRATE.md)。

scrate Release 保留源码阶段 Clang `-O2`，最终链接改为
`--passes "default<Oz>,mergefunc" --whole-program`。
保留前后 internalize/globaldce 裁剪以及浮点运行时延迟链接时的入口保留规则。
没有开启 fast-math 或改变数值精度，SDK 自身仍按现有配置构建。
直接使用 scratch-llvm CLI 时仍由调用者显式选择 --passes。

Debug 继续使用 `-O0 -g -fstandalone-debug` 和源码映射，不运行 Release 流水线。
本机已更新 `build/install-stdlib/` 及 pip 安装的 scrate，模板 tasks/launch 无需修改。
其他用户升级时也应同时更新编译器和已安装的 scrate。

## 模板实测

模板仍为读取两个整数并输出和，未修改 template/src/main.cpp。

| 最终 LLVM 流水线 | 积木数 |
| --- | ---: |
| default<O2> | 251158 |
| default<Os> | 225308 |
| default<Oz> | 212099 |
| default<Oz>,mergefunc | 199611 |

通过已安装工具重新构建得到 **199611 块**，减少 51547 块，约 20.5%。
完整 SB3 为 53631922 字节，包含资源与许可。各程序的缩减比例和速度仍取决于负载。

## 兼容性修复

新的优化组合会把部分浮点位模式判断变成 `llvm.is.fpclass`，暴露了此前后端的支持缺口。
现在按 IEEE 位模式生成整数分类检查，支持 float/double 标量和固定向量，不调用
SoftFloat，不改变 NaN 位模式。依据 [LLVM LangRef](https://llvm.org/docs/LangRef.html#llvm-is-fpclass-intrinsic)。

测试覆盖十种分类、正负 signaling/quiet NaN、正负零、正常数、次正规数、无穷、
空/全掩码及向量共用标量掩码。保留对其他未支持浮点格式的诊断。

新增 merge_function_identity：两个函数体相同但地址需要可区分，通过 volatile
函数指针读取和间接调用验证合并后的身份及结果，没有粗暴合并函数 ID。

E2E 新增 --passes / --whole-program，覆盖流水线时保留 -- 后的程序实参。
编译诊断负例保持原流水线，避免优化合法删除它们针对的操作。新增 CTest e2e-size
固定验证 Release 配置，原有 e2e 保留。

## 验证结果

- **64/64 IR 用例**：53 个运行用例在 Scratch 和 TW 编译模式均通过，11 个诊断负例通过。
- **21/21 标准库用例**：内存、容器、new/delete、生命周期和错误路径，双 VM 通过。
- **iostream 30 项综合检查**：格式化、解析、边界值、locale、输入状态及退出刷新，双 VM
  通过；缺失终端提供者仍给出明确诊断。
- **scrate 包流水线**：预编译包、源码注册表、Release/Debug、离线锁定、无依赖及本地
  依赖项目均通过双 VM。
- **var 34 项检查**：源码 O2 加新流水线，双 VM 通过。
- 当前模板通过已安装 scrate 构建后，以真实键盘事件输入 `17 25`，TW 和原版 Scratch
  的控制台均输出 `42`，正常结束；未修改模板 main.cpp。
- fpclass 用例在不启用 LLVM 优化的情况下也单独通过双 VM。
- 9 组构建模式、工具、前端调试及调试协议 CTest 通过；未重新执行 GUI LLDB 联调。

iostream 综合用例本次 TW 约 4.0 秒、Scratch 约 139.8 秒；历史 O2 记录约为
5.8 秒/213.7 秒。不是严格控制条件下的重复基准，仅作观察，不承诺倍率。

报告位于 build/validation/size-pipeline/，包括 e2e-final、stdlib、iostream、scrate、
var、fpclass-unoptimized 子目录及实际模板构建的 template.json；产物和日志不入库。
