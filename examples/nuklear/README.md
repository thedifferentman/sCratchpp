# Nuklear 与 Shapes 交互实验

在 [日食模拟](include/panel.hpp) 中拖动滑块的圆形手柄改变月球位置，点击复选框切换日冕，点击“移到中心”让月球和太阳对齐。界面与输入都在独立 SB3 内执行。推荐使用 TurboWarp 编译模式，舞台为 480×360。

## 构建和运行

从仓库根目录执行以下命令。需要已配置的 sCr++ 工具链、scrate 0.2.5 或更新版本及其 Shapes 字体依赖。首次构建前需要准备字体，已准备过可跳过前两行。

```sh
python -m pip install ".[shapes]"
python -m scrate_shapes.fetch_fonts
cd examples/nuklear
scrate build --locked
scrate run --local --no-build
```

也可直接在 TurboWarp 中打开 `build/project.sb3`。示例引用仓库内的 Nuklear 0.1.2 和传递依赖 Shapes 0.1.3。字体使用 GB2312、standard、normal，出现串字时可按 [Shapes 说明](../../include/shapes/README.md) 切换 compat 并重新构建。

## 适配范围

示例关闭了“角色可穿过边缘”和“移除其他限制”。使用 scrate 0.2.2 的 [Shapes 定位实现](../../docs/SCRATE.md#shapes-在原版-scratch-上的定位) 后，SB3 共 37,986 块。原版 Scratch VM 下已验证首屏、复选框、拖动滑块和居中按钮。普通画笔受原版笔宽限制，复选框边缘等处可能与开启全部高级选项时略有差异。

- [适配头文件](../../include/nuklear/include/nuklear/nuklear.hpp) 在一个 C++ 翻译单元中引入[原版 Nuklear 4.13.4](../../include/nuklear/include/nuklear/nuklear.h)。使用 `NK_PRIVATE`、固定的 16 KiB 内存池和自定义字体回调。未启用顶点缓冲、内置字体或外部窗口系统。
- 每次输入变化，程序向 Nuklear 传递鼠标位置和左键状态。Nuklear 处理布局、命中和控件状态。示意图也通过 Nuklear 画布提交。遍历命令时将左上角原点转换到 Scratch 舞台中心，再调用 Shapes。每次循环末尾思考空白 0 秒。
- [当前适配范围](../../include/nuklear/README.md#适配范围) 包括路径描边、扇形、图片与自定义绘制。测宽回调按字节范围直接读取 UTF-8，文字背景由控件绘制。图集子区域需要将 `[shapes]` 下的 `clipping` 改为 `"turbowarp"` 后执行 `scrate build`。未支持的命令使本示例以退出码 2 停止。
- 示例只轮询鼠标，未接入键盘、滚轮或输入框。两次轮询之间完成的短点击可能丢失。这个静态面板没有动画、按住连发或外部数据变化，因此指针状态不变时可以跳过整轮布局与重绘。增加这些功能时需将相关变化一起纳入刷新条件。

## 裁剪开销

下面是同一日食示例的本机对照。使用严格数值模式、480×360 普通画笔和 TurboWarp 编译模式，执行 [numeric.cjs](../../benchmark/nuklear/numeric.cjs)，预热 6 次后取 15 次拖动的中位数。两种配置在五个交互状态下与旧版逐像素一致。此示例主要测量正常界面开销，跨边界的图元另见[裁剪回归](../../benchmark/shapes/README.md#裁剪回归)。

| 版本 | 积木 | 拖动中位耗时 |
|---|---:|---:|
| Nuklear 0.1.0 + Shapes 0.1.1 | 37,986 | 28.1 ms |
| Nuklear 0.1.1 + Shapes 0.1.2，discard | 38,902 | 35.0 ms |
| Nuklear 0.1.1 + Shapes 0.1.2，turbowarp | 38,297 | 31.0 ms |

## 绘制命令扩展后的复测

同一套测试重新运行旧版与 Nuklear 0.1.2 + Shapes 0.1.3。两个模式的五种状态均为零像素差异。计时会受机器负载影响，比较同轮结果。示例未使用扇形和图集，数据反映新增命令分支对原有界面的开销。

| Shapes 裁剪 | 积木数变化 | 拖动中位耗时变化 |
|---|---:|---:|
| discard | 38,902 → 44,678 | 35.9 → 29.7 ms |
| turbowarp | 38,297 → 43,853 | 30.7 → 25.3 ms |

## Release 默认参数

使用 `-Oz -fno-slp-vectorize` 编译项目及源码依赖后，日食示例从 57,560 块降至 37,796 块，SB3 为 11,205,953 字节。未裁剪 Nuklear 功能。用 TurboWarp 编译模式在 960×720 下交替运行新旧两版，预热 28 次后取 55 次拖动和 41 次静止的中位数。拖动从 29.6 ms 变为 31.1 ms，静止均为 0.6 ms，五个状态的画面逐像素一致。

## 按需重绘基准

在仓库根目录运行，Node 需要能解析 `playwright-core`，也可用环境变量 `PW` 指定其路径。默认用 Edge。将环境变量 `SCALE` 设为 1 可改测普通画笔。

```sh
python benchmark/nuklear/build.py
node benchmark/nuklear/run.cjs
```

[构建脚本](../../benchmark/nuklear/build.py) 另生成一份始终重绘的同源基线。[测试脚本](../../benchmark/nuklear/run.cjs) 向 TurboWarp 编译模式的两份 SB3 投递同一组输入，检查关键像素与空闲图章数，并逐像素比较初始、关闭日冕、拖动、居中、再次拖动五种状态。截图及计时写在各自的 `build/` 目录。拖动预热 22 次，随后连续拖动和静止各取 41 次中位数。用 GPU 读回同步，计时包含一次 VM 步进，不含浏览器等待下一帧、加载和首次编译。

| 画笔 | 持续重绘，拖动 | 按需重绘，拖动 | 持续重绘，静止 | 按需重绘，静止 |
| --- | ---: | ---: | ---: | ---: |
| 普通 480×360 | 11.5 ms | 11.6 ms | 10.9 ms | 0.5 ms |
| 高清 960×720 | 12.7 ms | 11.5 ms | 11.7 ms | 0.4 ms |

上表记录原先 `-O2` 下的测试。本机两种分辨率下，按需版与持续版的五组画面均一致。按需版 57,560 块，11,836,204 字节。持续版 57,705 块，11,839,851 字节。当前收益主要在静止时，拖动耗时有波动。此处的数字包含编译器运行时、界面逻辑、Nuklear 和 Shapes。

## Direct3D 11 参照

在 Windows 上使用 clang-cl、Visual Studio C++ 工具和 Windows SDK 的 fxc。运行以下命令时位于仓库根目录，已执行上面的构建脚本。D3D11 只用于独立的 Windows 对照程序。SB3 仍只依赖 Shapes。

```powershell
python benchmark/nuklear/d3d11/build.py
$env:SCALE = "1"
node benchmark/nuklear/run.cjs
$env:SCALE = "2"
node benchmark/nuklear/run.cjs
python benchmark/nuklear/d3d11/compare.py
python benchmark/nuklear/glyphs.py
```

- 运行 `build/nuklear-d3d11/nuklear-d3d11.exe` 可交互操作，默认 960×720，加 `--1x` 使用 480×360。F2 切换圆形细分 22 / 96 段。需要本机思源黑体缓存。
- 打开 `build/nuklear-d3d11/compare.html` 对照五种状态，`metrics.json` 保存统计。程序先测试隐藏窗口的点击和切换，再读回硬件 D3D11 渲染目标。两端共用 [panel.hpp](include/panel.hpp)，Direct3D 端使用[同版本上游后端和着色器](../../third_party/nuklear/demo/d3d11/)，打开 Nuklear 的抗锯齿。两端的思源黑体按 em 和基线对齐，Direct3D 使用 Nuklear 的 stb 字形，Shapes 使用预生成的字图。96 段只改圆的细分参数。
- 全图任一 RGB 通道相差超过 8 的像素占比，五种状态取平均，普通画笔对应默认 22 段和 96 段分别为 2.23% 和 1.61%，高清为 1.49% 和 1.06%。背景占比较大，比例只衡量两端的接近程度。圆角、线帽和字形采样仍有差别。

## 文字中心

Nuklear 在 `nk_widget_text` 中先定好文字顶端。显示时应按 `t.y + t.height / 2` 换算到 Shapes 的垂直中心。`t.h` 是文字矩形高度，随控件布局变化。原先用它时，按钮和复选框的字偏上 4 个逻辑单位。对照脚本检查两处文字的位置。

打开 `build/nuklear-glyphs/glyphs.html` 可查看从透明画笔层读取的单字。脚本用 6 档字号各打印 10 个字符，核对每个字的 Alpha 与对应造型中的原始字格，并对 GB2312 的 6,763 个汉字统计字形上下界和墨量重心。外框按 Alpha 至少 64/255 计算，墨量重心按每个像素的 Alpha 加权。字形重心仅是视觉位置的一种近似。连续文字保留公共基线。
