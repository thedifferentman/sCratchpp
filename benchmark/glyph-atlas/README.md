# SVG 字形间隔实验

独立生成 sCr++ 项目，造型由本地字体转出的路径组成，无运行时字体或宿主服务依赖。实验使用微软雅黑常规体的第一个 face。仅在 build/glyph-atlas 下生成本地样本，仓库脚本不附带字体。STUDY_FONT 可指向含测试字符的其他字体。每个输入条目为字形序号、中心 x、中心 y、字号。用于比较渲染器开销，尚未实现文本解码、排版和字体回退。

需要 scrate、Python、fontTools、Pillow、NumPy、Edge 和 playwright-core。可将 PW 设为已有 playwright-core 的路径。在仓库根目录执行：

```powershell
python benchmark/glyph-atlas/build.py single single960 grid96 slim6big narrow-compact wall-single wall-narrow20
$env:SCALE = "2"
$env:REPEATS = "3"
node benchmark/glyph-atlas/run.cjs single single960 grid96 slim6big narrow-compact wall-single wall-narrow20
python benchmark/glyph-atlas/measure.py
```

两个生成和执行脚本都可省略项目名跑全组。grid24 和 wall-slim6 会在高质量模式产生大量纹理，建议先测试上面的子集。输出截图、运行记录按倍率分类。同名测试重跑时汇总脚本会读取目录内所有对应编号。

## 几何与纹理

舞台 480×360，按最小 em=12 设计。横向间隔 42 em，纵向间隔 32 em，前者为 504、后者为 384 个舞台单位。中心在舞台内且字形外伸不超过 1 em 时，最近的其他字形也在舞台外。边缘裁剪、旋转、改变舞台大小、超出字框的字形均需重新求界。SB3 开启高质量画笔、移除限制和允许角色移出舞台。相对第一个字形中心设置造型中心。横向第 c 列、纵向第 r 行的字形在字号 f 下将角色移至 (x−42cf, y+32rf)。

项目自带的 Scaffolding 在 SVGSkin.createMIP 中按整张 SVG 生成纹理。2048 是此版本额外向上放大纹理时的尺寸阈值，原始大图仍可生成 1 倍纹理。还要分别检查 WebGL 的纹理和视口限制。本机 MAX_TEXTURE_SIZE 为 16384，MAX_VIEWPORT_DIMS 为 32767×32767。关闭舞台围栏后，penStamp 使用整张造型的变换包围盒设定视口。以单列、高度留白合计 2 em 为例，n 个字的造型高度是 (2+32(n−1)) × 设计字号；请求视口高度约为 (2+32(n−1)) × 实际字号 × 画笔倍率。两项都要留余量，不能只看 SVG 文件大小。

## 测量口径

渲染使用仓库的 Edge Scaffolding，RTX 5070 Ti Laptop，TurboWarp 编译模式。加载计时包括内存 SB3 解包、加载项目和等待 SVG 图片就绪，排除浏览器启动与磁盘读取。热运行含绿旗、VM、绘制与同步读回像素；每次打开预热 7 帧，再测 17 帧取中位数，2 倍结果取三次页面运行的中位数。纹理列为已观察到的缓存层宽×高×4 字节之和，未计算浏览器解码、画布、驱动和其他副本，不是进程实测总显存。missing 是目标字框未发现足够深像素的数量；extra 是字框外相对参照新增的深色像素数，可能包括正常抗锯齿。diff 为红通道差异绝对值总和除以参照墨量。另统计 RGB 不同的像素数和视口变化。

| 960 字库，2 倍 | 造型 | 加载 ms | 热运行 ms | 纹理 MiB |
|---|---:|---:|---:|---:|
| single960，示例 83 次落章 | 960 | 949.6 | 1.7 | 3.64 |
| slim6big，6 字单列，设计 96 | 160 | 238.6 | 1.4 | 115.24 |
| narrow-compact，20 字单列 + 45 个大字独立造型 | 93 | 195.0 | 1.4 | 8.41 |
| wall-single，12 号全字库 | 960 | 940.7 | 4.0 | 8.44 |
| wall-narrow20，12 号全字库 | 48 | 157.1 | 2.9 | 80.42 |

narrow-compact 在编译时已知大字集合时适用。本次与单字参照 RGB 完全相同；wall-narrow20 与 wall-single 有 25 个像素不同。示例中的 12、16、24、32、48 是舞台 em，非排印点。单一 12×8 的 grid96 在 2 倍时出现 6 次视口调整、3 个目标位置缺字。没有在全部 Unicode、低端图形设备或其他播放器上验证。

## PNG 交错采样

`phase.py` 复用 wall-single 的项目结构和 960 次图章任务，替换造型及选字积木。不是正式库。以 12 舞台单位、2 倍画笔为例，使用 Pillow 在 28×28 方框内画 24 像素 em 的抗锯齿字形。按 32×32 交错存入 896×896 PNG。第 j 个字的像素 (u,v) 存在 (32u+j%32,32v+floor(j/32))。未使用的格子透明。PNG 的 bitmapResolution=2，造型中心在图像中心。

