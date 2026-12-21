# Shapes 0.1.1

sCr++ 的单角色绘图库。绘制、字形寻址和图片变换全部在独立 SB3 中执行。只在构建时需要 scrate 的 Shapes 生成器。无需 Console、PTE、独立 Triangle、浏览器扩展或外部绘图服务。

## 快速开始

字体模式和普通画笔寻址需要 scrate 0.2.1 或更新版本。在仓库根目录运行 `python -m pip install .` 更新 scrate。以下路径适用于仓库的 `examples/shapes`，其他项目按自己的清单位置调整。给已有清单合并相应的配置。

```toml
[dependencies]
shapes = { path = "../../include/shapes", version = "0.1.1" }

[turbowarp]
high_quality_pen = true
offscreen_sprites = true
remove_limits = true
```

```cpp
#include <shapes/shapes.hpp>
using namespace scratch::shapes;

int main() {
    init();
    round_rect(-144, -80, 288, 160, 18, 0x183454);
    circle(-65, 0, 44, 0x46bcf0);
    triangle(-62, -48, 72, -34, 36, 56, {0xffb34b, 170});
}
```

在项目目录执行 `scrate build`。打开 `build/project.sb3` 或执行 `scrate run --local --no-build`。推荐 TurboWarp 编译模式。单独打印文字时可以关闭上面的三个高级选项。其他几何和图片功能仍可能受原版 Scratch 的画笔粗细、角色大小和移动范围限制。

## 坐标、状态和颜色

- 舞台中心是原点，右和上为正方向，坐标及尺寸取整数，角度以度为单位，逆时针为正。内部切分、投影、缩放和位移保留 Scratch 数值精度。
- 调用 `init()` 隐藏角色、抬笔、清屏、重置特效和旋转方式，在 480×360 舞台上用 11 次颜色侦测校准画笔宽度，适用 480～2048 个物理像素。之后固定倍率。已知宽度时直接调用 `init(960)` 等。其他舞台尺寸需要传实际画笔宽度，省略时按 1 倍处理。改变窗口大小后如需重新校准，可再次初始化并重画。
- `clear()` 抬笔并清空整个画笔层，保留倍率。所有函数共享 Program 的位置、方向、大小、造型、特效和笔状态，不恢复先前状态。库内不启动异步任务，不主动交出线程。交互程序可在每帧末思考空白 0 秒。
- `Color` 接受 `0xRRGGBB` 或 `{0xRRGGBB, alpha}`，alpha 取 0 到 255，默认 255，零表示跳过。画笔直接设色。纯色图章使用色相、亮度和虚像，必要时加一层白色底章。完整覆盖处按目标 Alpha 合成，边缘会受重复采样影响。

## 接口

所有图形均可传最后一列中的参数。可选参数在表中写出默认值。完整声明见 [shapes.hpp](include/shapes/shapes.hpp)。

| 函数 | 参数 | 实现 |
| --- | --- | --- |
| `line` | x1, y1, x2, y2, width, color, flat=false | 默认圆头画笔，透明落笔抑制起点叠色。平头使用两个三角形 |
| `rect` | x, y, w, h, color, triangles=false | 左下角定位。不透明时逐层描框或两个三角形，半透明时按二次幂长宽比贪心切条 |
| `round_rect` | x, y, w, h, radius, color | 逐层半径缩为 1/4，截到指定半径。半透明使用两端加中段，半径限制在短边的一半以内 |
| `circle` | x, y, radius, color | 圆心定位，一次粗笔落点 |
| `ellipse` | x, y, rx, ry, color, degrees=0 | 圆心定位，两条半轴之和控制缩放，比例分档选 SVG |
| `triangle` | ax, ay, bx, by, cx, cy, color | 不透明沿内心收缩描八层，半透明用自适应切片和内心外扩补缝 |
| `polygon` | points, count, color | 传入 `Point{x,y}` 数组。简单多边形耳切，自交时按顶点和交点高度分带，按奇偶规则配对并拆成三角形 |
| `bezier` | a, b, c, d, width, color, geometric=true | 四个 Point 给出三次曲线的起点、控制点和终点。自适应前向差分，可增加弦上投影和距离判据 |
| `text` | x, y, em, utf8, color | 左边缘和垂直中心，返回单行文字前进宽度 |
| `text_width` | em, utf8 | 与 text 共用排版逻辑，只测量 |
| `image` | id, x, y, w, h, alpha=255, degrees=0 | 中心定位，图片编号从零开始 |

包含头文件前可定义 `SHAPES_FLAT_LINES`、`SHAPES_TRIANGLE_RECTS`、`SHAPES_GEOMETRIC_BEZIER` 为 0 或 1，分别改变三个默认值。调用时仍能逐次覆盖。

