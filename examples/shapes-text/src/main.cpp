#include <shapes/shapes.hpp>

using namespace scratch::shapes;

int main() {
    init();
    rect(-240, -180, 480, 360, 0x10243a);
    round_rect(-215, -154, 430, 308, 18, 0xf8fafc);
    image(0, -169, 110, 42, 42);
    text(-136, 111, 16, "星图手册", 0x0f2640);
    text(95, 110, 12, "S H A P E S", 0x385589);
    line(-186, 76, 186, 76, 1, 0xcbd8e4);
    ellipse(0, 0, 119, 47, 0xcedfff, 13);
    ellipse(0, 0, 108, 39, 0x709ffb, 13);
    circle(0, 0, 45, 0x0e3065);
    image(0, 0, 0, 47, 47, 255, 12);
    circle(100, 9, 13, 0xffb04e);
    circle(-87, -10, 6, 0xf8fafc);
    const char *label = "一颗星，三种比例";
    text(-text_width(16, label) / 2, -81, 16, label, 0x0f2640);
    image(0, -52, -122, 50, 25);
    image(0, 0, -122, 25, 25);
    image(0, 52, -122, 25, 38);
}
