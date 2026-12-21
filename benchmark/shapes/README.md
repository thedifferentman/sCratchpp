# Shapes 集成测试

## 裁剪回归

在仓库根目录执行 `python benchmark/shapes/clipping.py`，再执行 `node benchmark/shapes/clipping.cjs`。依赖与下方测试一致。两个产物使用同一份 C++，分别选择 `discard` 和 `turbowarp`。脚本核对扩展声明，并以无裁剪帧为基准，在 1× 和 2× 画笔下逐像素检查完整、部分越界、空框与解除裁剪四种状态。最后两帧通过 Nuklear 验证只越界一个像素、刚好贴边、恢复父框、整条描边丢弃、图集截取、九宫格、回调和长文本测宽。含测试代码的快速模式产物分别为 43,387 和 41,850 块。

扇形用半径 30 的正向、反向直角和 270° 大扇形检查方向、两条半径和内部填充。反向直角使用白色、Alpha 128 和黑色背景，排除距边界 2 个舞台单位内的像素后，以红通道相对 128 的平均绝对误差衡量拼缝。单次本机对照中，直接将所有弧点连到圆心的误差为 16.64（1×）与 5.82（2×）。先画跨度约 90° 以内的三角形，再逐层二分弓形，误差降至 4.08 和 0.88。同一组弧点下三角形数量不变，分层循环增加约 66 块。

性能对照使用 `node benchmark/nuklear/numeric.cjs 旧版.sb3 默认版.sb3 扩展版.sb3`。三份产物均来自日食示例，比较预热后的滑块拖动中位时间和五个交互状态的像素。

## 图形与文字

以下命令在仓库根目录执行。需要当前仓库的 scrate、Shapes 可选 Python 依赖、本机字体缓存和 Edge。通过 PW 指定 playwright-core 的模块路径，已在 Node 搜索路径上时可省略。运行器加载仓库内的 TurboWarp Scaffolding，要求编译模式，直接读取 WebGL 画笔缓冲区。

```powershell
python tests/test_shapes.py
Push-Location examples/shapes-text
scrate build --offline
Pop-Location
python benchmark/shapes/build.py
$env:SCALE = '2'
node benchmark/shapes/run.cjs build/shapes/img/build/project.sb3 build/shapes/coverage/build/project.sb3 build/shapes/paired/build/project.sb3 build/shapes/single/build/project.sb3 examples/shapes-text/build/project.sb3
python benchmark/shapes/check.py
```

检查覆盖颜色、透明度、落笔起点、凹多边形、自交、退化参数、文字、SVG、PNG、旋转和鱼眼。四组拼接四边形与六个独立三角形复用 triangle-stamp 的内部及共边掩码。目标不透明度 128/255，2 倍倍率，实测内部绝对误差均值分别为 0.114 和 0.091 个百分点。距共边 1.5 个物理像素内且距外沿至少 2 个像素的区域为 1.206 个百分点。

## 角色移动和缩放限制

