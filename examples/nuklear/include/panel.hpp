#pragma once

// Shared by the standalone SB3 and the native D3D11 reference.
namespace {
int offset = -30;
nk_bool halo = nk_true;

constexpr nk_color rgb(unsigned c) { return {nk_byte(c >> 16), nk_byte(c >> 8), nk_byte(c), 255}; }
constexpr auto ink = rgb(0xf3f6ff), muted = rgb(0xa8b6d4), gold = rgb(0xffbd60);
constexpr auto paper = rgb(0x141e34), sky = rgb(0x091126);

void theme(nk_style &s) {
    s.window.padding = nk_vec2(0, 0);
    s.window.spacing = nk_vec2(0, 0);
    s.window.fixed_background = nk_style_item_color(paper);
    s.text.color = ink;
    auto &b = s.button;
    b.border = 0;
    b.rounding = 10;
    b.normal = nk_style_item_color(gold);
    b.hover = nk_style_item_color(rgb(0xffd186));
    b.active = nk_style_item_color(rgb(0xf5a64a));
    b.text_normal = b.text_hover = b.text_active = sky;

    auto &c = s.checkbox;
    c.normal = c.active = nk_style_item_color(paper);
    c.hover = nk_style_item_color(rgb(0x425779));
    c.padding = nk_vec2(2, 2);
    c.spacing = 10;
    c.border = 1;
    c.border_color = gold;
    c.text_normal = c.text_hover = c.text_active = ink;
    c.cursor_normal = c.cursor_hover = nk_style_item_color(gold);

    auto &sld = s.slider;
    sld.border = 0;
    sld.rounding = 3;
    sld.bar_height = 6;
    sld.padding = nk_vec2(10, 0);
    sld.bar_normal = sld.bar_active = sld.bar_hover = rgb(0x425574);
    sld.bar_filled = gold;
    sld.cursor_size = nk_vec2(18, 18);
    sld.cursor_normal = nk_style_item_color(ink);
    sld.cursor_hover = sld.cursor_active = nk_style_item_color(gold);
}

void preview(nk_command_buffer *out) {
    nk_fill_rect(out, nk_rect(24, 60, 432, 166), 14, sky);
    constexpr int stars[][2] = {{54, 94},  {100, 178}, {383, 106}, {422, 184}, {64, 194},  {405, 87},
                                {86, 133}, {368, 151}, {134, 100}, {322, 202}, {136, 203}, {430, 127}};
    for (auto &pt : stars)
        nk_fill_circle(out, nk_rect(pt[0], pt[1], 2, 2), muted);
    nk_stroke_line(out, 68, 109, 76, 109, 1, muted);
    nk_stroke_line(out, 72, 105, 72, 113, 1, muted);
    nk_stroke_line(out, 398, 163, 406, 163, 1, muted);
    nk_stroke_line(out, 402, 159, 402, 167, 1, muted);
    if (halo) {
        nk_fill_circle(out, nk_rect(166, 69, 148, 148), rgb(0x352437));
        nk_fill_circle(out, nk_rect(174, 77, 132, 132), rgb(0x713a35));
        nk_fill_circle(out, nk_rect(180, 83, 120, 120), rgb(0xde6936));
    }
    nk_fill_circle(out, nk_rect(184, 87, 112, 112), gold);
    nk_fill_circle(out, nk_rect(190, 93, 100, 100), rgb(0xffebad));
    nk_fill_circle(out, nk_rect(188 + offset, 91, 104, 104), rgb(0x172342));
    nk_fill_circle(out, nk_rect(191 + offset, 94, 98, 98), rgb(0x111b33));
}

void panel(nk_context &ctx) {
    if (nk_begin(&ctx, "eclipse", nk_rect(0, 0, 480, 360), NK_WINDOW_NO_SCROLLBAR)) {
        nk_layout_space_begin(&ctx, NK_STATIC, 360, 6);
        nk_layout_space_push(&ctx, nk_rect(24, 14, 160, 30));
        nk_label(&ctx, "日食模拟", NK_TEXT_LEFT);
        nk_layout_space_push(&ctx, nk_rect(240, 14, 216, 30));
        nk_label_colored(&ctx, "Nuklear + Shapes", NK_TEXT_RIGHT, muted);
        nk_layout_space_push(&ctx, nk_rect(24, 240, 88, 32));
        nk_label(&ctx, "月球位置", NK_TEXT_LEFT);
        nk_layout_space_push(&ctx, nk_rect(24, 293, 160, 40));
        nk_checkbox_label(&ctx, "显示日冕", &halo);
        nk_layout_space_push(&ctx, nk_rect(324, 292, 132, 42));
        if (nk_button_label(&ctx, "移到中心"))
            offset = 0;
        nk_layout_space_push(&ctx, nk_rect(116, 238, 340, 36));
        nk_slider_int(&ctx, -120, &offset, 120, 1);
        nk_layout_space_end(&ctx);
        preview(nk_window_get_canvas(&ctx));
    }
    nk_end(&ctx);
}
} // namespace
