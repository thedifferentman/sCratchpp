#pragma once

// Include in the translation unit that owns the UI. Drop unused widgets at compile time.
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
constexpr int width = 480, height = 360;

struct Pointer {
    int x, y, down;
    bool operator==(Pointer other) const { return x == other.x && y == other.y && down == other.down; }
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
// This adapter accepts labels of up to 255 UTF-8 bytes.
inline float measure(nk_handle, float em, const char *s, int len) {
    if (len <= 0)
        return 0;
    char buffer[256];
    if (len >= int(sizeof buffer))
        return width + 1;
    __builtin_memcpy(buffer, s, len);
    buffer[len] = 0;
    return sh::text_width(int(em), buffer);
}

inline sh::Color color(nk_color c) { return {(unsigned(c.r) << 16) | (unsigned(c.g) << 8) | c.b, c.a}; }

// Window and widgets are entirely on stage. No partial scissor clipping yet.
inline bool render(nk_context &ctx) {
    sh::clear();
    const nk_command *cmd;
    nk_foreach(cmd, &ctx) {
        switch (cmd->type) {
        case NK_COMMAND_NOP:
        case NK_COMMAND_SCISSOR:
            break;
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
            return false;
        }
    }
    return true;
}
} // namespace nk_shapes