设 k 为交错宽度，q 为画笔实际每舞台单位像素数。将角色大小设为 200/(qk)%，将基准字心对齐画笔网格后，在 x 方向减去 (j%k−(k−1)/2)/(qk)，y 方向加上 (floor(j/k)−(k−1)/2)/(qk)。相邻输出像素正好跨 k 个纹素。靠最近邻选出指定余数类。测试舞台 480×360，居中，画笔宽高均为偶数。这个实验只绘制水平文字。

依赖 [BitmapSkin](https://github.com/TurboWarp/scratch-render/blob/develop/src/BitmapSkin.js) 继承 [Skin](https://github.com/TurboWarp/scratch-render/blob/develop/src/Skin.js) 的最近邻采样，以及 [Drawable](https://github.com/TurboWarp/scratch-render/blob/develop/src/Drawable.js) 在高质量时保留小数位置。[Scratch 原版](https://github.com/scratchfoundation/scratch-render/blob/develop/src/Drawable.js) 会将位置取整。TurboWarp 还需要允许超小角色。测试用的 Scaffolding 开启高质量画笔，倍率来自测试画布。项目自带播放器另有 pen-resolution.js，不能拿 CSS 显示尺寸直接代替画笔倍率。未实现运行时自动检测。PNG 直接旋转、改变倍率或放大同一交错造型可能串字。不同字号应分别预栅格化或回退 SVG。注意精度较低的移动 GPU 可能无法分辨 1/(qk) 的位移。

另一组 gridstep 使用 [pixelate 着色器](https://github.com/TurboWarp/scratch-render/blob/develop/src/shaders/sprite.frag) 将 UV 吸附至格心。每页 k 个字，n=28，步长 p=2k+(j+0.25)/n，像素化特效为 5p，大小 100/p%。将字形行放在网格行号 n 到 2n−1，纹素位置取 floor((i+0.5)p)。同一行相邻字采样间距大于 1，跨行偏移小于 2k，避免串字。留出 0.01 舞台单位的坐标偏移以确定边界取样方向。实际使用同一 SB3，在 1、2、2.5、3 倍下与按该规则重采样的 2 倍参考图完全一致。纹理浪费很大，且保持的是固定点阵分辨率。

复现命令沿用上文 PW，先生成 wall-single。运行 PNG 对照时请保留相应倍率的截图。

```powershell
python benchmark/glyph-atlas/phase.py
$env:SCALE='2'
$env:REPEATS='3'
node benchmark/glyph-atlas/run.cjs wall-phase32 wall-phase1 wall-phase8 wall-gridstep4 wall-gridstep8 wall-narrow20
$env:REPEATS='1'
foreach ($s in '1','2.5','3') {
    $env:SCALE=$s
    node benchmark/glyph-atlas/run.cjs wall-phase32-q$s wall-phase1-q$s wall-phase32 wall-phase1 wall-gridstep4 wall-gridstep8
}
$env:SCALE='4.266666666666667'
node benchmark/glyph-atlas/run.cjs wall-phase32-q4.26667 wall-phase1-q4.26667
python benchmark/glyph-atlas/check_phase.py
```

2 倍，同轮三次页面中位数，960 字全部绘制。PNG 基准使用相同的 Pillow 栅格，不能据此声称和 SVG 像素一致。其他倍率各一次，使用对应倍率生成的 PNG，均与各自独立 PNG 参照相同。直接拿 2 倍交错图用于 1、2.5、3 倍则分别有 89298、546961、784588 个 RGB 像素不同。

| 方案 | 字形造型 | 加载 ms | 热运行 ms | 纹理 MiB | 积木 |
|---|---:|---:|---:|---:|---:|
| SVG 单列 20 | 48 | 220.5 | 4.1 | 80.42 | 1319 |
| PNG 单字 | 960 | 268.6 | 4.2 | 2.87 | 1308 |
| PNG 交错 8×8 | 15 | 97.2 | 3.9 | 2.87 | 1308 |
| PNG 交错 32×32 | 1 | 106.2 | 3.6 | 3.06 | 1308 |
| PNG 像素化 4 | 240 | 215.8 | 4.5 | 96.44 | 1310 |
| PNG 像素化 8 | 120 | 319.7 | 4.2 | 191.63 | 1310 |

## 独立 SB3 通过双色条纹自校准

运行 phase.py 后在根目录执行下列命令，PW 与上文相同。calibrate.cjs 只设置测试窗口、观察结果。SB3 通过标准的画笔图章和碰到颜色获取宽度，未使用自定义扩展或宿主注入变量。

```powershell
python benchmark/glyph-atlas/calibrate.py
Remove-Item Env:DEMO -ErrorAction SilentlyContinue
node benchmark/glyph-atlas/calibrate.cjs
$env:DEMO='1'
node benchmark/glyph-atlas/calibrate.cjs
$env:SCALE='2'
$env:REPEATS='3'
node benchmark/glyph-atlas/run.cjs wall-phase32 cal-show cal-cached cal-only
```

校准阶段在清空画笔后盖一次红青相间的 1251×24 PNG，显示宽度为 420 舞台单位。再切到 2×2 PNG 探针，显示宽度 0.6 单位，只覆盖一个整数采样点。检测到红色读 1，否则读 0。每次查询都根据之前的结果选下一个 x，在 y=0 处读色。可见角色不可遮挡测量区域。结束后清空画笔，整个过程无需让出线程。cal-show 每次绿旗都校准一次。cal-cached 只在 q 为零时校准，供固定画笔倍率的连续绘制基准使用。变更画笔分辨率时应重新校准，脚本未实现自动监控。

[Silhouette.colorAtNearest](https://github.com/TurboWarp/scratch-render/blob/develop/src/Silhouette.js) 将归一化横坐标乘以 W−1 后向下取整。[penStamp](https://github.com/TurboWarp/scratch-render/blob/develop/src/RenderWebGL.js) 则按画笔质量倍率和整数视口投影，纹素采样在像素中心。对每个候选宽度 W 和探针位置 x，在构建时预测红青结果。每次优先选择能将候选集尽量均分且远离颜色边界的位置。根节点编号 1，读到 b 后转到 2×节点编号+b。11 轮后在同一张 4095 项的表中读出 W，再除以 480。编码为决策路径，和 W 的自然二进制位序不同。颜色侦测会触发 [PenSkin.updateSilhouette](https://github.com/TurboWarp/scratch-render/blob/develop/src/PenSkin.js) 整层回读，因此探针移动期间不再修改画笔。

在本机 Edge 的 TurboWarp 编译模式下，依次将同一实例的画笔宽度调为 480 至 2048 的所有整数，每次重新绿旗。cal-only 和 cal-show 各 1569 次均读对。cal-show 固定 24 个物理像素的 em，绘制 960 个字，比较中央 400×300 画笔像素的 alpha，全部与首轮相同。画布较小时外围字会裁掉。校准增加 21 块，演示还补偿视口原点在某些宽度的浮点取整误差。未解决固定舞台字号的多档字图选择。对超范围宽度、非默认舞台、强制 GPU 侦测、其他渲染器和低精度 GPU 均未作保证，二色表本身没有越界检测。

960×720 固定画笔，同轮三轮页面中位数。原固定倍率 3.7 ms，校准后复用 3.7 ms，每轮含校准 5.1 ms。单测校准含绿旗、清屏和同步为 2.6 ms。

## 无颜色侦测的缩放实验

先运行 calibrate.py 生成用于复用的空白舞台和点造型。执行以下两条命令，PW 设置同上。

```powershell
python benchmark/glyph-atlas/resize_probe.py
node benchmark/glyph-atlas/resize_probe.cjs
```

输出 build/glyph-atlas/resize-probe/project.sb3 和 results.json。实验用 14 个积木，探针每次检测后盖一次图章，让下一次检测发生在画笔层已有修改的情况下。测试脚本在同一个 TurboWarp 实例中调整显示宽度和渲染缓冲宽度，模拟鼠标事件，重新绿旗读取积木结果。16 步测试中没有 WebGL readPixels 调用。造型碰撞初次建立或更新轮廓时仍有 Canvas 2D getImageData 调用。

- 鼠标报告值 mx、my 在事件到达时转换。碰到鼠标 hit 则使用缓存的客户端坐标与当前 canvas.clientWidth、clientHeight 计算，取整后判断。初始 960×720、鼠标 (600,360)，舞台探针固定在 (60,0)。宽度改为 961 时命中消失，改为 959 时仍命中。新鼠标事件重新对齐后、仅改变像素倍率时都可能漏报。
- Edge 是 8×8 的左半实心 SVG，旋转中心 (4.2,4)，角色在原点。Dot 在原点判断碰撞。画布宽度从 960 增加到 961，最高纹理档从 2 升到 4，碰撞结果由真变假。缩回 960 时碰撞仍为假。造型的碰撞轮廓保留曾经生成的最大档，不能用作连续双向检测。
- 以上都只适合触发额外校准。测试依赖仓库内置的 Scaffolding。没有使用 debugger/player/pen-resolution.js 的固定画笔倍率策略。

## SVG 碰撞轮廓的有限复用和精确测量

先运行前节的 resize_probe.py。下列命令使用同一 PW 环境。生成的三个项目位于 build/glyph-atlas 下的 svg-rearm、svg-search、svg-adaptive 目录。实验在仓库自带的 Edge Scaffolding 上开启 TurboWarp 编译模式、高质量画笔及移除限制，逻辑舞台 480×360。检测用标准积木，测试脚本只调整画布尺寸、触发事件和观察结果。

```powershell
python benchmark/glyph-atlas/svg_rearm.py
node benchmark/glyph-atlas/svg_rearm.cjs
python benchmark/glyph-atlas/svg_search.py
node benchmark/glyph-atlas/svg_search.cjs --all
node benchmark/glyph-atlas/svg_search.cjs --reuse
python benchmark/glyph-atlas/svg_search.py --adaptive
node benchmark/glyph-atlas/svg_search.cjs --adaptive
```

在 [SVGSkin](https://github.com/TurboWarp/scratch-render/blob/5b4834d069f240ae8e10ae5488f0eb00722f05e8/src/SVGSkin.js) 中，更高档的纹理才会替换碰撞轮廓。resetMIPs 只由重新加载 SVG 或销毁皮肤触发。[RenderedTarget](https://github.com/TurboWarp/scratch-vm/blob/90fbe8a52105bedf798a7da04bc2eaea7dcf3a1e/src/sprites/rendered-target.js) 的克隆共用造型，销毁克隆只移除其 Drawable。切换造型、缩小到 1%、重新绿旗、创建和删除克隆共 33 轮，66 次碰撞使用相同 Skin，resetMIPs 和 WebGL readPixels 均为 0 次。

- svg-rearm 共 24 块。1×1 SVG 的左半不透明，右半透明。圆点探针在原点，SVG 中心在 (−0.2,0)。全虚像盖章后用角色碰撞读取。每档按 960、961、960 测三次，前十档的结果均为真、假、假。模拟空格键将造型大小翻倍，可使新档再次区分宽度。第十一档均为真，此时已到 2048 上限。
- svg-search 共 35 块。每轮二分使用一个独立 SVG 造型，逻辑上相同但通过不同的路径元素 ID 防止缓存合并。对整数中点 m，用大小 96000/(m+0.5)% 和横坐标 −192/(m+0.5)。画笔宽度 W 使纹理请求倍率为 2W/(m+0.5)。W≤m 时使用 1 或 2 倍轮廓，碰撞为真，W>m 时使用 4 倍，碰撞为假。在 480 到 2048 的全部 1569 个宽度下，每次重新加载项目、第一次绿旗均正确。中位 26.1 ms 含绿旗、编译和执行，不含项目解包和素材加载。--reuse 是负例，同一实例由 960 调到 961 时读为 962。
- svg-adaptive 共 46 块。用 11 项列表分别保存探针的缩放倍数。每次比较为假后，将对应倍数翻倍供下次使用。每个探针最多连续升档 10 次，实验保守限制为 10 次完整测量，之后返回 −1。相同项目每次重新绿旗，不重新加载，宽度依次为 960、961、960、959、1200、480、2048、1920、481、2048，全部正确。实测十次中位 10.6 ms。全程没有 WebGL readPixels。SVG 仍可能需要 Canvas 2D 像素读取，后期会生成大纹理，不适合作为逐帧变化检测。

这三项仅用于研究。启动冷测与前节缓存后的热测不可直接比较。没有在其他 GPU、标准 Scratch 或默认限制下验证。SVG 全虚像图章仍会标记画笔已改变，后续若调用颜色侦测仍可能整层回读。

## 合并逻辑字号与画笔倍率

仅研究，不改动展示项目。脚本从相邻的 scrpp-PrintEngine/tools/prepare.py 读取相同的 960 个汉字并使用它的字体栅格化函数。按 em 像素数 P = 逻辑字号 × 实际倍率 选最近的整数档，同一字形、字体、字重、颜色、栅格规则和锚点才可直接共享。当前展示项目内 10116 个字形记录按这个条件没有重复。实验中所有 960 字都支持全部 16 个整数逻辑字号 9..24，和当前展示项目的子集不同。

每个物理字号用一张 32×32 交错 PNG，单字方框边长为 2 ceil(0.56 P + 1)。对每个字号和 480..2048 的每个画笔整数宽度等权枚举，误差为 abs(实际选用的物理 em / 目标物理 em − 1)。从最大的 P 向下取整数组成档位，允许误差 max(0.5 像素, 目标物理 em × 相对容差)。查表只需以 ceil(2 P) 索引，半整数分界平局取低档。这是字号几何误差，不代表单个像素的色差。PNG 列为生成文件字节之和，不含 SB3 的二次压缩。RGBA 是未压缩纹理估算。

| 960 字全部支持 9..24 号 | 档数 | PNG MiB | RGBA MiB | 平均误差 | 最大误差 |
|---|---:|---:|---:|---:|---:|
| 16 × 9 未合并 | 144 | 151.05 | 1470.27 | 4.62% | 14.29% |
| 原九档合并完全相同的 em | 65 | 86.61 | 943.27 | 4.62% | 14.29% |
| 覆盖每个整数 em | 94 | 158.91 | 1900.89 | 0.73% | 5.19% |
| 3% | 47 | 52.79 | 557.23 | 1.23% | 5.19% |
| 5% | 30 | 29.89 | 311.41 | 2.15% | 5.19% |
| 7.5% | 20 | 19.21 | 199.92 | 3.35% | 7.46% |
| 10% | 14 | 14.08 | 150.28 | 4.57% | 10.00% |

首行按独立存储求和，工具链对字节相同的文件会按哈希去重，因而比较推荐第二行。仅覆盖原来 9 号字墙时，相同留白公式下原 9 档约 4.15 MiB，改为 10% 的 9 档约 3.64 MiB，改为 5% 的 19 档约 8.35 MiB。所有字扩展到 9..48 号时，5% 的档数为 37，大字号的纹理仍然昂贵。

em-auto 用同一张 36 像素字图，在 Q=2、3、4 时分别对应 18、12、9 号，300 字的中心截图 RGB 相同。em-shared 实测启动校准后按 9..24 号逐行显示，每行 16 个样本，五种倍率与 CPU 按选定字图合成的参考图相比，红通道绝对误差大于 1.5 的像素数均为零。SB3 1391 块、31031446 字节。绘制热测含启动校准，不能与纯绘字时间直接比较。

em_stamp.py 还测了整数抽取。若相邻输出像素相距 D×K 个纹素，D 为正整数，可以保持交错槽位。大小设为 200/(QKD)%，列 j 的水平偏移按物理像素为 (m−j)/(DK)，奇数 D 取 m=(K−1)/2，偶数 D 取 m=K−0.5，垂直方向取反。D=1,2,3,4 分别从 18,36,54,72 像素字图输出 18 像素。2 倍画笔，960 字，1343 块，三轮中位耗时分别为 3.4、3.3、3.0、3.6 ms。与 CPU 相同点采样匹配。以直接栅格化的 18 像素为参考，其他三种的红通道绝对差之和除以参考总墨量为 45.82%、62.43%、61.48%。误差包含提示、位置、抗锯齿变化，不能理解为缺字比例。

在仓库根目录复现，PW 同上。em-bank 缓存按物理字号命名，修改测试字体或尺寸规则后要换缓存目录。

```powershell
python benchmark/glyph-atlas/physical_em.py
python benchmark/glyph-atlas/em_stamp.py
python benchmark/glyph-atlas/em_shared.py
$env:SCALE='2'
$env:REPEATS='3'
node benchmark/glyph-atlas/run.cjs em-18-step1 em-36-step2 em-54-step3 em-72-step4
$env:REPEATS='1'
foreach ($s in 2,3,4) { $env:SCALE=$s; node benchmark/glyph-atlas/run.cjs em-auto }
foreach ($s in 1,2,2.5,3,4) { $env:SCALE=$s; node benchmark/glyph-atlas/run.cjs em-shared }
python benchmark/glyph-atlas/check_em.py
python benchmark/glyph-atlas/em_shared.py --check
```

## 整数倍抽样与多字号字图预优化

在同一字体、同一颜色、同一套 960 个汉字上比较 72、36、24、18、12、9 **物理像素**。最大字号取 72 是为了让 1、2、3、4、6、8 倍抽样都能整除。实验没有覆盖任意连续字号，也没有改动展示项目。需要本节上方的环境和 SciPy。根目录执行以下命令，PW 指向本机 playwright-core。

```powershell
$cases = 'native','raw','phase','mix','fit','hybrid'
python benchmark/glyph-atlas/stride_stamp.py @cases
$env:SCALE=2
$env:REPEATS=5
$ids = $cases | ForEach-Object { "stride-$_" }
node benchmark/glyph-atlas/run.cjs @ids
python benchmark/glyph-atlas/stride_stamp.py --check @cases
node benchmark/glyph-atlas/stride_report.cjs
```

结果在 build/glyph-atlas/2x/stride.html 和 stride-comparison.png。网页的下拉菜单可切换真实截图，各字号按整倍数最近邻放大。生成的各个 stride-*/build/project.sb3 固定按 960×720 画笔定位，不包含启动校准。所有方案都用同一段绘字逻辑、每字一次图章，字图用 PNG 索引色保存，索引即 8 位 alpha。

### 采样与优化

每个字独立计算。交错间距 K、整数步长 D、横向槽位 j、目标采样起点 r。在居中的方形字格内，目标横坐标 i 读取源横坐标 Di+r。设 m=K(D/2−r)−0.5，图章大小为 200/(QKD)%，在已对齐物理像素的中心上水平加 (m−j)/(QKD) 个舞台单位。纵轴偏移方向相反。每档的两个起点、造型、K、槽位偏移均放入表中。

- raw 从 72 像素按原有居中规则取点。phase 在 64 个等距样本上独立搜索每档起点，检查全部 960 个字的边界。72 像素字图整体上移 2 像素，定位时补偿，为 18 像素字形下缘留出空间。
- mix 对所有采到同一源像素的目标 alpha 求加权均值，权重为 D²，抵消小字号的采样点数减少。固定起点时，这给出加权平方误差最小值。依次移除一档再选代价最低的起点，最多扫六轮。这种搜索不保证全局最优。72 像素本身读取所有源像素，因此所有档都无损的必要条件是每个共享点的目标值都相同。实际字形的边缘覆盖率与字体微调无法满足这一条件。
- fit 把 72、36、24、18 合并到一张 31×31 交错图中。小于 72 的三档用以实际采样点为中心的 D×D 面积平均值和原生字形按 67% 与 33% 混合，再求权重均值。对相邻像素改变量之差施加平方惩罚，系数 0.65，投影 Jacobi 迭代 12 次。量化前限制源像素改变量不超过 62/255，最后量化到 32 级。9、12 两档采用独立原生字形，共用第二张 44×44 交错图，分配不同槽位。以上系数为实验取值。
- hybrid 只使用面积平均作为小档目标，不限幅，9、12 分开存储。另有 guard 调高原图权重，pair 与 split 测试分组，soft、clean、mild 测试邻域限幅，area、blend、balanced 测试面积与原生字形的其他权衡。可单独运行 python benchmark/glyph-atlas/stride.py 加方案名比较生成数据。

### 结果

每档对 SB3 中 960 个字的 alpha 与原生参考逐像素比较。下表为绝对差总和除以参考 alpha 总和的百分比，包含位置、粗细和抗锯齿变化。笔画移位会同时贡献多出的和缺失的墨量，故可能高于 100%。

| 物理像素 | raw | phase | mix | fit | hybrid |
|---:|---:|---:|---:|---:|---:|
| 72 | 0 | 0 | 13.52 | 9.24 | 8.29 |
| 36 | 28.42 | 28.42 | 7.80 | 23.90 | 28.70 |
| 24 | 48.90 | 36.81 | 7.77 | 25.29 | 30.40 |
| 18 | 61.48 | 42.30 | 3.78 | 29.15 | 35.77 |
| 12 | 68.05 | 61.42 | 1.65 | 0 | 0 |
| 9 | 111.82 | 74.18 | 1.79 | 0 | 0 |

以原生 alpha≥130 的像素中输出 alpha≤25 的比例衡量明显丢墨。按从大到小的顺序，raw 为 0、7.51、17.02、17.26、22.48、53.91%，mix 为 0.79、0、0.03、0、0、0%，fit 为 0、0.24、0.08、0.01、0、0%。该指标不体现轮廓外多余的墨点。mix 在 72 像素可见点状噪声，fit 缓解了这个问题，代价是中档灰度和笔画位置与原生的差异增大。

同一页按字号从大到小分别绘制 20、60、90、160、300、330 个不同汉字。Edge、RTX 5070 Ti Laptop、TurboWarp 编译模式、HQ 画笔 Q=2，每轮热身 7 次取随后 17 次的中位数，再取五轮中位数。包括绿旗、绘制和同步读回，不含项目加载。全部 1412 积木，检查每页截图相对 CPU 采样的红通道误差，超过 1.5 的像素数都为零。fit 的 9、12 像素区域和 native 截图 RGB 完全相同。

| 方案 | 字图数 | SB3 字节 | 纹理估算 MiB | 毫秒 |
|---|---:|---:|---:|---:|
| native | 6 | 2803751 | 40.03 | 4.1 |
| raw | 1 | 1558117 | 25.87 | 3.6 |
| phase | 1 | 1558271 | 25.87 | 3.6 |
| mix | 1 | 2258748 | 25.87 | 3.7 |
| fit | 2 | 2441596 | 27.76 | 3.7 |
| hybrid | 3 | 2394759 | 27.52 | 3.7 |

早期 K=32、D=8 时，9 像素一档在这台机器上出现相邻字串位，mix 页有 17063 个像素超出容差。K=31 后上述页面通过。这个观察与亚像素定位精度有关，不能据此推断所有设备或所有画笔宽度都存在同一安全上限。fit 最大 KD 为 124，mix 为 248。纹理估算按纹理像素数乘四，并非进程显存实测。体积和性能仅适用于这组整数倍字号与字集。

## 字图单页容量

capacity.py 复用 stride_stamp.py 的列表和绘字循环，将画笔固定为 1920×1440，扫描 GB2312 的 6763 个汉字。参数 KxD 表示交错边长与抽样步长。在仓库根目录运行，PW 配置同上。

```powershell
$cases = '83x1','117x1','48x4','60x4','61x4','62x4','64x4','28x8','29x8','30x8','31x8','32x8'
python benchmark/glyph-atlas/capacity.py @cases
$env:SCALE=4
$env:REPEATS=1
$ids = $cases | ForEach-Object { "cap-$_" }
node benchmark/glyph-atlas/run.cjs @ids
python benchmark/glyph-atlas/capacity.py --check @cases
```

测试 12 像素直接抽取，117×117 同页另加 9 像素。小字每格源边长 16，显示间距 14，参考图按图章顺序合成越过字距边界的抗锯齿像素。D=4、8 用 72 像素原始字形，每格源边长 84，起点与上节 fit、mix 对应。测试只检查读到的像素与 CPU 点采样是否一致，未对这批大字做多字号画质优化。使用同一台机器与上节渲染设置，SB3 各 1412 块。

| D | K | 实际测试字形数 | 与预期不符的字格数 |
|---|---|---|---|
| 1 | 83、117 | 6763、13526 | 0、0 |
| 4 | 48、60、61、62、64 | 2304、3600、3721、3844、4096 | 0、0、8、43、2956 |
| 8 | 28、29、30、31、32 | 784、841、900、961、1024 | 0、0、1、13、769 |

4 倍画笔比上节 2 倍画笔暴露出更多串位。K×D 接近 256 时对渲染精度特别敏感，不能用单页测试值证明全平台上限。48×48 大字图边长 4032，纹理约 62 MiB。60×60 大字图边长 5040，纹理约 97 MiB。117×117 小字图边长 1872，纹理约 13.37 MiB。增加单页容量可以减少造型数，对固定字集的总像素量帮助有限。

## 单字体 BMP 预算

用 [GNU Unifont 基础字库](https://unifoundry.com/unifont/index.html) 的 Plane 0 HEX 文件测算。只统计字图，不附带字体。根目录执行以下命令可在内存中对全部字形编码 PNG。

```powershell
$hex = 'build/glyph-atlas/unifont-18.0.02.hex.gz'
Invoke-WebRequest 'https://unifoundry.com/pub/unifont/unifont-18.0.02/font-builds/unifont-18.0.02.hex.gz' -OutFile $hex
python benchmark/glyph-atlas/bmp_budget.py $hex
```

[Unicode 的 UTF-8 定义](https://www.unicode.org/versions/Unicode17.0.0/core-spec/chapter-3/#G7404) 中，至多三字节可表示 63488 个标量值，排除代理码位。该版本 HEX 有 57086 条记录，按原始点阵和宽度去重为 56248 种。半宽字放入左半格，实际排版保留原有宽度。建议用码位表映射到连续编号，各尺寸共用编号，通过除法和取模定位页和槽。控制符按排版规则处理，未定义的私用字符等共用缺字标记。组合、双向排版、上下文变形需另外处理。

| 物理 em 像素 | K | 每页字形数 | 纹理边长 | 页数 | PNG MiB | RGBA MiB |
|---|---:|---:|---:|---:|---:|---:|
| 9 | 120 | 14400 | 1200 | 4 | 1.788 | 21.97 |
| 12 | 120 | 14400 | 1440 | 4 | 1.918 | 31.64 |
| 16 | 120 | 14400 | 1920 | 4 | 1.229 | 56.25 |
| 24 | 120 | 14400 | 2880 | 4 | 3.882 | 126.56 |
| 32、16 | 100 | 10000 | 3200 | 6 | 3.079 | 234.38 |
| 36、18 | 100 | 10000 | 3600 | 6 | 11.791 | 296.63 |
| 48、24、16 | 64 | 4096 | 3072 | 14 | 8.594 | 504.00 |
| 72、36、24、18 | 48 | 2304 | 3456 | 25 | 26.397 | 1139.06 |

每行可独立选配，不能把已有共享档再重复计入。9 像素留一行一列透明边，其余使用紧密方格。每档由 16 像素源点阵面积重采样得到，合并时用居中整数步长和 D² 加权均值。已检查 32/16 的全部 16 像素样本等于原始点阵。这是体积实验，尚未对全套字图运行 TurboWarp，未对混合字号做画质调优。PNG 为 8 位索引色加透明度的实际编码长度，RGBA 为全部造型按每像素 4 字节展开的估计，不含画笔、索引表和运行时分配。实际 SB3 体积和峰值内存需另外测量。前节另测 K=120、D=1 的 13526 个字形，1920×1440 帧内未出现错误像素。

## 像素化、旋涡与鱼眼联合寻址

这组实验只用原生 SB3 特效和图章。每个槽位使用一组旋涡角度和鱼眼强度。生成 PNG 时把字形像素散布在该组参数会读到的纹素上，运行时按相同参数抽取。所有字共用固定的 26×26 像素化网格，中间 18×18 用于字形。样本采用思源黑体简体中文版常规体 2.005，按 6 倍超采样后做面积平均，单色透明 PNG。前 960 字沿用 wall()，其余从 GB2312 汉字中去重补入。本实验没有接入字体回退和文本排版。

### 几何与精度

依照仓库播放器的 sprite.frag 顺序，先把 UV 吸附至网格中心，再应用旋涡和鱼眼。令 x、y 为以纹理中心为原点、半边长为单位的坐标，r 是到中心的距离。半径小于 1 时，旋涡把点旋转 w(1−r)² 度，鱼眼将半径改为 r^(1+e/100)。外围采样点仍要检查，必须读到透明。运行时纹理边长为 W，bitmapResolution 为 2，像素化特效值为 5W/26，目标物理字号为 P，画笔倍率为 Q，角色大小百分数为 200×26×P/(18×Q×W)。绘字循环只读两项参数，设两项特效，移动并盖一次图章。每页相同布局均可复用参数表。

离线搜索用四分之一转对称性降低开销。候选地址与之前的地址相交时，只接受两边都必须透明的情况。先按数学公式计算，再用本机 SwiftShader 测得的旋涡坐标追加一套位置，两套位置都保留 ±0.004 纹素的容差。导出前检查全部网格点。只按公式生成的早期版本在 SwiftShader 上出现大量错点。非二次幂 2816 纹理也曾因取样舍入出现错点。最终仅测 2048 和 4096。其他 GPU、低精度浮点、其他播放器版本仍需验证。

### 复现

在仓库根目录运行。需要相邻的 scrpp-PrintEngine 示例、scrate、Python、NumPy、Pillow、fontTools、Node、Edge、playwright-core 和 g++。PW 按本机安装位置设置。将 [SourceHanSansSC-Regular.otf](https://github.com/adobe-fonts/source-han-sans/tree/release/OTF/SimplifiedChinese) 放到 build/glyph-atlas/font-check/，本地测试文件 SHA256 为 F1D8611151880C6C336AABEAC4640EF434FA13CBFBF1FFE82D0A71B2A5637256。仓库不附带字体。参数搜索使用 TDM-GCC 的 std::shuffle，其他标准库的候选顺序可能不同。搜索目标是已验证的容量，尚未求理论上限。

```powershell
$bench = 'benchmark/glyph-atlas'
$out = 'build/glyph-atlas/polar'
node "$bench/polar_rotation.cjs"
g++ -std=c++17 -O3 "$bench/polar_search.cpp" -o "$out/search.exe"
& "$out/search.exe" 2048 600 15000000 | Set-Content -Encoding ascii "$out/small2048.txt"
& "$out/search.exe" 4096 2200 15000000 | Set-Content -Encoding ascii "$out/small4096.txt"
python "$bench/polar.py" 2048
python "$bench/polar.py" 4096
python "$bench/polar_stamp.py" 2048 20
python "$bench/polar_stamp.py" 4096 16 18 20
python "$bench/polar_stamp.py" --native 16 18 20
node "$bench/polar_sweep.cjs"
$env:SCALE=2
$env:REPEATS=5
node "$bench/run.cjs" polar-native-20 polar-native-18 polar-native-16 polar-4096-20 polar-4096-18 polar-4096-16
python "$bench/polar_stamp.py" 4096 --check 16 18 20
node "$bench/polar_report.cjs"
```

### 结果

| 造型边长 | 字形数 | PNG 字节 | 纹理估算 MiB | SB3 字节，20 px | 积木数 |
|---:|---:|---:|---:|---:|---:|
| 2048 | 600 | 287373 | 16 | 341238 | 1335 |
| 4096 | 2200 | 1093111 | 64 | 1155319 | 1335 |

固定 960×720、Q=2、TurboWarp 编译模式。SB3 绿旗默认绘制前 600 或 960 个字，标定与调参工具仅在生成和测试时使用。polar_sweep.cjs 在外部测试中改动同一列表的前三项，依次给出物理字号、像素偏移和首个旋涡参数的列表索引。对每档选择离最近邻边界较远的偏移，分批覆盖所有槽位。16 至 20 每隔 0.1 共 41 档，在 RTX 5070 Ti Laptop 的 ANGLE D3D11 以及 ANGLE SwiftShader 各检查 114800 个字格。与 CPU 最近邻预期比较，红通道绝对误差超过 1.5 的像素为零。该结果只验证寻址与取样，不等于各档与矢量轮廓独立栅格化一致。

同样的 960 个字、相同排列和画笔倍率，独显预热 7 帧后取 17 次中位数，再取 5 轮中位数。对照每档用独立原生 PNG，1412 块。新方案用同一张 2200 槽造型。两者比的是各自绘制循环的整体耗时，含绿旗与同步读回，排除加载。下表的 L1 为与原生档截图的红通道绝对差之和除以原生总墨量。明显丢墨为原生红通道墨量至少 121 的像素中，实际墨量至多 23 的占比。

| 物理 px | 原生 ms | 复用 18 px 字图 ms | L1 | 明显丢墨 |
|---:|---:|---:|---:|---:|
| 16 | 3.5 | 4.0 | 37.10% | 0.66% |
| 18 | 3.5 | 4.1 | 0 | 0 |
| 20 | 3.4 | 3.9 | 39.18% | 0.72% |

对比图在 build/glyph-atlas/2x/polar.png。18 px 原尺寸与原生档逐像素相同。放大和缩小可见笔画粗细变化。单档 56000 个等尺寸字形预计需要 94 张 2048 造型或 26 张 4096 造型，RGBA 展开约 1504 或 1664 MiB。该推算不含额外缓存，也没有验证其他文字能否放进 18×18 字格。
