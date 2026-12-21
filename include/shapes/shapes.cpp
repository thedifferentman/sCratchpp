#include <shapes/shapes.hpp>
#if !__has_include(<scrate_shapes.inc>)
#error "Shapes requires a scrate installation with the Shapes generator"
#endif
#include <scrate_shapes.inc>
#ifndef SH_CURVED
#error "Update scrate to 0.2.5 or newer for Shapes paths and image regions"
#endif

namespace scratch::shapes {
namespace {
#define DRAW(code, ...) asm volatile(code : : __VA_ARGS__ : "memory")
#define IN(value) "r"(value)

__attribute__((noinline)) void ink() { DRAW(SH_INK); }

// The direct and mesh paths share both triangle kernels. Positions remain
// fractional from projection or polygon clipping through the final stamp.
__attribute__((noinline)) void paint(bool mesh, bool opaque) {
    if (opaque) {
        DRAW(SH_OUTLINE, IN(mesh));
    } else {
        ink();
        DRAW(SH_SLICES, IN(mesh));
    }
}
} // namespace

void clear() { DRAW("pen_penUp;pen_clear;"); }
void init(int pen_pixels) { DRAW(SH_INIT, IN(pen_pixels)); }
void set_clip(int x, int y, int w, int h) { DRAW(SH_SET_CLIP, IN(x), IN(y), IN(w), IN(h)); }
void clear_clip() { DRAW(SH_CLEAR_CLIP); }

void triangle(int ax, int ay, int bx, int by, int cx, int cy, Color color) {
    if (!(color.argb >> 24))
        return;
    DRAW(SH_TRIANGLE, IN(ax), IN(ay), IN(bx), IN(by), IN(cx), IN(cy), IN(color.argb));
    paint(false, (color.argb >> 24) == 255);
}

void line(int x1, int y1, int x2, int y2, int width, Color color, bool flat) {
    if (width <= 0 || !(color.argb >> 24))
        return;
    if (flat) {
        if (x1 == x2 && y1 == y2)
            return;
        DRAW(SH_FLAT, IN(x1), IN(y1), IN(x2), IN(y2), IN(width), IN(color.argb));
        paint(true, (color.argb >> 24) == 255);
    } else {
        DRAW(SH_LINE, IN(x1), IN(y1), IN(x2), IN(y2), IN(width), IN(color.argb));
    }
}

void rect(int x, int y, int w, int h, Color color, bool triangles) {
    if (triangles && (color.argb >> 24) == 255) {
        if (w <= 0 || h <= 0)
            return;
        DRAW(SH_QUAD, IN(x), IN(y), IN(w), IN(h), IN(color.argb));
        paint(true, true);
    } else {
        round_rect(x, y, w, h, 0, color);
    }
}

void round_rect(int x, int y, int w, int h, int radius, Color color) {
    if (w <= 0 || h <= 0 || !(color.argb >> 24))
        return;
    DRAW(SH_BOX, IN(x), IN(y), IN(w), IN(h), IN(radius), IN(color.argb));
    if ((color.argb >> 24) == 255) {
        DRAW(SH_FRAME);
    } else {
        ink();
        DRAW(SH_CAPS);
    }
}

void circle(int x, int y, int radius, Color color) {
    if (radius <= 0 || !(color.argb >> 24))
        return;
    DRAW(SH_CIRCLE, IN(x), IN(y), IN(radius), IN(color.argb));
}

void ellipse(int x, int y, int rx, int ry, Color color, int degrees) {
    if (rx <= 0 || ry <= 0 || !(color.argb >> 24))
        return;
    DRAW(SH_COLOR, IN(color.argb));
    ink();
    DRAW(SH_OVAL, IN(x), IN(y), IN(rx), IN(ry), IN(degrees));
}

void bezier(Point a, Point b, Point c, Point d, int width, Color color, bool geometric) {
    if (width <= 0 || !(color.argb >> 24))
        return;
    DRAW(SH_CURVE, IN(a.x), IN(a.y), IN(b.x), IN(b.y), IN(c.x), IN(c.y), IN(d.x), IN(d.y),
         IN(width), IN(color.argb), IN(geometric));
}

void polygon(const Point *points, int count, Color color) {
    if (!points || count < 3 || !(color.argb >> 24))
        return;
    begin_path(color);
    for (int i = 0; i < count; ++i)
        vertex(points[i].x, points[i].y);
    fill_path();
}

void begin_path(Color color) { DRAW(SH_START, IN(color.argb)); }
void vertex(int x, int y) { DRAW(SH_PUSH, IN(x), IN(y)); }

void stroke_path(int width, bool closed) {
    if (width > 0)
        DRAW(SH_STROKE, IN(width), IN(closed));
}

void fill_path() {
    int alpha;
    asm volatile(SH_PATH_ALPHA : "=r"(alpha) : : "memory");
    if (!alpha)
        return;
    int simple;
    asm volatile(SH_POLYGON : "=r"(simple) : : "memory");
    if (simple) {
        paint(true, alpha == 255);
    } else {
        int more;
        do {
            asm volatile(SH_BAND : "=r"(more) : : "memory");
            paint(true, alpha == 255);
        } while (more);
    }
}

static void curved(int x, int y, int w, int h, int radius, bool pie, int start, int span) {
    DRAW(SH_CURVED, IN(x), IN(y), IN(w), IN(h), IN(radius), IN(pie), IN(start), IN(span));
}

void stroke_rect(int x, int y, int w, int h, int radius, int width, Color color) {
    if (w <= 0 || h <= 0 || width <= 0 || !(color.argb >> 24))
        return;
    begin_path(color);
    curved(x, y, w, h, radius, false, 0, 0);
    stroke_path(width, true);
}

void stroke_ellipse(int x, int y, int w, int h, int width, Color color) {
    stroke_rect(x, y, w, h, -1, width, color);
}

void sector(int x, int y, int radius, float start, float end, int width, Color color) {
    if (radius <= 0 || width < 0 || !(color.argb >> 24) || start == end)
        return;
    // The assembly bridge accepts integer operands. Keep subpixel accuracy
    // and bound the loop to one turn, even for very large input angles.
    constexpr float turn = 6.28318530718f;
    float span = end - start;
    if (span > turn)
        span = turn;
    if (span < -turn)
        span = -turn;
    if (!(start >= -2147 && start <= 2147) || span != span)
        return;
    begin_path(color);
    curved(x - radius, y - radius, radius * 2, radius * 2, -1, true, int(start * 1000000),
           int(span * 1000000));
    if (width) {
        stroke_path(width, true);
    } else {
        DRAW(SH_FAN);
        paint(true, (color.argb >> 24) == 255);
    }
}

#if SCRPP_SHAPES_IMAGE_COUNT
void image_region(int id, int x, int y, int w, int h, int sx, int sy, int sw, int sh, int alpha,
                  int atlas_w, int atlas_h) {
    if (id < 0 || id >= SCRPP_SHAPES_IMAGE_COUNT || w <= 0 || h <= 0 || sx < 0 || sy < 0 ||
        alpha <= 0)
        return;
    DRAW(SH_REGION, IN(id), IN(x), IN(y), IN(w), IN(h), IN(alpha > 255 ? 255 : alpha), IN(sx),
         IN(sy), IN(sw), IN(sh), IN(atlas_w), IN(atlas_h));
}

void image(int id, int x, int y, int w, int h, int alpha, int degrees) {
    if (id < 0 || id >= SCRPP_SHAPES_IMAGE_COUNT || w <= 0 || h <= 0 || alpha <= 0)
        return;
    DRAW(SH_IMAGE, IN(id), IN(x), IN(y), IN(w), IN(h), IN(alpha > 255 ? 255 : alpha), IN(degrees));
}
#endif

#if SCRPP_SHAPES_FONT
static int layout(int x, int y, int em, const char *utf8, Color color, bool draw) {
    if (!utf8 || em <= 0)
        return 0;
    if (draw) {
        DRAW(SH_COLOR, IN(color.argb));
        ink();
    }
    int result;
    asm volatile(SH_TEXT
                 : "=r"(result)
                 : IN(x), IN(y), IN(em),
                   IN(static_cast<unsigned>(reinterpret_cast<__UINTPTR_TYPE__>(utf8))), IN(draw)
                 : "memory");
    return result;
}
int text(int x, int y, int em, const char *utf8, Color color) {
    return layout(x, y, em, utf8, color, (color.argb >> 24) != 0);
}
int text_width(int em, const char *utf8) { return layout(0, 0, em, utf8, 0, false); }
int text_width(int em, const char *utf8, int bytes) {
    if (!utf8 || em <= 0 || bytes <= 0)
        return 0;
    int result;
    asm volatile(SH_MEASURE
                 : "=r"(result)
                 : IN(em), IN(static_cast<unsigned>(reinterpret_cast<__UINTPTR_TYPE__>(utf8))),
                   IN(bytes)
                 : "memory");
    return result;
}
#endif
} // namespace scratch::shapes
