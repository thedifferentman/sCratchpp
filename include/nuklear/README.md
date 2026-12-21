# nuklear 0.1.2

面向 sCr++ 舞台的 Nuklear 即时模式 GUI 适配包。使用 Shapes 0.1.3 在独立 SB3 中绘制，推荐 TurboWarp 编译模式。包内含 [Nuklear 4.13.4](https://github.com/Immediate-Mode-UI/Nuklear/tree/915127a78a8e2695c6afcc3580697b4755a6cc83) 原版头文件及 [许可](LICENSE.nuklear)。DirectX 只用于仓库内的对照测试。

## 安装

将以下设置合并到项目的 `sCrpp.toml`。scrate 自动安装 Shapes。已有 `[shapes.font]` 时沿用原设置即可。

```toml
[dependencies]
nuklear = "0.1.2"

[shapes]
clipping = "discard" # 或 "turbowarp"

[shapes.font]
charset = "gb2312"
preset = "standard"
mode = "normal"
```

使用 scrate 0.2.5 或更新版本。首次使用默认字体，在 sCr++ 源码仓库根目录执行 `python -m pip install ".[shapes]"` 和 `python -m scrate_shapes.fetch_fonts`。字体缓存在本机，不随包下载。低精度设备出现串字时设 `mode = "compat"` 并重新构建。

## 示例

把以下代码放在项目的 `src/main.cpp`，在项目根目录执行 `scrate install` 和 `scrate build --locked`，然后打开 `build/project.sb3`。

```cpp
#include <nuklear/nuklear.hpp>

static nk_context ui;
alignas(16) static unsigned char arena[16384];

int main() {
    scratch::shapes::init();
    nk_user_font font{};
    font.height = 16;
    font.width = nk_shapes::measure;
    if (!nk_init_fixed(&ui, arena, sizeof arena, &font)) return 1;
    bool active = false;
    for (;;) {
        nk_shapes::input(ui, nk_shapes::pointer());
        if (nk_begin(&ui, "demo", nk_rect(0, 0, 480, 360), NK_WINDOW_NO_SCROLLBAR)) {
            nk_layout_row_dynamic(&ui, 42, 1);
            if (nk_button_label(&ui, "切换状态")) active = !active;
            nk_label(&ui, active ? "已开启" : "已关闭", NK_TEXT_CENTERED);
        }
        nk_end(&ui);
        if (!nk_shapes::render(ui)) return 2;
        nk_clear(&ui);
        asm volatile("looks_thinkforsecs MESSAGE=\"\" SECS=0" : : : "memory");
    }
}
```

## 适配范围

- 只在负责界面的一个翻译单元中包含 `<nuklear/nuklear.hpp>`。它已设置 `NK_IMPLEMENTATION` 和 `NK_PRIVATE`，无需另行定义或提前包含 `nuklear.h`。
- `nk_shapes::pointer()` 读取鼠标位置和左键，转换到左上角原点。每轮先调用 `nk_shapes::input`。本版未接入键盘、滚轮或输入法。
- `nk_shapes::measure` 按给定的 UTF-8 字节范围测宽，无需复制或追加结束符。文字使用项目的 `[shapes.font]` 字图，背景由控件绘制。
- `nk_shapes::render` 清空画笔层并按队列顺序绘制。支持直线、三次贝塞尔曲线、开放折线，以及矩形、圆角矩形、圆、椭圆、三角形、多边形和扇形的描边与填充。扇形和 Nuklear 顶点后端一样包含两条半径。路径描边采用圆头画笔，半透明接点可能加深。
- `NK_COMMAND_SCISSOR` 使用 [Shapes 的 clipping 选项](../shapes/README.md#裁剪)。`discard` 按整条路径判断越界，`turbowarp` 保留裁剪框内的像素。
- `nk_push_custom` 回调的首参是仅回调期间有效的 `nk_shapes::Canvas *`，其 `clip` 记录最近的裁剪命令。回调接收 Nuklear 左上角坐标，可直接调用 Shapes，结束时自动恢复父框。依赖 `nk_draw_list` 的回调需要改写。
- 四角渐变矩形 `NK_COMMAND_RECT_MULTI_COLOR` 暂缺，影响内置拾色器。遇到未支持的命令、未配置图片或无效图片编号，`render` 会继续绘制余下命令，最终返回 `false`。帧结束时由调用者执行 `nk_clear` 并主动让出执行时间。

## 图片与图集

在项目清单中添加 `[[shapes.images]]` 和 `file = "atlas.png"`，按声明顺序从 0 编号。使用整数句柄和白色调制色，仅 Alpha 生效。下面的代码在 `nk_begin` 成功后绘制一张 128×64 图集中的 32×32 图标。

```cpp
auto *canvas = nk_window_get_canvas(&ui);
auto icon = nk_subimage_id(0, 128, 64, nk_rect(32, 0, 32, 32));
nk_draw_image(canvas, nk_rect(20, 20, 48, 48), &icon, nk_rgba(255, 255, 255, 220));
```

整图用 `nk_image_id(0)`。九宫格用带图集尺寸和源矩形的 `nk_sub9slice_id` 配合 `nk_draw_nine_slice`。子图和九宫格需要 `clipping = "turbowarp"`。默认 `discard` 只保留完整图像，跳过需要截取的部分。非等比缩放沿用 Shapes 的鱼眼近似，拉伸较大时可能采到邻图。
