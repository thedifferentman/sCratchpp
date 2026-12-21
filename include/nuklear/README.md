# nuklear 0.1.0

面向 480×360 舞台的 Nuklear 即时模式 GUI 适配包。使用 Shapes 0.1.1 在独立 SB3 中绘制，推荐 TurboWarp 编译模式。包内含 [Nuklear 4.13.4](https://github.com/Immediate-Mode-UI/Nuklear/tree/915127a78a8e2695c6afcc3580697b4755a6cc83) 原版头文件及 [许可](LICENSE.nuklear)。DirectX 只用于仓库内的对照测试。

## 安装

将以下设置合并到项目的 `sCrpp.toml`。scrate 自动安装 Shapes。已有 `[shapes.font]` 时沿用原设置即可。

```toml
[dependencies]
nuklear = "0.1.0"

[shapes.font]
charset = "gb2312"
preset = "standard"
mode = "normal"
```

使用 scrate 0.2.1 或更新版本。首次使用默认字体，在 sCr++ 源码仓库根目录执行 `python -m pip install ".[shapes]"` 和 `python -m scrate_shapes.fetch_fonts`。字体缓存在本机，不随包下载。低精度设备出现串字时设 `mode = "compat"` 并重新构建。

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
    ui.style.button.border = 0;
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
- `nk_shapes::measure` 使用 Shapes 字宽，支持单行 UTF-8 标签，最长 255 字节。图集字符范围、字号和精度由项目的 `[shapes.font]` 配置决定。
- `nk_shapes::render` 清空画笔层并按队列顺序绘制。支持直线、填充矩形、填充圆角矩形、实心圆和椭圆、单行文字。适用于标签、无描边按钮、复选框和滑块。文字背景由控件绘制。
- 本版忽略裁剪命令，请让内容完整落在可见区内。描边矩形、图片和其他未接入的命令会使 `render` 返回 `false`。按钮和滑块请使用零边框。帧结束时由调用者执行 `nk_clear` 并主动让出执行时间。
