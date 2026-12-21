# 普通画笔与原版 Scratch 文字寻址

Shapes 0.1.1 和 scrate 0.2.1 的回归测试。仅 direct 和 autodirect 两个历史对照在测试进程内还原旧定位和造型中心。其余文字示例直接使用正式生成器的 normal 和 compat 模式。展示项目使用标准预设和 GB2312 字库，关闭高清画笔、移除限制、允许角色移出舞台三个选项。运行器的 hq 对照组单独开启高清渲染。原版组使用本地 Scratch VM 5.0.300、scratch-render 2.2.84 和 scratch-storage 6.2.1，加载完整 SB3，未修改解释器和渲染器。实验未经过 Scratch 网站上传、项目编辑和重新保存流程。

## 原理

[原版 Drawable.updatePosition](https://github.com/scratchfoundation/scratch-render/blob/develop/src/Drawable.js) 和 [TurboWarp 的非高清分支](https://github.com/TurboWarp/scratch-render/blob/develop/src/Drawable.js) 会将位置取整。位图经缩放和旋转得到的造型中心仍然可以是小数。原版 [RenderedTarget](https://github.com/scratchfoundation/scratch-vm/blob/develop/src/sprites/rendered-target.js) 调整大小时根据当前造型进行限幅，切换造型时保留已有大小。校准时先在色条上设 60% 大小，再切换到小黑点，否则黑点会被限制到 100%，本机将 480 误读成 1545。

设每行交错 k 个字，源位图边长 N，当前画笔倍率 Q。以物理像素为单位，目标字心 (X,Y) 已取整。字形列和行从零计，舞台 y 向上。令 D = 8192，并把造型的旋转中心设为源像素坐标 (N/2 − kD, N/2)。不增加 PNG 留白。

```text
m = (k - 1) / 2
dx = (m - column) / k
dy = (row - m) / k
x = (X - D) / Q
y = Y / Q
size_percent = 200 * hypot(D + dx, dy) / (D * k * Q)
direction_degrees = 90 - atan2(dy, D + dx) * 180 / pi
```

Scratch 的 atan 已经返回度数。先切换造型并设置方向和大小，再移动并图章。普通画笔 Q=1，运动积木传入整数。旋转和缩放使字心落在 (X+dx,Y+dy)。字心外的像素仍有少量形变。距离中心 r 像素处的位移误差在理想几何下是 r·hypot(dx,dy)/D。若字格边长 n=N/k，最坏情况小于 n/(2D)。这里 N≤4096，理想误差小于 1/(4k)，而最近邻采样的半个纹素界限是 1/(2k)。D 太大则单精度矩阵平移抵消时会损失有效位数。该推导未包括 GPU 光栅化、舞台围栏及角色尺寸限幅。

## 测量

Edge、RTX 5070 Ti Laptop。标准预设 9、12、16、18、24、32，Q=1。独立网格项目直接输入槽位，从画笔帧缓冲读出每个字格每个像素的 Alpha，与 PNG 原始交错位置对照。只验证已有槽位的解交错，不代表所有字符都有字形，也不验证所有字符串排版。

| 字库 | 字体造型 | 每个运行器的槽位测试 | 普通 TurboWarp 不一致 | 原版 VM 不一致 |
| --- | ---: | ---: | ---: | ---: |
| GB2312 | 6 | 45,246 | 0 | 0 |
| UTF-8 BMP | 25 | 331,686 | 0 | 0 |

另一个端到端项目从 C++ 字符串解码到实际绘制，共 344 次文字图章。硬件端普通画笔和原版 VM 的白底 RGB 读回与 480×360 高清参照完全相同。普通画笔将显示尺寸增至 960×720 仍使用 480×360 画笔。高清 1.5× 和 2× 的样例也与对应旧寻址结果一致。

| 端到端项目 | 积木 | 热运行中位耗时 |
| --- | ---: | ---: |
| direct 原寻址，TurboWarp 高清 1× | 2265 | 2.3 ms |
| lever 正常模式，TurboWarp 普通画笔 | 2282 | 2.4 ms |
| compat 兼容模式，TurboWarp 普通画笔 | 2282 | 2.6 ms |

表中三个项目的画笔宽度固定为 480，计时从绿旗开始到 GPU 同步读回。首次按项目依次独立预热 11 次、测量 31 次，中位数分别为 3.1、4.9、2.8 ms。正常模式单轮超过 1.5 倍，样本在 2.5～9.3 ms 之间波动。为控制不同时段负载差异，`--compare` 在同一页面加载三个项目，每帧轮换执行顺序，预热 21 轮，取 93 轮中位数。表中为这次交错测量结果。检查程序使用 compare.json 对两种模式分别检查 1.5 倍阈值。各项目独立计时仍保存在对应目录下。原版 VM 单独测得正常模式 57.7 ms，按步连续执行，不含等帧间隔。

SwiftShader 上 k=87 时两种寻址都串字。12 和 32 像素两档下 k=16 分别有 20 和 40 个槽位出现不同像素。降至 k=15 后，SwiftShader 原版 VM 完整 GB2312 标准预设 45,246 次检测通过。造型数升至 204，autosafe 的文字样例与独显参照的最大通道差为 2/255。

## 复测

在仓库根目录执行，需已准备 Shapes 默认字体、tests 的 npm 依赖和 Edge。用 PW 环境变量指定 playwright-core 路径，若 Node 可以直接解析则无需设置。scratch-render 只解包到本地 build 目录。

```powershell
New-Item -ItemType Directory -Force build/font-compat
Push-Location build/font-compat
npm pack scratch-render@2.2.84 --ignore-scripts
tar -xf scratch-render-2.2.84.tgz
Pop-Location
python benchmark/font-compat/build.py direct lever compat auto autodirect autosafe sweep bmp small safe
$env:BENCH = '1'
node benchmark/font-compat/run.cjs direct/hq lever/tw compat/tw lever/scratch direct/scratch auto/tw auto/scratch
Remove-Item Env:BENCH
node benchmark/font-compat/run.cjs --compare
node benchmark/font-compat/run.cjs direct/tw sweep/tw sweep/scratch bmp/tw bmp/scratch
$env:SCALE = '2'
node benchmark/font-compat/run.cjs auto/tw auto/hq autodirect/hq
$env:SCALE = '1.5'
node benchmark/font-compat/run.cjs auto/hq autodirect/hq
Remove-Item Env:SCALE
$env:SW = '1'
node benchmark/font-compat/run.cjs small/scratch safe/scratch autosafe/scratch autosafe/tw lever/scratch direct/hq
Remove-Item Env:SW
python benchmark/font-compat/check.py
```

可直接打开 build/font-compat/auto/build/project.sb3 和 build/font-compat/autosafe/build/project.sb3。两者均使用启动校准，可在各自项目目录调用 scrate build 重建。
