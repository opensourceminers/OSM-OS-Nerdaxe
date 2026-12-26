#pragma once

// A small painter for the OSM display: anti-aliased shapes, gradients, glows and texts in 24 bit,
// dithered down to the RGB565 of the panel. LVGL only shows the finished picture (a canvas) and
// provides the fonts.
//
// One work picture is shared by all pages (everything runs in the LVGL task or under its lock).

#include <stddef.h>
#include <stdint.h>

#include "lvgl.h"

namespace osm {

// Pictures are far too big for LVGL's own memory: PSRAM on the device
void *pictureAlloc(size_t bytes);
void pictureFree(void *p);

constexpr int W = 320;
constexpr int H = 170;

struct Rect
{
    int x, y, w, h;
};

struct Rgb
{
    float r, g, b;
};

constexpr Rgb hex(uint32_t c)
{
    return {(float) ((c >> 16) & 0xff), (float) ((c >> 8) & 0xff), (float) (c & 0xff)};
}
Rgb mix(Rgb a, Rgb b, float t);

// vertical gradient from y0 (top) to y1 (bottom)
struct Fill
{
    Rgb top, bottom;
    float alphaTop = 1, alphaBottom = 1;
    Fill(Rgb c, float alpha = 1) : top(c), bottom(c), alphaTop(alpha), alphaBottom(alpha) {}
    Fill(Rgb t, Rgb b, float at = 1, float ab = 1) : top(t), bottom(b), alphaTop(at), alphaBottom(ab) {}
};

enum class Align : uint8_t
{
    Left,
    Center,
    Right
};

struct Point
{
    float x, y;
};

class Painter {
  public:
    // the work picture; false without memory
    bool init();

    // everything below draws only inside of the clip rectangle
    void clip(Rect r);
    Rect clip() const { return m_clip; }

    void clear(Rgb c);
    void copyFrom(const uint8_t *picture); // the clip area
    void copyTo(uint8_t *picture) const;
    // the clip area without gaps (clip w * h * 3 bytes); fade: t 0..256 from picture a to b
    void pack(uint8_t *dst) const;
    void fade(const uint8_t *a, const uint8_t *b, int t);
    // the clip area as RGB565 (as LVGL stores it) into a picture with rows of `stride` pixels
    void toPanel(lv_color_t *dst, int stride = W) const;

    void rect(float x, float y, float w, float h, const Fill &f);
    void rrect(float x, float y, float w, float h, float r, const Fill &f);
    void rrectBorder(float x, float y, float w, float h, float r, float width, const Fill &f);
    void disc(float cx, float cy, float r, Rgb c, float alpha = 1);
    void ring(float cx, float cy, float r, float width, Rgb c, float alpha = 1);
    // additive light
    void glow(float cx, float cy, float rx, float ry, Rgb c, float strength);
    void line(Point a, Point b, float width, Rgb c, float alpha = 1, bool light = false);
    // convex polygon, any direction
    void poly(const Point *p, int n, Rgb c, float alpha);
    void image(const lv_img_dsc_t &alphaImage, int x, int y, const Fill &f);

    // y is the baseline; returns the width
    int text(const lv_font_t &font, int x, int baseline, const char *s, const Fill &f, Align a = Align::Left, float spacing = 0);
    static int textWidth(const lv_font_t &font, const char *s, float spacing = 0);
    // soft light behind a text
    void textGlow(const lv_font_t &font, int x, int baseline, const char *s, Rgb c, float strength, Align a = Align::Left);

    void blend(int x, int y, Rgb c, float a)
    {
        uint8_t *p = m_px + (y * W + x) * 3;
        p[0] = (uint8_t) (p[0] + (c.r - p[0]) * a + 0.5f);
        p[1] = (uint8_t) (p[1] + (c.g - p[1]) * a + 0.5f);
        p[2] = (uint8_t) (p[2] + (c.b - p[2]) * a + 0.5f);
    }
    void add(int x, int y, Rgb c, float a);

  private:
    uint8_t *m_px = nullptr;
    uint8_t *m_mask = nullptr; // textGlow
    Rect m_clip = {0, 0, W, H};

    struct Span
    {
        int x0, y0, x1, y1; // inclusive
        bool empty() const { return x0 > x1 || y0 > y1; }
    };
    Span span(float x0, float y0, float x1, float y1) const;
    template <class F> int glyphs(const lv_font_t &font, int x, int baseline, const char *s, float spacing, F &&pixel) const;
};

// additional hashrate segments ring: see osm_ui.cpp
float clamp01(float v);

} // namespace osm