先按[普通画笔测试](../font-compat/README.md#复测)准备 tests 的 npm 依赖和 `build/font-compat/package/dist/web/scratch-render.js`。在仓库根目录执行以下命令。

```powershell
python benchmark/shapes/build.py fence
$env:SCALE = '1'
node benchmark/shapes/fence.cjs
$env:SCALE = '4'
node benchmark/shapes/fence.cjs
$env:SCALE = '2'
$env:BENCH = '1'
node benchmark/shapes/fence.cjs
Remove-Item Env:BENCH
Remove-Item Env:SCALE
```

默认测试 `build/shapes/fence/build/project.sb3`。第一、第二个可选参数分别是待测 SB3 和旧版无限制基线 SB3。TurboWarp 使用编译模式，保持相同的画笔粗细限制，分别关闭和开启位置及大小限制。1 倍测试还在原版 Scratch VM 5.0.300 和 scratch-render 2.2.84 中运行同一项目。记录实际画笔点、线的坐标和图章的造型、位置、大小、方向，精确到小数点后六位。比较画笔层回读，若图章视口裁切引起取样差异，额外在无限制一侧单独开启视口裁切进行归因。正式受限组保留原始渲染设置。

480×360 测试覆盖自动校准、跨舞台曲线、越界实心图形、透明切片、细矩形、偏心鱼眼图、贴边文字及极小字号。含校准在内共 183 次绘制。对照无限制定位，旧版在原版 VM 中有 87 次偏差，新版为 0。新版 1 倍原版 VM 与受限 TurboWarp 画笔层逐像素一致。1、2、4 倍下开启和关闭围栏的变换记录相同。鱼眼图章超出视口时，TurboWarp 的裁切设置会改变少量边缘像素，同一视口下结果一致。

以下为 scrate 0.2.1 无围栏和 0.2.2 开启围栏的 2 倍实测。每次同步 GPU，预热 21 次，取随后 41 次的中位数。

| 项目 | 积木数 | 旧版 ms | 新版 ms |
| --- | ---: | ---: | ---: |
| fence 综合越界 | 6,624 → 6,846 | 6.7 | 5.9 |
| opaque 不透明三角形 | 2,330 → 2,356 | 3.6 | 3.4 |
| alpha 透明三角形 | 2,914 → 2,955 | 13.3 | 11.1 |
| img 图片 | 3,196 → 3,325 | 2.1 | 2.5 |
| coverage 综合图形 | 6,837 → 6,967 | 2.6 | 2.6 |

## 三角形性能

```powershell
python -c "import sys; sys.path.insert(0,'benchmark/triangle-stamp'); from build import build; build('pen',255,16); build('adaptive',128,16)"
$env:BENCH = '1'
node benchmark/shapes/run.cjs build/stamp/pen-255-x16/build/project.sb3 build/shapes/opaque/build/project.sb3 build/stamp/adaptive-128-x16/build/project.sb3 build/shapes/axis/build/project.sb3 build/shapes/alpha/build/project.sb3
Remove-Item Env:BENCH
```

960×720 画笔，六图重复 16 次，每次绿旗运行到结束再同步读回。预热 21 次，记录 61 次中位耗时，详见各项目 build/project-2.json。Shapes 传入已知画笔宽度，排除仅在启动时执行的自动探测。不同 GPU 负载会影响绝对时间和比值。

| 96 个三角形 | 积木 | 图章 | 中位耗时 |
| --- | ---: | ---: | ---: |
| 旧 Triangle，不透明 | 3905 | 0 | 2.0 ms |
| Shapes，不透明 | 2333 | 0 | 2.2 ms |
| 旧自适应图章，固定色 #2355ee，Alpha 128 | 2258 | 992 | 4.3 ms |
| Shapes，动态色 #2355ee，Alpha 128 | 2917 | 1440 | 5.8 ms |
| Shapes，动态色 #0055ee，Alpha 128 | 2917 | 720 | 3.8 ms |

同色对照的耗时比为 1.10 和 1.35。单层颜色仅展示不同着色成本。旧版固定色无运行时调色或外扩补缝。双层着色首次实现每 96 图需要 1984 次盖章，通过合并相邻切片减少 27.4%。计数覆盖整个测试项目，整体库的固定造型仍会打包，未调用的代码可由 Release 链接优化移除。

合并条件在切片顶点 O、短边终点 P、长边终点 Q 上计算。第一次沿 OQ 切到 E，令 OE = OP。若 EQ ≥ PE，第二次仍沿 OQ 切到 F，令 EF = PE。两个三角形的并集恰好是 OPF。设 t 是第一个等腰三角形的底角，OF / OP = 1 + 2 cos(t)。每一层只需正反两个造型，最后一层不再合并。第一级贴齐直角边，后续级旋转 t/2 贴齐外边后在图章时逆转。补缝只修正绘制坐标，后续切分仍从精确的 F 继续。