可选的造型精度设置如下。默认几何造型共 280 个，包括 28 个三角形、10 个矩形、33 个端盖和 209 个椭圆造型。另有 2 个校准造型。所有项目共用同一套算法，不按照调用次数生成变体。

```toml
[shapes.geometry]
ellipse_levels = 208 # 64, 128, 208
round_rect_levels = 33 # 33, 81
```

半透明三角形每半边最多切 10 层，剩余高度不超过 0.25 个舞台单位时停止。当两次连续切分都沿同一条边时，两片合并成一个不等腰三角形。镜像造型共用同一计算过程。按倍率和不透明度做有限外扩，仍可能有细微明暗接缝。透明曲线拐角或自交处会叠色。复杂多边形的交点数量可能很大，仍受 Scratch 列表容量约束。暂不提供裁剪区和曲线填充。

## 可选文字

在仓库根目录执行 `python -m pip install ".[shapes]"` 安装 Pillow、NumPy 和 fontTools。首次准备默认字体时执行 `python -m scrate_shapes.fetch_fonts`，校验后存入 `~/.cache/scrate/fonts`。环境变量 `SCRATE_FONT_DIR` 可更改缓存位置。构建不会联网取字体。示例见仓库的 `examples/shapes-text`。

```toml
[shapes.font]
charset = "gb2312"
preset = "standard"
mode = "normal" # normal 或 compat
# files = ["fonts/main.otf", "fonts/fallback.ttf"]
```

完整省略该表就不生成任何字体资源。启用后默认 `utf8` 和 `standard`。两种字符集均接收 UTF-8 C 字符串。GB2312 只限制可用字形。utf8 取 BMP 内 Unicode 类别不以 C 开头的字符，覆盖一至三字节可见字符。四字节字符、无效输入和缺字使用替代字符。缺字清单位于 `build/generated/shapes/missing.txt`。不做自动换行、复杂文字塑形、组合标记定位或双向排版。超出字格的个别字形可能被截断。

两种模式都支持普通画笔、高清画笔和原版 Scratch VM。切换模式后重新执行 `scrate build` 即可，无需清缓存或修改 C++ 代码。

- `normal` 为默认模式，交错网格最大 120×120，适合大多数硬件渲染器。关闭高清画笔时也优先用这一档。
- `compat` 将网格限制到 15×15，每页最多 225 个字。适用于 SwiftShader 等低精度渲染器，出现串字、字形混杂时可以选用。造型更多，优先搭配 GB2312。

两种模式共用偏心旋转中心，通过微调大小和方向选字。普通画笔按实际 480×360 的画笔网格打印，在窗口中放大舞台不会增加文字分辨率。使用 `init()` 在启动时校准即可。手动传参时传画笔纹理宽度，例如普通画笔使用 `init(480)`。

按逻辑 em 乘画笔倍率选最近的物理字号，恰好在中间时取较大档。测宽用同一档字宽。图集由矢量字体逐档光栅化。下表只计字体造型，页数依次为 GB2312 和 UTF-8。

| 预设 | 物理 em 档位 | normal 页数 | compat 页数 |
| --- | --- | ---: | ---: |
| minimal | 12, 18, 24 | 3 / 12 | 102 / 738 |
| light | 9, 12, 16, 18, 24 | 5 / 20 | 170 / 1230 |
| standard | 9, 12, 16, 18, 24, 32 | 6 / 25 | 204 / 1476 |
| hd | 9, 12, 16, 18, 24, 32, 36, 48 | 9 / 43 | 272 / 1968 |

页数按本机字体和 Unicode 16 字符表计算。较大图集建议先确认设备显存，单张 4096² RGBA 纹理约 64 MiB。默认使用 [思源黑体 SC Regular](https://github.com/adobe-fonts/source-han-sans)，utf8 模式再按顺序用 [GoNotoCurrent Regular 与 GoNotoAncient](https://github.com/satbyy/go-noto-universal/releases/tag/v7.0) 补字。三者的字体元数据标明 SIL OFL 1.1。字体文件不随包分发。自定义 files 时路径相对项目根目录，靠前的字体优先。

## 可选图片

```toml
[[shapes.images]]
file = "logo.svg"

[[shapes.images]]
file = "assets/star.png"
```

裸文件名从 resources 目录读取，含目录的路径相对项目根目录。每张图片占用两个造型。等比缩放保留原图，非等比用偏心副本和鱼眼特效近似，均支持旋转和透明度。极端比例、过大的视口可能导致弯曲或图像缺失。无 RGB 调制。
