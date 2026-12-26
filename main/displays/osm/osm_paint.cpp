#include "osm_paint.h"

#include <math.h>
#include <string.h>

#include <algorithm>

#include <stdlib.h>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

namespace osm {

float clamp01(float v)
{
    return v > 0 ? (v < 1 ? v : 1) : 0; // 0 for NaN
}

Rgb mix(Rgb a, Rgb b, float t)
{
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

void *pictureAlloc(size_t bytes)
{
#ifdef ESP_PLATFORM
    return heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return malloc(bytes);
#endif
}

void pictureFree(void *p)
{
#ifdef ESP_PLATFORM
    heap_caps_free(p);
#else
    free(p);
#endif
}

bool Painter::init()
{
    if (!m_px) {
        m_px = (uint8_t *) pictureAlloc(W * H * 3);
        if (m_px) {
            memset(m_px, 0, W * H * 3);
        }
    }
    if (!m_mask) {
        m_mask = (uint8_t *) pictureAlloc(2 * W * H);
    }
    return m_px && m_mask;
}

void Painter::clip(Rect r)
{
    int x0 = std::max(0, r.x), y0 = std::max(0, r.y);
    int x1 = std::min(W, r.x + r.w), y1 = std::min(H, r.y + r.h);
    m_clip = {x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0)};
}

Painter::Span Painter::span(float x0, float y0, float x1, float y1) const
{
    return {std::max(m_clip.x, (int) floorf(x0)), std::max(m_clip.y, (int) floorf(y0)),
            std::min(m_clip.x + m_clip.w - 1, (int) ceilf(x1)), std::min(m_clip.y + m_clip.h - 1, (int) ceilf(y1))};
}

void Painter::clear(Rgb c)
{
    rect(0, 0, W, H, Fill(c));
}

void Painter::copyFrom(const uint8_t *src)
{
    for (int y = m_clip.y; y < m_clip.y + m_clip.h; y++) {
        size_t o = (y * W + m_clip.x) * 3;
        memcpy(m_px + o, src + o, m_clip.w * 3);
    }
}

void Painter::copyTo(uint8_t *dst) const
{
    for (int y = m_clip.y; y < m_clip.y + m_clip.h; y++) {
        size_t o = (y * W + m_clip.x) * 3;
        memcpy(dst + o, m_px + o, m_clip.w * 3);
    }
}

void Painter::pack(uint8_t *dst) const
{
    for (int y = 0; y < m_clip.h; y++) {
        memcpy(dst + y * m_clip.w * 3, m_px + ((m_clip.y + y) * W + m_clip.x) * 3, m_clip.w * 3);
    }
}

void Painter::fade(const uint8_t *a, const uint8_t *b, int t)
{
    for (int y = 0; y < m_clip.h; y++) {
        uint8_t *d = m_px + ((m_clip.y + y) * W + m_clip.x) * 3;
        for (int i = 0; i < m_clip.w * 3; i++, a++, b++) {
            d[i] = (uint8_t) (*a + (((*b - *a) * t) >> 8));
        }
    }
}

void Painter::toPanel(lv_color_t *dst, int stride) const
{
    // ordered dithering (8 x 8 Bayer): RGB565 has only 32 steps, dark gradients would show bands.
    // The pattern is fixed to the screen, so nothing flickers when a part is painted again.
    static const uint8_t bayer[8][8] = {
        {0, 32, 8, 40, 2, 34, 10, 42},   {48, 16, 56, 24, 50, 18, 58, 26}, {12, 44, 4, 36, 14, 46, 6, 38},
        {60, 28, 52, 20, 62, 30, 54, 22}, {3, 35, 11, 43, 1, 33, 9, 41},   {51, 19, 59, 27, 49, 17, 57, 25},
        {15, 47, 7, 39, 13, 45, 5, 37},   {63, 31, 55, 23, 61, 29, 53, 21}};
    for (int y = m_clip.y; y < m_clip.y + m_clip.h; y++) {
        const uint8_t *p = m_px + (y * W + m_clip.x) * 3;
        lv_color_t *d = dst + y * stride + m_clip.x;
        const uint8_t *row = bayer[y & 7];
        for (int x = m_clip.x; x < m_clip.x + m_clip.w; x++, p += 3, d++) {
            int t = row[x & 7];
            int r = std::min(255, p[0] + (t >> 3)) >> 3;
            int g = std::min(255, p[1] + (t >> 4)) >> 2;
            int b = std::min(255, p[2] + (t >> 3)) >> 3;
            uint16_t v = (uint16_t) (r << 11 | g << 5 | b);
#if LV_COLOR_16_SWAP
            v = (uint16_t) (v << 8 | v >> 8);
#endif
            d->full = v;
        }
    }
}

void Painter::add(int x, int y, Rgb c, float a)
{
    uint8_t *p = m_px + (y * W + x) * 3;
    p[0] = (uint8_t) std::min(255.0f, p[0] + c.r * a + 0.5f);
    p[1] = (uint8_t) std::min(255.0f, p[1] + c.g * a + 0.5f);
    p[2] = (uint8_t) std::min(255.0f, p[2] + c.b * a + 0.5f);
}

// colour of a vertical gradient for one row
static inline void row(const Fill &f, float y, float y0, float h, Rgb &c, float &a)
{
    float t = h > 0 ? clamp01((y + 0.5f - y0) / h) : 0;
    c = mix(f.top, f.bottom, t);
    a = f.alphaTop + (f.alphaBottom - f.alphaTop) * t;
}

void Painter::rect(float x, float y, float w, float h, const Fill &f)
{
    Span s = span(x, y, x + w - 1, y + h - 1);
    for (int py = s.y0; py <= s.y1; py++) {
        Rgb c;
        float a;
        row(f, py, y, h, c, a);
        // partly covered rows and columns
        a *= clamp01(std::min(py + 1.0f, y + h) - std::max((float) py, y));
        for (int px = s.x0; px <= s.x1; px++) {
            blend(px, py, c, a * clamp01(std::min(px + 1.0f, x + w) - std::max((float) px, x)));
        }
    }
}

// signed distance to a rounded rectangle, from the middle of the pixel
static inline float sdRound(float px, float py, float cx, float cy, float hw, float hh, float r)
{
    float qx = fabsf(px - cx) - hw + r, qy = fabsf(py - cy) - hh + r;
    float ox = std::max(qx, 0.0f), oy = std::max(qy, 0.0f);
    float outside = ox > 0 && oy > 0 ? sqrtf(ox * ox + oy * oy) : ox + oy;
    return outside + std::min(std::max(qx, qy), 0.0f) - r;
}

void Painter::rrect(float x, float y, float w, float h, float r, const Fill &f)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    r = std::min(r, std::min(w, h) / 2);
    Span s = span(x, y, x + w, y + h);
    for (int py = s.y0; py <= s.y1; py++) {
        Rgb c;
        float a;
        row(f, py, y, h, c, a);
        for (int px = s.x0; px <= s.x1; px++) {
            float d = sdRound(px + 0.5f, py + 0.5f, x + w / 2, y + h / 2, w / 2, h / 2, r);
            if (d < 0.5f) {
                blend(px, py, c, a * clamp01(0.5f - d));
            }
        }
    }
}

