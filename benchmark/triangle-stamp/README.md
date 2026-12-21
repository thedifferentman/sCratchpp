# 等腰三角形图章实验

本目录独立于正式 Triangle 库。项目输出在 build/stamp 下。pen 使用原版八轮画笔，stamp 每半边最多切十次，adaptive 在剩余高度不超过 0.25 舞台单位时提前停止。三个项目共用同一组坐标。图章版只验证固定蓝色，舞台背景为白色，设定虚像效果后连续绘制六个三角形。编号 64、128、192、255 表示不透明度字节。

## 复现

从仓库根目录运行。需要 PATH 中的 scrate、Python 3、NumPy、Pillow、Node.js、Playwright Core 和 Edge。PW 可指向已有 playwright-core 模块的绝对路径。未指定时使用 Node 模块解析。

```powershell
python benchmark/triangle-stamp/build.py
$env:SCALE = '2'
node benchmark/triangle-stamp/run.cjs
python benchmark/triangle-stamp/measure.py
$env:SCALE = '1'
node benchmark/triangle-stamp/run.cjs pen-128 stamp-128 adaptive-128 pen-128-x16 stamp-128-x16 adaptive-128-x16
python benchmark/triangle-stamp/measure.py
```

开启 TurboWarp 编译、高质量画笔和移除限制，使用仓库内置 Scaffolding。SCALE 是舞台展示倍率，截图来自浏览器。单批项目用于截图，x16 项目用于计时，每次绿旗清屏一次，在同一帧重复绘制 16 批相同坐标。计时包含绿旗、虚拟机、绘制和 WebGL 同步读回一个像素，不含加载或首次编译。预热 11 次后取 21 次中位数。样本输出到各倍率目录。CPU 列是同步前的墙钟时间。

截图按像素中心到各边的有向距离划分区域。内部统计剔除距外轮廓不足一个舞台单位的像素，保留内部接缝。对白底 #2355ee 利用红通道 (255-R)/220 估算有效不透明度，误差含颜色量化。积分面积偏差包括外边缘，也会受到重复叠色影响。

## 本机记录

RTX 5070 Ti Laptop，Edge WebGL，960×720，目标不透明度 128/255。

| 方法 | 每六图图章数 | SB3 积木 | 96 图中位耗时 | 内部平均绝对误差（百分点） |
|---|---:|---:|---:|---:|
| pen | 0 | 3905 | 1.8 ms | 33.613 |
| stamp | 84 | 2226 | 3.9 ms | 0.381 |
| adaptive | 62 | 2258 | 3.5 ms | 0.381 |

480×360 下三者中位耗时分别为 1.8、4.1、3.7 ms。提前停止版仍超过 1.5 倍性能门槛。原版画笔按每笔传入同一不透明度，重复叠色，不能视为等画质基线。积木为整个项目计数，原库同时带颜色和定点缩放参数，图章项目省去了动态颜色和定点接口。极细小图形、其他色彩及设备上的结果需要另测。

## 半透明图章接缝

两片覆盖率分别为 c 和 1−c，目标不透明度为 a。正常叠加得到 a−a²c(1−c)，所以即使几何上无缝，边缘也可能偏浅。实际 SVG 还受到光栅化、纹理分辨率与插值的影响。

seam.py 生成原自适应图章 orig 和修正版本 legs。两者均从列表取坐标，复用同一分解循环。列表头四项为不透明度字节、画笔倍率 Q、重复批数和三角形数，之后每六项是一组三角形坐标。独立示例预设 Q=2，测试程序由外部填入实际倍率。

- 第一级造型的两条直角边沿纹理坐标轴放置，落章时回转 45°。其余造型将底边放在 16 的整数倍坐标上。画布宽高对齐到 64 的倍数，减少纹理降采样时的截断。
- 在绘制前以每片的内心为中心略微放大，让各边外移相等距离。经验偏移为 a / (10−6.8a) 个物理像素，换算到舞台坐标再除以 Q。第一级乘 0.75，避免对齐后的直角边过度叠色。等腰边长增量限制为 1.25 个物理像素，限制生效时顶点偏移同比例缩减。
- 后续分解仍使用原始顶点，不累积偏移。外轮廓也会略微外移。深色点、极细尖角误差和小块接缝仍可能存在。

~~~powershell
python benchmark/triangle-stamp/seam.py
$env:SCALE = '2,1,1.5,4'
node benchmark/triangle-stamp/seam.cjs
$env:SW = '1'
$env:SCALE = '2'
node benchmark/triangle-stamp/seam.cjs
Remove-Item Env:SW
python benchmark/triangle-stamp/seam_check.py
node benchmark/triangle-stamp/seam_report.cjs
~~~

输出见 build/stamp/seams/results 下的 metrics.csv 和 compare.png。直接读取画笔层 Alpha。separate 为六个独立三角形，joined 为四组各由两个三角形拼成的凸四边形。排除距外轮廓不足 2 个物理像素的点，edge 统计距共边不超过 1.5 个物理像素的内部区域。MAE 单位为不透明度百分点，light、dark 分别统计比目标浅或深超过 5 个百分点的像素，spill 统计在轮廓外超过 1 个像素且 Alpha 字节大于 10 的像素。

| 不透明度 128/255，共边 MAE | orig | legs |
|---|---:|---:|
| RTX 5070 Ti Laptop 1× | 3.513 | 1.232 |
| 1.5× | 2.916 | 1.222 |
| 2× | 3.027 | 1.299 |
| 4× | 3.450 | 1.763 |
| SwiftShader 2× | 3.164 | 1.264 |

独显 2× 下 joined 的偏浅像素从 5694 降到 1381，偏深像素从 720 增到 1162。独立三角形和四边形的内部 MAE 分别从 0.194 降至 0.111、从 0.266 降至 0.139。均用 10 个 SVG，六个三角形均盖 62 次。两个独立 SB3 分别为 1613 和 1706 块。编译模式下同一帧重复 16 批，预热 11 次后取 21 次绿旗至同步读回中位数，96 个三角形从 4.9 ms 增至 5.4 ms。此处仅比较两种自适应图章，和上方展开六次 C++ 调用的基准输入路径不同。
