#include <nuklear/nuklear.hpp>
using namespace scratch::shapes;

namespace {
nk_context ctx;
alignas(16) unsigned char arena[16384];

// All primitives cross x=0, including the string as a single command.
void samples() {
    line(-24, 150, 24, 150, 8, 0xff6021);
    circle(0, 125, 10, 0x11aadd);
    round_rect(-24, 90, 48, 20, 8, 0x2288dd);
    rect(-24, 65, 48, 20, {0xff5500, 150});
    triangle(-20, 40, 20, 40, 0, 60, 0x12ab34);
    ellipse(0, 25, 14, 7, {0xcc3366, 200}, 30);
    bezier({-20, 0}, {-10, 9}, {10, -9}, {20, 0}, 4, 0x2255ff);
    Point poly[] = {{-21, -35}, {20, -35}, {20, -15}, {-21, -15}};
    polygon(poly, 4, {0xbb5511, 170});
    image(0, 0, -50, 20, 20);
    if (text(-18, -75, 18, "裁剪", 0x331122) != text_width(18, "裁剪"))
        circle(-110, 0, 10, 0xff0000);
    rect(-20, -110, 40, 20, 0x00cccc, true);
    line(-20, -125, 20, -125, 8, 0x997755, true);
    round_rect(-24, -160, 48, 20, 7, {0x7700ff, 165});
}

void frame() { asm volatile("looks_thinkforsecs MESSAGE=\"\" SECS=0" : : : "memory"); }

void custom(void *canvas, short x, short y, unsigned short w, unsigned short h, nk_handle data) {
    if (static_cast<nk_shapes::Canvas *>(canvas)->clip)
        rect(x - 240, 180 - y - h, w, h, data.id);
    set_clip(0, 0, 0, 0); // The next command must still see the parent.
}

void commands(nk_command_buffer *out) {
    const auto c = nk_rgb(255, 255, 255);
    nk_push_scissor(out, nk_rect(0, 0, 480, 360));
    nk_stroke_rect(out, nk_rect(10, 10, 40, 40), 10, 4, c);
    nk_stroke_circle(out, nk_rect(70, 10, 60, 40), 4, c);
    nk_stroke_curve(out, 150, 30, 160, 10, 180, 50, 190, 30, 4, c);
    nk_stroke_triangle(out, 210, 50, 230, 10, 250, 50, 4, c);
    nk_fill_triangle(out, 270, 50, 290, 10, 310, 50, c);
    nk_stroke_arc(out, 340, 20, 30, 0, 1.57079633f, 4, c);
    nk_fill_arc(out, 410, 20, 30, 0, 1.57079633f, c);
    const float open[] = {10, 110, 30, 70, 50, 110};
    const float closed[] = {70, 110, 90, 70, 110, 110};
    const float filled[] = {130, 110, 130, 70, 170, 70, 170, 110};
    nk_stroke_polyline(out, open, 3, 4, c);
    nk_stroke_polygon(out, closed, 3, 4, c);
    nk_fill_polygon(out, filled, 4, c);
    nk_push_custom(out, nk_rect(190, 70, 40, 40), custom, nk_handle_id(0xff00ff));
    auto whole = nk_image_id(1);
    nk_draw_image(out, nk_rect(250, 70, 60, 60), &whole, c);
    auto grid = nk_sub9slice_id(1, 60, 60, nk_rect(0, 0, 60, 60), 20, 20, 20, 20);
    nk_draw_nine_slice(out, nk_rect(330, 70, 60, 60), &grid, c);
    nk_push_scissor(out, nk_rect(30, 150, 100, 100));
    auto blue = nk_subimage_id(1, 120, 120, nk_rect(80, 0, 40, 40));
    nk_draw_image(out, nk_rect(10, 130, 60, 60), &blue, c);
    nk_fill_rect(out, nk_rect(90, 200, 20, 20), 0, c);
    nk_stroke_rect(out, nk_rect(100, 155, 60, 30), 0, 4, c);
    nk_fill_rect(out, nk_rect(110, 230, 60, 30), 0, c);
    nk_push_scissor(out, nk_rect(0, 0, 480, 360));
    nk_fill_arc(out, 200, 200, 30, 0, -1.57079633f, nk_rgba(255, 255, 255, 128));
    nk_fill_arc(out, 300, 200, 30, 0, 4.712389f, c);
    nk_stroke_arc(out, 400, 200, 30, 0, -1.57079633f, 4, c);
}
} // namespace

int main() {
    init();
    for (int i = 0; i < 5; ++i) {
        clear();
        if (i == 1)
            set_clip(-40, -170, 80, 340);
        if (i == 2)
            set_clip(0, -170, 40, 340);
        if (i == 3)
            set_clip(30, 50, -2, 4);
        if (i == 4)
            clear_clip();
        samples();
        frame();
    }
    nk_user_font font{};
    font.height = 18;
    font.width = nk_shapes::measure;
    if (!nk_init_fixed(&ctx, arena, sizeof arena, &font))
        return 1;
    ctx.style.window.padding = nk_vec2(0, 0);
    ctx.style.window.fixed_background = nk_style_item_color(nk_rgb(0, 0, 0));
    if (nk_begin(&ctx, "clip", nk_rect(0, 0, 480, 360), NK_WINDOW_NO_SCROLLBAR)) {
        auto *out = nk_window_get_canvas(&ctx);
        nk_push_scissor(out, nk_rect(101, 60, 140, 120));
        nk_fill_rect(out, nk_rect(100, 80, 100, 20), 0, nk_rgb(255, 0, 0));
        nk_push_scissor(out, nk_rect(120, 110, 0, 40));
        nk_stroke_line(out, 110, 120, 210, 120, 8, nk_rgb(255, 255, 255));
        nk_push_scissor(out, nk_rect(101, 60, 140, 120));
        nk_fill_rect(out, nk_rect(101, 140, 140, 20), 0, nk_rgb(0, 255, 0));
    }
    nk_end(&ctx);
    if (!nk_shapes::render(ctx))
        return 2;
    circle(130, 80, 10, 0x0000ff);
    frame();
    nk_clear(&ctx);
    if (nk_begin(&ctx, "clip", nk_rect(0, 0, 480, 360), NK_WINDOW_NO_SCROLLBAR))
        commands(nk_window_get_canvas(&ctx));
    nk_end(&ctx);
    if (!nk_shapes::render(ctx))
        return 3;
    static char long_label[301];
    __builtin_memset(long_label, 'A', 300);
    if (nk_shapes::measure({}, 16, long_label, 300) != text_width(16, long_label) ||
        text_width(16, "中文", 3) != text_width(16, "中"))
        return 4;
    image_region(1, -20, -120, 40, 40, 20, 20, 20, 20);
    circle(70, -100, 10, 0x0000ff);
    frame();
}
