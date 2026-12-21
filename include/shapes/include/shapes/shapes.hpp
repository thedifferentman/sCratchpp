#pragma once
#if __has_include(<scrate_shapes_config.hpp>)
#include <scrate_shapes_config.hpp>
#endif

// These defaults can be overridden before including the header.
#ifndef SHAPES_FLAT_LINES
#define SHAPES_FLAT_LINES 0
#endif
#ifndef SHAPES_TRIANGLE_RECTS
#define SHAPES_TRIANGLE_RECTS 0
#endif
#ifndef SHAPES_GEOMETRIC_BEZIER
#define SHAPES_GEOMETRIC_BEZIER 1
#endif

namespace scratch::shapes {
struct Point {
    int x, y;
};

struct Color {
    unsigned argb;
    constexpr Color(unsigned rgb, int alpha = 255)
        : argb((rgb & 0xffffffu) | (unsigned(alpha < 0     ? 0
                                             : alpha > 255 ? 255
                                                           : alpha)
                                    << 24)) {}
};

// Clears the pen layer. Zero selects automatic calibration on a 480x360 stage.
// Otherwise pass the actual pen texture width in physical pixels.
void init(int pen_pixels = 0);
void clear();
void line(int x1, int y1, int x2, int y2, int width, Color color, bool flat = SHAPES_FLAT_LINES);
void rect(int x, int y, int w, int h, Color color, bool triangles = SHAPES_TRIANGLE_RECTS);
void round_rect(int x, int y, int w, int h, int radius, Color color);
void circle(int x, int y, int radius, Color color);
void ellipse(int x, int y, int rx, int ry, Color color, int degrees = 0);
void triangle(int ax, int ay, int bx, int by, int cx, int cy, Color color);
void polygon(const Point *points, int count, Color color);
void bezier(Point a, Point b, Point c, Point d, int width, Color color,
            bool geometric = SHAPES_GEOMETRIC_BEZIER);

// Images are numbered from zero in [[shapes.images]] order. Positions are centers.
#if defined(SCRPP_SHAPES_IMAGE_COUNT) && !SCRPP_SHAPES_IMAGE_COUNT
__attribute__((unavailable("declare [[shapes.images]] in sCrpp.toml")))
#endif
void image(int id, int x, int y, int w, int h, int alpha = 255, int degrees = 0);

// UTF-8 input, left edge and vertical center. Returns the advance in stage units.
#if defined(SCRPP_SHAPES_FONT) && !SCRPP_SHAPES_FONT
__attribute__((unavailable("enable [shapes.font] in sCrpp.toml")))
#endif
int text(int x, int y, int em, const char *utf8, Color color);
#if defined(SCRPP_SHAPES_FONT) && !SCRPP_SHAPES_FONT
__attribute__((unavailable("enable [shapes.font] in sCrpp.toml")))
#endif
int text_width(int em, const char *utf8);
} // namespace scratch::shapes
