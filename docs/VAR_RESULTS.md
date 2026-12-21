# var 0.1.0 实现、验证与发布

日期：2026-09-20。宿主：Windows x64，Clang 22.1.8，SDK ABI 2。

## 实现

独立 MIT scrate 包 `include/var/`，没有包依赖或字体资源，包含 `<var.hpp>` /
`<var/var.hpp>`。类型为 `scratch::var`，sizeof 和 alignof 均为 1。

占位成员只预留地址，完整数值存储于相同地址的 `__scl_memory` 项。
非平凡复制/移动通过 volatile 汇编和 memory clobber 搬运完整项；算术和数学直接
操作列表项。double 导入使用共享 IEEE binary64 解码过程，导出复用现有汇编输出桥接。
不修改编译器，也不改变普通 LLVM 字节内存指令的语义。

这是显式选择的目标扩展，不是普通 C++ 字节对象表示。不能使用 memcpy、memcmp、
字节序列化等操作；不提供并发安全保证。NaN、余数、比较、角度和取整采用 Scratch
语义。完整边界见 [包说明](../include/var/README.md)。

## 正确性

`ctest --test-dir build/clang -R '^var-library$' --output-on-failure` 通过，约 77 秒。
内部完成 O0/O2/O3 三种 Clang 优化及相应 LLVM 优化；禁用可选复制省略以验证实际复制。
每种产物均在原版 Scratch VM 和 TurboWarp VM 执行，TW 确认实际创建 compiled thread。
六次运行均正常结束，exit_code 为 0。

34 个失败编号覆盖：

- 默认初始化、超字节范围数值、小数、复制/移动、自赋值、自移动、算术与比较；
- 原生数学函数、显式转换、32 位无符号整数、64 位整数和 float 输入；
- 混合结构体相邻字节、数组地址步长、vector 扩容/复制/插入/删除/排序、new/delete；
- 递归、按值参数/返回、全局构造；
- 13 个 binary64 位模式往返：正负零、次正规数、最大次正规数、最小正规数、
  最大有限数、普通小数、正负无穷、规范 NaN；以及原生除零和一元负号。

完整报告：`build/clang/test-output/var/report.json`。

## 微基准

`benchmark/native_var.cpp` 对 var 和普通 double 执行相同的 2048 次加 0.25。
循环次数从 volatile 汇编获取，避免整段常量求值；步长在循环外初始化。
使用 O2 和 whole-program 裁剪；两种产物均返回 512。

| 表示 | 积木数 | 原版 VM 耗时 | TW 耗时（扣除线程编译） |
| --- | ---: | ---: | ---: |
| var | 1457 | 82.67 ms | 9.15 ms |
| 普通 double / SoftFloat | 9626 | 2574.26 ms | 112.83 ms |

这一次测量中积木数减少约 85%，执行时间约快 31 倍/12 倍。
结果只代表该累加负载，包含初始化、地址及循环控制等成本；不是多次统计的稳定性能保证，
也不能外推到纯整数或频繁跨类型转换的程序。

复现命令：

```sh
python benchmark/var_benchmark.py --compiler /path/to/scratch-llvm --clang /path/to/clang++ --sdk /path/to/stdlib
```

完整报告：`build/validation/var-benchmark/report.json`，包含加载、线程编译及执行计时。

## 线上发布与验收

- 注册表：[var 0.1.0 索引](https://scrate.shapy.cn/index/var/0.1.0.json)。
- 下载：[var-0.1.0.zip](https://scrate.shapy.cn/packages/var/0.1.0/var-0.1.0.zip)。
- 包大小：6501 字节，包含头文件、桥接源文件、清单、说明和 MIT LICENSE。
- SHA-256：`53417902a495b3115468bf90ed72e3c4f47f53487f57a868a783eae2bf9bef69`。

在仓库外创建独立临时工程，只声明 `var = "0.1.0"`；使用空缓存从默认公网注册表
下载并校验，再通过 scrate 完成构建。线上包运行同一套 34 项检查，原版 Scratch 和 TW
均通过。随后 `scrate install --offline --locked` 成功，锁文件没有本地路径依赖。
浏览器确认包目录显示 5 个包、var 卡片、版本索引及相同 SHA-256。

线上报告：`build/validation/var-online/report.json`。没有覆盖其他已发布版本，
没有修改用户的模板 main.cpp，也没有提交或推送 Git。
