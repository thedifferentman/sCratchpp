# var：一格 Scratch 原生数值

MIT 许可，无其他包依赖。需要 sCr++ 的小端 64 位指针目标、C++17 和现有 Scratch 汇编接口。
本包不能由普通 Clang 编译成宿主机器程序；与其他 sCr++ 包一样，编译至 LLVM 后交给 scratch-llvm。

```toml
[dependencies]
var = "0.1.0"
```

```cpp
#include <var.hpp> // 也可以写 <var/var.hpp>
#include <vector>
using scratch::var;

int main() {
    var position = 0;
    const var speed = 0.25;
    for (int i = 0; i < 100; ++i) position += speed;
    std::vector<var> values{position, 1000000.5};
    return values[0].to_int(); // 25
}
```

`sizeof(var) == 1`、对齐为 1：每个对象占据虚拟内存的一个地址，对应的 `__scl_memory`
列表项保存完整 Scratch 原生数值，包含小数或超过 255 的数。对象不是一字节整数，
占位成员只用于提供地址。普通 C/C++ 对象仍采用原有的字节布局。

## 接口

- 默认构造为 0；从整数、float、double 构造；支持正常赋值。
- 独立值语义的复制/移动；移动保留源值。自赋值、自移动有效。
- `+ - * / %`、对应复合赋值、前后置 `++ --`、一元正负号。
- `== != < > <= >=`、显式 bool 转换、ADL `swap`。
- `to_int()` / 显式 int 转换；`to_double()` / 显式 double 转换。
- 原生数学：`scratch::abs/floor/ceil/round/sqrt/sin/cos/tan/asin/acos/atan/log/log10/exp/exp10`。
  也支持通过 ADL 调用，如 `sqrt(value)`。

数学、比较、余数、NaN 后续运算及取整遵循 **Scratch 积木语义**，不是完整 C++ 数值语义。
三角函数使用角度；`var(-7) % 3 == 2`；`round(var(-2.5)) == -2`。
不提供整数位宽溢出、精确大整数、位运算或字符串接口。整数超过 binary64 的精确范围时
可能舍入；也不将 bool 逻辑改成无短路的重载运算，普通 C++ `if/&&/||` 继续正常使用。

`to_int()` 沿用现有汇编桥接：向零截断后按 32 位回绕，NaN/无穷映射为 0。
与普通 C++ 越界 float-to-int 转换规则不同。`to_double()` 保留 binary64 数值、负零、
次正规数及无穷；NaN 规范化，不保留 payload。

## 生命周期与边界

局部、全局、数组、结构体字段、new/delete、递归、按值参数和返回都使用正常地址布局。
复制/移动使用自定义操作读取和写入完整列表项；类型刻意设为非 trivially copyable，
使 `std::vector` 扩容、插入、排序等通过对象操作搬运数值。

不要对 var 对象使用 memcpy/memmove/memset/memcmp、字节序列化、bit_cast 或读取对象的
unsigned char 表示；不要在普通字节缓冲区和 var 对象之间作表示转换。即使某个未经优化
的复制碰巧保留整格，LLVM 仍有权将字节操作改写。拷贝/移动本对象应使用 C++ 对象操作。
有效对象的初始化及边界由正常 C++ 生命周期约束，悬空指针/越界访问仍无效。

本包直接使用 sCr++ 的虚拟地址作为列表下标：数据地址上限为 200000，32 位桥接足够。
完整运行时 memory 检查不会插入到这些汇编访问中；不要把任意整数伪装成 var 指针。
当前限定同一主执行上下文；不承诺多个异步任务同时执行浮点导入辅助过程的安全性。

## 性能

var 之间的算术和数学直接使用原生列表项和 Scratch 运算；不走逐字节算术或 SoftFloat。
地址传递、C++ 循环/调用和跨类型转换仍有成本。float/double 导入在共享辅助函数中按
IEEE 字节解码，以 2 的幂缩放；普通 C++ double 导出使用编译器已有桥接。

建议把反复使用的小数常量在循环外构造成 var，并在计算完成后再转回普通 C++ 数值。
每一步都写 `.to_double()` 会把后续计算重新带回普通 LLVM 浮点路径。

`tests/var_test.py` 验证 O0/O2/O3（禁用可选复制省略）、34 项检查及 binary64 边界值，
在原版 Scratch VM 和 TurboWarp 编译模式运行。性能基准见仓库 `benchmark/var_benchmark.py`；
微基准结果只代表对应负载，不是所有程序的性能保证。