void Painter::rrectBorder(float x, float y, float w, float h, float r, float width, const Fill &f)
{
    Span s = span(x, y, x + w, y + h);
    for (int py = s.y0; py <= s.y1; py++) {
        Rgb c;
        float a;
        row(f, py, y, h, c, a);
        bool edgeRow = py < y + r + width || py > y + h - r - width - 1;
        for (int px = s.x0; px <= s.x1; px++) {
            if (!edgeRow && px > x + width + 1 && px < x + w - width - 2) {
                px = (int) (x + w - width - 2);
                continue;
            }
            float d = sdRound(px + 0.5f, py + 0.5f, x + w / 2, y + h / 2, w / 2, h / 2, r);
            float cover = clamp01(0.5f - d) - clamp01(0.5f - (d + width));
            if (cover > 0) {
                blend(px, py, c, a * cover);
            }
        }
    }
}

void Painter::disc(float cx, float cy, float r, Rgb c, float alpha)
{
    Span s = span(cx - r - 1, cy - r - 1, cx + r + 1, cy + r + 1);
    for (int y = s.y0; y <= s.y1; y++) {
        for (int x = s.x0; x <= s.x1; x++) {
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            float a = clamp01(r + 0.5f - sqrtf(dx * dx + dy * dy));
            if (a > 0) {
                blend(x, y, c, a * alpha);
            }
        }
    }
}

void Painter::ring(float cx, float cy, float r, float width, Rgb c, float alpha)
{
    float o = r + width / 2 + 1;
    Span s = span(cx - o, cy - o, cx + o, cy + o);
    for (int y = s.y0; y <= s.y1; y++) {
        for (int x = s.x0; x <= s.x1; x++) {
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            float a = clamp01(width / 2 + 0.5f - fabsf(sqrtf(dx * dx + dy * dy) - r));
            if (a > 0) {
                blend(x, y, c, a * alpha);
            }
        }
    }
}

