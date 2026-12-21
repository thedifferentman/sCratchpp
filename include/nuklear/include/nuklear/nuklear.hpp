#pragma once

// Include in the translation unit that owns the UI. Drop unused widgets at
// compile time.
#define NK_IMPLEMENTATION
#define NK_PRIVATE
#define NK_INCLUDE_FIXED_TYPES
#define NK_MEMCPY __builtin_memmove
#define NK_MEMSET __builtin_memset
#define NK_ASSERT(expr) ((void)0)
#include "nuklear.h"
#include <shapes/shapes.hpp>

namespace nk_shapes {
namespace sh = scratch::shapes;
constexpr int width = SCRPP_SHAPES_STAGE_WIDTH, height = SCRPP_SHAPES_STAGE_HEIGHT;

struct Pointer {
    int x, y, down;
    bool operator==(Pointer other) const {
        return x == other.x && y == other.y && down == other.down;
    }
};

inline Pointer pointer() {
    int x, y, down;
    asm volatile("sensing_mousex" : "=r"(x) : : "memory");
    asm volatile("sensing_mousey" : "=r"(y) : : "memory");
    asm volatile("sensing_mousedown" : "=r"(down) : : "memory");
    return {x + width / 2, height / 2 - y, down};
}

inline void input(nk_context &ctx, Pointer p) {
    nk_input_begin(&ctx);
    nk_input_motion(&ctx, p.x, p.y);
    nk_input_button(&ctx, NK_BUTTON_LEFT, p.x, p.y, p.down);
    nk_input_end(&ctx);
}

// Nuklear may ask for the width of a non-NUL-terminated substring.
inline float measure(nk_handle, float em, const char *s, int len) {
    return sh::text_width(int(em), s, len);
}

inline sh::Color color(nk_color c) {
    return {(unsigned(c.r) << 16) | (unsigned(c.g) << 8) | c.b, c.a};
}

inline sh::Point point(struct nk_vec2i v) { return {v.x - width / 2, height / 2 - v.y}; }

inline void vertex(struct nk_vec2i v) {
    const auto p = point(v);
    sh::vertex(p.x, p.y);
}

inline void path(const struct nk_vec2i *v, int count, nk_color c) {
    sh::begin_path(color(c));
    for (int i = 0; i < count; ++i)
        vertex(v[i]);
}

inline void scissor(const nk_command_scissor *s) {
    if (!s || (s->x == int(nk_null_rect.x) && s->y == int(nk_null_rect.y) &&
               s->w == int(nk_null_rect.w) && s->h == int(nk_null_rect.h)))
        sh::clear_clip();
    else
        sh::set_clip(s->x - width / 2, height / 2 - s->y - s->h, s->w, s->h);
}

// Backend-specific canvas passed to nk_push_custom callbacks.
struct Canvas {
    const nk_command_scissor *clip;
};

inline bool render(nk_context &ctx) {
    sh::clear_clip();
    sh::clear();
    Canvas canvas{};
    bool complete = true;
    const nk_command *cmd;
    nk_foreach(cmd, &ctx) {
        switch (cmd->type) {
        case NK_COMMAND_NOP:
            break;
        case NK_COMMAND_SCISSOR: {
            // Nuklear emits the parent rectangle again on group exit.
            canvas.clip = reinterpret_cast<const nk_command_scissor *>(cmd);
            scissor(canvas.clip);
            break;
        }
        case NK_COMMAND_CURVE: {
            const auto &q = *reinterpret_cast<const nk_command_curve *>(cmd);
            sh::bezier(point(q.begin), point(q.ctrl[0]), point(q.ctrl[1]), point(q.end),
                       q.line_thickness, color(q.color));
            break;
        }
        case NK_COMMAND_RECT: {
            const auto &r = *reinterpret_cast<const nk_command_rect *>(cmd);
            sh::stroke_rect(r.x - width / 2, height / 2 - r.y - r.h, r.w, r.h, r.rounding,
                            r.line_thickness, color(r.color));
            break;
        }
        case NK_COMMAND_CIRCLE: {
            const auto &r = *reinterpret_cast<const nk_command_circle *>(cmd);
            sh::stroke_ellipse(r.x - width / 2, height / 2 - r.y - r.h, r.w, r.h, r.line_thickness,
                               color(r.color));
            break;
        }
        case NK_COMMAND_ARC: {
            const auto &a = *reinterpret_cast<const nk_command_arc *>(cmd);
            if (a.line_thickness)
                sh::sector(a.cx - width / 2, height / 2 - a.cy, a.r, -a.a[0], -a.a[1],
                           a.line_thickness, color(a.color));
            break;
        }
        case NK_COMMAND_ARC_FILLED: {
            const auto &a = *reinterpret_cast<const nk_command_arc_filled *>(cmd);
            sh::sector(a.cx - width / 2, height / 2 - a.cy, a.r, -a.a[0], -a.a[1], 0,
                       color(a.color));
            break;
        }
        case NK_COMMAND_TRIANGLE: {
            const auto &t = *reinterpret_cast<const nk_command_triangle *>(cmd);
            sh::begin_path(color(t.color));
            vertex(t.a);
            vertex(t.b);
            vertex(t.c);
            sh::stroke_path(t.line_thickness, true);
            break;
        }
        case NK_COMMAND_TRIANGLE_FILLED: {
            const auto &t = *reinterpret_cast<const nk_command_triangle_filled *>(cmd);
            const auto a = point(t.a), b = point(t.b), c = point(t.c);
            sh::triangle(a.x, a.y, b.x, b.y, c.x, c.y, color(t.color));
            break;
        }
        case NK_COMMAND_POLYGON: {
            const auto &p = *reinterpret_cast<const nk_command_polygon *>(cmd);
            path(p.points, p.point_count, p.color);
            sh::stroke_path(p.line_thickness, true);
            break;
        }
        case NK_COMMAND_POLYLINE: {
            const auto &p = *reinterpret_cast<const nk_command_polyline *>(cmd);
            path(p.points, p.point_count, p.color);
            sh::stroke_path(p.line_thickness, false);
            break;
        }
        case NK_COMMAND_POLYGON_FILLED: {
            const auto &p = *reinterpret_cast<const nk_command_polygon_filled *>(cmd);
            path(p.points, p.point_count, p.color);
            sh::fill_path();
            break;
        }
#if SCRPP_SHAPES_IMAGE_COUNT
        case NK_COMMAND_IMAGE: {
            const auto &i = *reinterpret_cast<const nk_command_image *>(cmd);
            const auto &r = i.img.region;
            if (i.img.handle.id < 0 || i.img.handle.id >= SCRPP_SHAPES_IMAGE_COUNT) {
                complete = false;
                break;
            }
            if (nk_image_is_subimage(&i.img) && (!r[2] || !r[3]))
                break;
            sh::image_region(i.img.handle.id, i.x - width / 2, height / 2 - i.y - i.h, i.w, i.h,
                             r[0], r[1], r[2], r[3], i.col.a, i.img.w, i.img.h);
            break;
        }
#endif
        case NK_COMMAND_CUSTOM: {
            const auto &c = *reinterpret_cast<const nk_command_custom *>(cmd);
            if (c.callback) {
                Canvas view = canvas;
                c.callback(&view, c.x, c.y, c.w, c.h, c.callback_data);
                scissor(canvas.clip);
            }
            break;
        }
        case NK_COMMAND_RECT_FILLED: {
            const auto &r = *reinterpret_cast<const nk_command_rect_filled *>(cmd);
            sh::round_rect(r.x - width / 2, height / 2 - r.y - r.h, r.w, r.h, r.rounding,
                           color(r.color));
            break;
        }
        case NK_COMMAND_CIRCLE_FILLED: {
            const auto &r = *reinterpret_cast<const nk_command_circle_filled *>(cmd);
            const int x = r.x + r.w / 2 - width / 2, y = height / 2 - r.y - r.h / 2;
            if (r.w == r.h)
                sh::circle(x, y, r.w / 2, color(r.color));
            else
                sh::ellipse(x, y, r.w / 2, r.h / 2, color(r.color));
            break;
        }
        case NK_COMMAND_LINE: {
            const auto &l = *reinterpret_cast<const nk_command_line *>(cmd);
            sh::line(l.begin.x - width / 2, height / 2 - l.begin.y, l.end.x - width / 2,
                     height / 2 - l.end.y, l.line_thickness, color(l.color));
            break;
        }
        case NK_COMMAND_TEXT: {
            const auto &t = *reinterpret_cast<const nk_command_text *>(cmd);
            // Nuklear already positions the top of the text. The clip box
            // (t.h) can be shorter than the font, even on centered labels.
            const int em = int(t.height);
            sh::text(t.x - width / 2, height / 2 - t.y - em / 2, em, t.string, color(t.foreground));
            break;
        }
        default:
            complete = false;
            break;
        }
    }
    sh::clear_clip();
    return complete;
}
} // namespace nk_shapes