void Painter::glow(float cx, float cy, float rx, float ry, Rgb c, float strength)
{
    Span s = span(cx - rx, cy - ry, cx + rx, cy + ry);
    for (int y = s.y0; y <= s.y1; y++) {
        float dy = (y + 0.5f - cy) / ry;
        for (int x = s.x0; x <= s.x1; x++) {
            float dx = (x + 0.5f - cx) / rx;
            float d = 1 - (dx * dx + dy * dy);
            if (d > 0) {
                add(x, y, c, strength * d * d * d);
            }
        }
    }
}

void Painter::line(Point a, Point b, float width, Rgb c, float alpha, bool light)
{
    float r = width / 2;
    // light: soft edge, added to the picture
    float reach = light ? r : r + 1;
    Span s = span(std::min(a.x, b.x) - reach, std::min(a.y, b.y) - reach, std::max(a.x, b.x) + reach, std::max(a.y, b.y) + reach);
    float dx = b.x - a.x, dy = b.y - a.y;
    float len2 = std::max(1e-6f, dx * dx + dy * dy);
    float r2 = reach * reach;
    for (int y = s.y0; y <= s.y1; y++) {
        for (int x = s.x0; x <= s.x1; x++) {
            float px = x + 0.5f - a.x, py = y + 0.5f - a.y;
            float t = clamp01((px * dx + py * dy) / len2);
            float ex = px - dx * t, ey = py - dy * t;
            float d2 = ex * ex + ey * ey;
            if (d2 >= r2) {
                continue;
            }
            if (light) {
                float k = 1 - d2 / r2;
                add(x, y, c, alpha * k * k);
            } else {
                blend(x, y, c, alpha * clamp01(r + 0.5f - sqrtf(d2)));
            }
        }
    }
}

void Painter::poly(const Point *p, int n, Rgb c, float alpha)
{
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f, area = 0;
    for (int i = 0; i < n; i++) {
        const Point &a = p[i], &b = p[(i + 1) % n];
        x0 = std::min(x0, a.x), x1 = std::max(x1, a.x);
        y0 = std::min(y0, a.y), y1 = std::max(y1, a.y);
        area += a.x * b.y - b.x * a.y;
    }
    if (fabsf(area) < 1 || n > 8) {
        return;
    }
    float sign = area > 0 ? 1 : -1;
    float ex[8], ey[8], ec[8];
    for (int i = 0; i < n; i++) {
        const Point &a = p[i], &b = p[(i + 1) % n];
        float dx = b.x - a.x, dy = b.y - a.y;
        float l = std::max(1e-3f, sqrtf(dx * dx + dy * dy));
        ex[i] = -dy / l * sign, ey[i] = dx / l * sign;
        ec[i] = -(ex[i] * a.x + ey[i] * a.y);
    }
    Span s = span(x0, y0, x1, y1);
    for (int y = s.y0; y <= s.y1; y++) {
        for (int x = s.x0; x <= s.x1; x++) {
            float d = 1;
            for (int i = 0; i < n && d > 0; i++) {
                d = std::min(d, ex[i] * (x + 0.5f) + ey[i] * (y + 0.5f) + ec[i] + 0.5f);
            }
            if (d > 0) {
                blend(x, y, c, alpha * d);
            }
        }
    }
}

void Painter::image(const lv_img_dsc_t &img, int x, int y, const Fill &f)
{
    int w = img.header.w, h = img.header.h;
    Span s = span(x, y, x + w - 1, y + h - 1);
    for (int py = s.y0; py <= s.y1; py++) {
        Rgb c;
        float a;
        row(f, py, y, h, c, a);
        const uint8_t *src = img.data + (py - y) * w - x;
        for (int px = s.x0; px <= s.x1; px++) {
            if (src[px]) {
                blend(px, py, c, a * src[px] / 255.0f);
            }
        }
    }
}

// calls pixel(x, y, coverage) for every covered pixel inside of the clip rectangle
template <class F>
int Painter::glyphs(const lv_font_t &font, int x, int baseline, const char *s, float spacing, F &&pixel) const
{
    float pen = x;
    uint32_t i = 0;
    uint32_t letter = _lv_txt_encoded_next(s, &i);
    while (letter) {
        uint32_t next = _lv_txt_encoded_next(s, &i);
        lv_font_glyph_dsc_t g;
        if (lv_font_get_glyph_dsc(&font, &g, letter, next)) {
            const uint8_t *map = lv_font_get_glyph_bitmap(g.resolved_font ? g.resolved_font : &font, letter);
            int gx = (int) lroundf(pen) + g.ofs_x, gy = baseline - g.ofs_y - g.box_h;
            bool visible = gx < m_clip.x + m_clip.w && gx + g.box_w > m_clip.x && gy < m_clip.y + m_clip.h && gy + g.box_h > m_clip.y;
            if (map && g.bpp == 4 && visible) {
                uint32_t bit = 0;
                for (int row = 0; row < g.box_h; row++) {
                    for (int col = 0; col < g.box_w; col++, bit++) {
                        int v = bit & 1 ? map[bit >> 1] & 15 : map[bit >> 1] >> 4;
                        int px = gx + col, py = gy + row;
                        if (v && px >= m_clip.x && px < m_clip.x + m_clip.w && py >= m_clip.y && py < m_clip.y + m_clip.h) {
                            pixel(px, py, v / 15.0f);
                        }
                    }
                }
            }
            pen += g.adv_w + (next ? spacing : 0);
        }
        letter = next;
    }
    return (int) lroundf(pen) - x;
}

int Painter::textWidth(const lv_font_t &font, const char *s, float spacing)
{
    Painter p;
    p.m_clip = {0, 0, 0, 0};
    return p.glyphs(font, 0, 0, s, spacing, [](int, int, float) {});
}

int Painter::text(const lv_font_t &font, int x, int baseline, const char *s, const Fill &f, Align a, float spacing)
{
    int w = 0;
    if (a != Align::Left) {
        w = textWidth(font, s, spacing);
        x -= a == Align::Center ? w / 2 : w;
    }
    // the gradient covers the height of the digits
    float cap = (font.line_height - font.base_line) * 0.74f;
    return glyphs(font, x, baseline, s, spacing, [&](int px, int py, float v) {
        Rgb c;
        float alpha;
        row(f, py, baseline - cap, cap, c, alpha);
        blend(px, py, c, v * alpha);
    });
}

void Painter::textGlow(const lv_font_t &font, int x, int baseline, const char *s, Rgb c, float strength, Align a)
{
    static constexpr int R = 7; // blur
    int w = textWidth(font, s);
    if (a != Align::Left) {
        x -= a == Align::Center ? w / 2 : w;
    }
    Rect saved = m_clip;
    int h = font.line_height;
    clip({x - 2 * R, baseline - h - R, w + 4 * R, h + 3 * R});
    Rect area = m_clip;
    if (!area.w || !area.h) {
        m_clip = saved;
        return;
    }
    uint8_t *m = m_mask, *t = m_mask + W * H;
    for (int y = area.y; y < area.y + area.h; y++) {
        memset(m + y * W + area.x, 0, area.w);
    }
    glyphs(font, x, baseline, s, 0, [&](int px, int py, float v) { m[py * W + px] = (uint8_t) (v * 255); });
    // two box blurs in both directions
    auto blur = [](const uint8_t *src, uint8_t *dst, int n, int step) {
        int sum = 0;
        for (int i = 0; i < std::min<int>(n, R); i++) {
            sum += src[i * step];
        }
        for (int i = 0; i < n; i++) {
            if (i + R < n) {
                sum += src[(i + R) * step];
            }
            if (i - R - 1 >= 0) {
                sum -= src[(i - R - 1) * step];
            }
            dst[i * step] = (uint8_t) (sum / (2 * R + 1));
        }
    };
    for (int pass = 0; pass < 2; pass++) {
        for (int y = area.y; y < area.y + area.h; y++) {
            blur(m + y * W + area.x, t + y * W + area.x, area.w, 1);
        }
        for (int px = area.x; px < area.x + area.w; px++) {
            blur(t + area.y * W + px, m + area.y * W + px, area.h, W);
        }
    }
    clip(saved);
    int x0 = std::max(area.x, saved.x), x1 = std::min(area.x + area.w, saved.x + saved.w);
    int y0 = std::max(area.y, saved.y), y1 = std::min(area.y + area.h, saved.y + saved.h);
    for (int py = y0; py < y1; py++) {
        for (int px = x0; px < x1; px++) {
            if (uint8_t v = m[py * W + px]) {
                add(px, py, c, strength * v / 255.0f);
            }
        }
    }
}

} // namespace osm
