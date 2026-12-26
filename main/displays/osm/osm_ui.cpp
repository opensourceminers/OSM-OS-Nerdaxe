#include "osm_ui.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>

#ifdef ESP_PLATFORM
#include "esp_timer.h"
#endif

#include "images/osm_logo.h"
#include "osm_paint.h"

LV_FONT_DECLARE(osm_text11);
LV_FONT_DECLARE(osm_text13);
LV_FONT_DECLARE(osm_text16);
LV_FONT_DECLARE(osm_text20);
LV_FONT_DECLARE(osm_text28);
LV_FONT_DECLARE(osm_num40);
LV_FONT_DECLARE(osm_num96); // digits, ".", "-" and ":" only
LV_FONT_DECLARE(osm_icon14);
LV_FONT_DECLARE(osm_icon40); // alert, pause, power only

namespace osm {
namespace {

// Orange is the brand and the hashrate, nothing else. Yellow: attention, red: fault.
constexpr Rgb ORANGE = hex(0xFF6500);
constexpr Rgb EMBER = hex(0x8A2C00);
constexpr Rgb AMBER = hex(0xFFB04A);
constexpr Rgb WHITE = hex(0xFFFFFF);
constexpr Rgb SOFT = hex(0xD8D4D0);
constexpr Rgb GRAY = hex(0xA39E9A);
constexpr Rgb DIM = hex(0x5C5854);
constexpr Rgb GREEN = hex(0x34C759);
constexpr Rgb YELLOW = hex(0xFFCC00);
constexpr Rgb RED = hex(0xFF453A);
constexpr Rgb BLACK = hex(0x000000);
constexpr Rgb GOLD = hex(0xFFC53D);

constexpr float PI = 3.14159265f;

// the chip temperature turns yellow this many degrees below the shutdown temperature
constexpr int TEMP_WARN_MARGIN = 5;
// time after the start in which a missing pool connection is not a fault yet
constexpr uint32_t POOL_START_S = 60;

constexpr int FRAME_MS = 40;
constexpr int COUNT_UP_MS = 900;
constexpr int PULSE_MS = 1100;

namespace icon {
constexpr const char *TEMP = "\xEE\x86\x86";
constexpr const char *FAN = "\xEE\x8D\xB9";
constexpr const char *POWER = "\xEE\x86\xB4";
constexpr const char *GAUGE = "\xEE\x86\xBF";
constexpr const char *TROPHY = "\xEE\x8D\xB3";
constexpr const char *ALERT = "\xEE\x86\x93";
constexpr const char *PAUSE = "\xEE\x84\xAE";
constexpr const char *SWITCH = "\xEE\x85\x80";
constexpr const char *BITCOIN = "\xEE\x81\x9B";
constexpr const char *ACTIVITY = "\xEE\x80\xB8";
constexpr const char *LAYERS = "\xEE\x94\xA9";
} // namespace icon

struct Slot
{
    lv_obj_t *scr = nullptr;
    lv_obj_t *canvas = nullptr;
    lv_color_t *px = nullptr;
    uint8_t *back = nullptr; // the parts of the page that do not change
    int page = -1;
    uint32_t shownAt = 0;
};

struct Qr
{
    uint8_t *m = nullptr;
    int n = 0;
};

Painter P;
Slot s_slot[2];
int s_cur = 0;
osm_data_t D;
bool s_ready = false;
bool s_haveData = false;
bool s_running = true;
lv_timer_t *s_timer = nullptr;
Qr s_qr[OSM_PAGE_COUNT];

char s_device[32] = "", s_version[32] = "", s_ip[24] = "", s_ssid[40] = "", s_log[160] = "";
char s_status[48] = "Starting...";

// values on their way to the measured ones
// something changed: the next tick paints (only the LVGL task paints, the callers may have small stacks)
bool s_dirty = false, s_dirtyBack = false, s_dirtyOverlay = false;

float s_hash = 0, s_hashFrom = 0;
uint32_t s_hashAt = 0;
uint32_t s_pulseAt = 0; // last accepted share
bool s_pulse = false;
uint32_t s_dataAt = 0;

// fault, pause and block pages, on LVGL's top layer
struct Overlay
{
    lv_obj_t *canvas = nullptr;
    lv_color_t *px = nullptr;
};
Overlay s_over;
bool s_faultOn = false, s_blockOn = false;
int s_fault = 0, s_faultTemp = 0;
uint32_t s_faultCode = 0, s_blockHeight = 0, s_blockAt = 0;

lv_obj_t *s_box = nullptr;
lv_color_t *s_boxPx = nullptr;
char s_boxText[32] = "";
int s_boxStep = -1;

// LVGL's time stands still while something is painted
uint32_t millis()
{
#ifdef ESP_PLATFORM
    return (uint32_t) (esp_timer_get_time() / 1000);
#else
    return lv_tick_get();
#endif
}

// ------------------------------------------------------------------ numbers

float ease(float t)
{
    t = 1 - clamp01(t);
    return 1 - t * t * t;
}

float easeInOut(float t)
{
    t = clamp01(t);
    return t * t * (3 - 2 * t);
}

// progress of a part of an animation
float part(uint32_t now, uint32_t from, uint32_t to)
{
    return now <= from ? 0 : now >= to ? 1 : (float) (now - from) / (to - from);
}

// 578344884237 -> "578G"
void fmtDiff(char *buf, size_t len, double v, const char *gap = "")
{
    static const char suffix[] = {0, 'k', 'M', 'G', 'T', 'P', 'E'};
    size_t i = 0;
    while (v >= 999.5 && i + 1 < sizeof(suffix)) {
        v /= 1000.0;
        i++;
    }
    int digits = (i == 0 || v >= 99.95) ? 0 : (v >= 9.995 ? 1 : 2);
    if (i == 0) {
        snprintf(buf, len, "%.0f", v);
    } else {
        snprintf(buf, len, "%.*f%s%c", digits, v, gap, suffix[i]);
    }
}

// 56484 -> "56 484" / "56,484"
void fmtGroups(char *buf, size_t len, uint64_t v, char separator)
{
    char digits[24];
    int n = snprintf(digits, sizeof(digits), "%" PRIu64, v);
    size_t out = 0;
    for (int i = 0; i < n && out + 2 < len; i++) {
        if (i && (n - i) % 3 == 0) {
            buf[out++] = separator;
        }
        buf[out++] = digits[i];
    }
    buf[out] = 0;
}

void fmtUptime(char *buf, size_t len, uint32_t s)
{
    unsigned days = s / 86400, hours = s % 86400 / 3600, minutes = s % 3600 / 60;
    if (days) {
        snprintf(buf, len, "%ud %uh", days, hours);
    } else {
        snprintf(buf, len, "%uh %02um", hours, minutes);
    }
}

void fmtHash(char *buf, size_t len, float ghs)
{
    float ths = ghs / 1000.0f;
    snprintf(buf, len, "%.*f", ths >= 99.995f ? 1 : 2, ths);
}

// ------------------------------------------------------------------ building blocks

Rgb ramp(float t)
{
    return t < 0.55f ? mix(EMBER, ORANGE, t / 0.55f) : mix(ORANGE, AMBER, (t - 0.55f) / 0.45f);
}

Rgb grayRamp(float t)
{
    return mix(hex(0x4A4846), hex(0xC0BCB8), t);
}

bool online()
{
    return D.pool_connected || !D.show_pool;
}

// green = connected, red = no pool; gray while the miner is still starting
Rgb poolColor()
{
    return D.pool_connected ? GREEN : D.uptime < POOL_START_S ? DIM : RED;
}

void glass(float x, float y, float w, float h, float r = 8)
{
    P.rrect(x, y, w, h, r, Fill(WHITE, WHITE, 0.105f, 0.055f));
    P.rrectBorder(x, y, w, h, r, 1, Fill(WHITE, WHITE, 0.20f, 0.05f));
}

void caption(int x, int baseline, const char *s, Align a = Align::Left, Rgb c = GRAY)
{
    P.text(osm_text11, x, baseline, s, Fill(c), a);
}

// texts that are too long end with "..."
void textFit(const lv_font_t &font, int x, int baseline, int width, const char *s, const Fill &f)
{
    char buf[80];
    snprintf(buf, sizeof(buf), "%s", s);
    size_t n = strlen(buf);
    while (n > 1 && Painter::textWidth(font, buf) > width) {
        n--;
        snprintf(buf + n, sizeof(buf) - n, "\xE2\x80\xA6");
    }
    P.text(font, x, baseline, buf, f);
}

void microBar(float x, float y, float w, float fraction, Rgb c)
{
    P.rrect(x, y, w, 3, 1.5f, Fill(WHITE, 0.12f));
    float f = std::max(3.0f, w * clamp01(fraction));
    P.rrect(x, y, f, 3, 1.5f, Fill(c));
    P.glow(x + f - 1.5f, y + 1.5f, 8, 6, c, 0.35f);
}

// which page: a pill moves along the dots
void pageDots(int current)
{
    constexpr int N = 5, GAP = 9;
    float x = W / 2 - (N * GAP + 5) / 2.0f;
    for (int i = 0; i < N; i++) {
        bool on = i == current;
        float w = on ? 12 : 4;
        P.rrect(x, 164.5f, w, 3, 1.5f, on ? Fill(ORANGE) : Fill(WHITE, 0.24f));
        x += w + GAP - 4;
    }
}

void backdrop(float gx, float gy, Rgb light = ORANGE, float strength = 0.17f)
{
    P.clear(hex(0x040302));
    P.glow(gx, gy, 230, 170, light, strength);
    P.glow(W - gx, H + 40, 220, 120, light, strength * 0.35f);
}

void header(const char *title, bool logo = true)
{
    int x = 9;
    if (logo) {
        P.image(osm_img_cube, 8, 4, Fill(AMBER, ORANGE));
        x = 29;
    }
    P.text(osm_text13, x, 17, title, Fill(WHITE));
    // a line of light that fades out to the right
    for (int px = 8; px < W - 8; px++) {
        float t = (px - 8) / (float) (W - 16);
        P.rect(px, 23, 1, 1, Fill(mix(ORANGE, WHITE, clamp01(t * 2.5f)), 0.75f * (1 - t) * (1 - t) + 0.07f));
    }
}

void statusIcons()
{
    int x = 314;
    if (D.net == OSM_NET_WIFI) {
        int level = D.rssi >= -55 ? 4 : D.rssi >= -67 ? 3 : D.rssi >= -75 ? 2 : D.rssi > -90 ? 1 : 0;
        x -= 15;
        for (int i = 0; i < 4; i++) {
            float h = 3.5f + 2.5f * i;
            P.rrect(x + 4 * i, 16 - h, 3, h, 1, i < level ? Fill(WHITE) : Fill(WHITE, 0.22f));
        }
    } else {
        x -= P.text(osm_text11, x, 16, D.net == OSM_NET_CAN ? "CAN" : "LAN", Fill(WHITE), Align::Right);
    }
    if (D.show_pool) {
        Rgb c = poolColor();
        x -= 9;
        const char *t = "POOL";
        int w = Painter::textWidth(osm_text11, t);
        P.text(osm_text11, x - w, 16, t, Fill(mix(c, WHITE, 0.35f)), Align::Left);
        x -= w + 8;
        P.glow(x, 12, 9, 9, c, 0.45f);
        P.disc(x, 12, 3, c);
    }
}

// The hashrate of the last hour with a glowing line; the area below fades out.
// The curve is scaled to its own range: at least 2 % of the hashrate, and the lowest 3 % of the
// points do not count, so that a single dip does not flatten it.
struct ChartScale
{
    float lo = 0, hi = 1;
    bool valid = false;
};
ChartScale s_scale;
float s_smooth[OSM_CHART_POINTS];

void prepareChart()
{
    static float sorted[OSM_CHART_POINTS];
    int n = 0;
    for (int i = 0; i < OSM_CHART_POINTS; i++) {
        float sum = 0;
        int k = 0;
        for (int j = i - 1; j <= i + 1; j++) {
            if (D.chart[i] >= 0 && j >= 0 && j < OSM_CHART_POINTS && D.chart[j] >= 0) {
                int weight = j == i ? 2 : 1;
                sum += D.chart[j] * weight;
                k += weight;
            }
        }
        s_smooth[i] = k ? sum / k : -1;
        if (k) {
            sorted[n++] = s_smooth[i];
        }
    }
    s_scale.valid = n >= 2;
    if (!s_scale.valid) {
        return;
    }
    std::sort(sorted, sorted + n);
    float hi = sorted[n - 1], lo = sorted[n * 3 / 100];
    float span = std::max({hi - lo, 0.02f * hi, 1.0f}), mid = (hi + lo) / 2;
    s_scale.lo = mid - span * 0.62f;
    s_scale.hi = mid + span * 0.52f;
}

// height of the curve at t (0..1); false: no data there
bool chartAt(float t, float &v)
{
    float p = clamp01(t) * (OSM_CHART_POINTS - 1);
    int i = std::min((int) p, OSM_CHART_POINTS - 2);
    float a = s_smooth[i], b = s_smooth[i + 1];
    if (a < 0 || b < 0) {
        return false;
    }
    v = clamp01((a + (b - a) * (p - i) - s_scale.lo) / (s_scale.hi - s_scale.lo));
    return true;
}

// the end of the curve (now); false: nothing to show
bool chartEnd(float x, float y, float w, float h, Point &p)
{
    float v;
    if (!s_scale.valid || !chartAt(1, v)) {
        return false;
    }
    p = {x + w - 1, y + (1 - v) * (h - 2) + 1};
    return true;
}

void chart(float x, float y, float w, float h, float bottom, float alpha, float width)
{
    if (!s_scale.valid) {
        return;
    }
    Rect c = P.clip();
    bool color = online();
    int from = std::max((int) x, c.x - 6), to = std::min((int) (x + w), c.x + c.w + 6);
    // area
    for (int px = std::max(from, c.x); px < std::min(to, c.x + c.w); px++) {
        float t = (px - x) / (w - 1), v;
        if (!chartAt(t, v)) {
            continue;
        }
        float top = y + (1 - v) * (h - 2) + 1;
        Rgb col = color ? ramp(0.25f + 0.55f * t) : grayRamp(t);
        P.rect(px, top, 1, bottom - top, Fill(col, col, 0.42f * alpha * (0.45f + 0.55f * t), 0));
    }
    // line: light below, the bright core on top
    for (int pass = 0; pass < 2; pass++) {
        Point last = {0, 0};
        bool have = false;
        for (int px = from; px < to; px += 2) {
            float t = (px - x) / (w - 1), v;
            if (!chartAt(t, v)) {
                have = false;
                continue;
            }
            Point p = {(float) px, y + (1 - v) * (h - 2) + 1};
            if (have) {
                Rgb col = color ? ramp(0.35f + 0.65f * t) : grayRamp(t);
                if (pass == 0) {
                    P.line(last, p, 11, col, 0.075f * alpha, true);
                } else {
                    P.line(last, p, width, col, alpha);
                }
            }
            last = p;
            have = true;
        }
    }
}

// a point that sends out a wave every 1.6 s
void beacon(Point p, Rgb c, uint32_t now)
{
    float t = (now % 1600) / 1600.0f;
    P.glow(p.x, p.y, 9, 9, c, 0.55f);
    P.ring(p.x, p.y, 2 + 6 * ease(t), 1.2f, c, 0.8f * (1 - t));
    P.disc(p.x, p.y, 2.2f, WHITE);
}

constexpr float SWEEP = 270;
constexpr float BLOOM = 17; // reach of the light around the gauge

// Distance and angle of the pixels around a gauge, computed once: the ring is animated.
struct Polar
{
    uint16_t dist;  // 1/256 pixel
    uint16_t angle; // 1/128 degree, 0 = start of the gauge
};
constexpr int POLAR = 160;
Polar *s_polar = nullptr;

Polar polarAt(float dx, float dy)
{
    float deg = atan2f(dy, dx) * 180 / PI - 135;
    if (deg < 0) {
        deg += 360;
    }
    return {(uint16_t) std::min(65535.0f, sqrtf(dx * dx + dy * dy) * 256), (uint16_t) (deg * 128)};
}

// Ring from 7:30 to 4:30. fraction: lit part, shine 0..1: the whole ring lights up green.
// The center has to be on whole pixels and stay the same (see s_polar).
void gauge(int cx, int cy, float r, float width, float fraction, bool color, float shine)
{
    constexpr int HALF = POLAR / 2;
    if (!s_polar) {
        s_polar = (Polar *) pictureAlloc(POLAR * POLAR * sizeof(Polar));
        for (int i = 0; s_polar && i < POLAR * POLAR; i++) {
            s_polar[i] = polarAt(i % POLAR - HALF + 0.5f, i / POLAR - HALF + 0.5f);
        }
    }
    const Rect c = P.clip();
    const int reach = std::min(HALF, (int) (r + BLOOM) + 1);
    const int x0 = std::max(c.x, cx - reach), x1 = std::min(c.x + c.w, cx + reach);
    const int y0 = std::max(c.y, cy - reach), y1 = std::min(c.y + c.h, cy + reach);
    const float toPx = r * PI / 180, half = width / 2;
    const float end = SWEEP * clamp01(fraction);
    const bool lit = end > 0.5f;

    // colours along the ring. The light fades as green and changes its colour late and quickly:
    // halfway between orange and green is a muddy olive
    const float tint = easeInOut(shine / 0.35f);
    constexpr int STEPS = 64;
    static Rgb body[STEPS + 1], light[STEPS + 1];
    for (int i = 0; i <= STEPS; i++) {
        float t = i / (float) STEPS;
        Rgb base = color ? ramp(t) : grayRamp(t);
        Rgb green = mix(hex(0x1FA84A), hex(0x7DFFA6), t);
        body[i] = mix(base, green, tint);
        light[i] = mix(base, GREEN, tint);
    }
    const Rgb track = mix(WHITE, GREEN, tint);
    const float trackAlpha = 0.09f + 0.16f * shine;

    for (int y = y0; y < y1; y++) {
        for (int x = x0; x < x1; x++) {
            Polar p = s_polar ? s_polar[(y - cy + HALF) * POLAR + x - cx + HALF] : polarAt(x - cx + 0.5f, y - cy + 0.5f);
            float across = p.dist / 256.0f - r;
            if (across > BLOOM || across < -BLOOM) {
                continue;
            }
            float deg = p.angle / 128.0f;
            // pixels beyond the ends, for the round caps
            float before = 360 - deg;
            float pastTrack = deg <= SWEEP ? 0 : std::min(deg - SWEEP, before) * toPx;
            float pastEnd = deg <= end ? 0 : std::min(deg - end, before) * toPx;
            float away = fabsf(across);
            int step = (int) (std::min(deg, end) / SWEEP * STEPS + 0.5f);
            if (deg > end && before < deg - end) {
                step = 0;
            }

            // the light: strongest at the end of the lit part
            float d2 = lit ? (across * across + pastEnd * pastEnd) / (BLOOM * BLOOM) : 1;
            if (d2 < 1) {
                float k = 1 - d2;
                float strength = 0.07f + 0.17f * step / STEPS + 0.30f * shine;
                P.add(x, y, light[step], strength * k * k * k);
            }
            if (away > half + 0.5f) {
                continue;
            }
            float cover = pastTrack > 0 ? sqrtf(across * across + pastTrack * pastTrack) : away;
            cover = clamp01(half + 0.5f - cover);
            if (cover > 0) {
                P.blend(x, y, BLACK, cover * 0.35f);
                P.blend(x, y, track, cover * trackAlpha);
            }
            if (!lit) {
                continue;
            }
            float on = clamp01(half + 0.5f - (pastEnd > 0 ? sqrtf(across * across + pastEnd * pastEnd) : away));
            if (on > 0) {
                // round like a tube: bright along the middle, darker at the edges
                float v = across / half;
                Rgb col = mix(body[step], BLACK, 0.34f * v * v);
                float gloss = clamp01(1 - fabsf(v - 0.25f) * 2.2f);
                col = mix(col, WHITE, gloss * (0.20f + 0.22f * shine));
                P.blend(x, y, col, on);
            }
        }
    }
    // the bright end
    if (lit) {
        float at = (135 + end) * PI / 180;
        float ex = cx + r * cosf(at), ey = cy + r * sinf(at);
        P.glow(ex, ey, 12, 12, light[(int) (end / SWEEP * STEPS)], 0.45f);
        P.disc(ex, ey, half - 2, WHITE, color ? 0.92f : 0.5f);
    }
}

// ------------------------------------------------------------------ the cube

struct CubeStyle
{
    Rgb edge = ORANGE;
    Rgb light = AMBER;
    float width = 3;
    float alpha = 1;
    float core = 0.5f; // light inside
};

// The cube of the logo in three dimensions. yaw 45, pitch 35.26 is the view of the logo.
void cube(float cx, float cy, float half, float yaw, float pitch, const CubeStyle &st)
{
    static const int8_t corner[8][3] = {{-1, -1, -1}, {1, -1, -1}, {1, 1, -1}, {-1, 1, -1}, {-1, -1, 1}, {1, -1, 1}, {1, 1, 1}, {-1, 1, 1}};
    static const uint8_t face[6][4] = {{0, 1, 2, 3}, {4, 5, 6, 7}, {0, 1, 5, 4}, {3, 2, 6, 7}, {0, 3, 7, 4}, {1, 2, 6, 5}};
    static const int8_t normal[6][3] = {{0, 0, -1}, {0, 0, 1}, {0, -1, 0}, {0, 1, 0}, {-1, 0, 0}, {1, 0, 0}};
    static const uint8_t edge[12][4] = {// corners, faces
                                        {0, 1, 0, 2}, {1, 2, 0, 5}, {2, 3, 0, 3}, {3, 0, 0, 4}, {4, 5, 1, 2}, {5, 6, 1, 5},
                                        {6, 7, 1, 3}, {7, 4, 1, 4}, {0, 4, 2, 4}, {1, 5, 2, 5}, {2, 6, 3, 5}, {3, 7, 3, 4}};
    float sy = sinf(yaw * PI / 180), cyw = cosf(yaw * PI / 180);
    float sp = sinf(pitch * PI / 180), cp = cosf(pitch * PI / 180);
    // y up, the viewer looks along -z
    auto turn = [&](float x, float y, float z, float &ox, float &oy, float &oz) {
        float x1 = x * cyw + z * sy, z1 = -x * sy + z * cyw;
        ox = x1;
        oy = y * cp - z1 * sp;
        oz = y * sp + z1 * cp;
    };
    Point p[8];
    for (int i = 0; i < 8; i++) {
        float x, y, z;
        turn(corner[i][0], corner[i][1], corner[i][2], x, y, z);
        p[i] = {cx + x * half, cy - y * half};
    }
    bool front[6];
    float shade[6];
    for (int i = 0; i < 6; i++) {
        float x, y, z;
        turn(normal[i][0], normal[i][1], normal[i][2], x, y, z);
        front[i] = z > 0.001f;
        shade[i] = clamp01(0.25f + 0.75f * (0.35f * x + 0.75f * y + 0.45f * z)); // light from the upper right
    }
    auto drawEdge = [&](int i, Rgb c, float alpha, bool light) {
        const Point &a = p[edge[i][0]], &b = p[edge[i][1]];
        if (light) {
            P.line(a, b, st.width * 3 + 7, c, alpha, true);
        } else {
            P.line(a, b, st.width, c, alpha);
        }
    };
    for (int i = 0; i < 12; i++) {
        if (!front[edge[i][2]] && !front[edge[i][3]]) {
            drawEdge(i, st.edge, 0.28f * st.alpha, false);
        }
    }
    P.glow(cx, cy, half * 1.25f, half * 1.25f, st.light, st.core * st.alpha);
    for (int i = 0; i < 6; i++) {
        if (front[i]) {
            Point q[4] = {p[face[i][0]], p[face[i][1]], p[face[i][2]], p[face[i][3]]};
            P.poly(q, 4, mix(mix(st.edge, BLACK, 0.55f), st.light, shade[i]), (0.10f + 0.38f * shade[i]) * st.alpha);
        }
    }
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < 12; i++) {
            if (front[edge[i][2]] || front[edge[i][3]]) {
                drawEdge(i, pass ? st.edge : st.light, (pass ? 1.0f : 0.13f) * st.alpha, pass == 0);
            }
        }
    }
}

// ------------------------------------------------------------------ QR codes

// White field of size x size with the code in the middle
void qr(int page, float x, float y, float size)
{
    P.rrect(x, y, size, size, 6, Fill(WHITE));
    const Qr &q = s_qr[page];
    if (!q.m || q.n <= 0) {
        return;
    }
    // two light modules around the code at least
    int scale = std::max(1, (int) size / (q.n + 4));
    float o = (size - scale * q.n) / 2;
    for (int r = 0; r < q.n; r++) {
        for (int c = 0; c < q.n; c++) {
            if (q.m[r * q.n + c]) {
                P.rect(floorf(x + o) + c * scale, floorf(y + o) + r * scale, scale, scale, Fill(BLACK));
            }
        }
    }
}

// ------------------------------------------------------------------ pages

// Each page has a fixed part and a part that is painted again when values or animations change.
struct Page
{
    void (*back)();
    void (*front)(uint32_t now, uint32_t shown);
    // the area to be animated now (empty: nothing)
    Rect (*animate)(uint32_t now, uint32_t shown);
};

const Rect NONE = {0, 0, 0, 0};
const Rect ALL = {0, 0, W, H};

bool counting(uint32_t now)
{
    return now - s_hashAt < COUNT_UP_MS + FRAME_MS;
}

float pulse(uint32_t now)
{
    return s_pulse && now - s_pulseAt < PULSE_MS ? (now - s_pulseAt) / (float) PULSE_MS : 0;
}

// The green light of an accepted share: quickly on, slowly off. Painting the gauge takes too long
// for a smooth light, so it is painted in three steps of brightness and the frames are faded
// between them.
constexpr int SHINE_UP_MS = 220;
constexpr int SHINE_MS = 1200;
constexpr int SHINE_KEYS = 3;
constexpr float SHINE_KEY[SHINE_KEYS] = {0, 0.35f, 1}; // at 0.35 the colour is green, see gauge()
uint8_t *s_shineKey[SHINE_KEYS] = {};
bool s_shineNew = false; // a share, its light has not started yet
bool s_shineOn = false;
uint32_t s_shineAt = 0;
uint32_t s_shineKeysAt = 0;
float s_shineFrom = 0;  // a share during the light starts from the present brightness
float s_shinePaint = 0; // for homeFront()

float shine(uint32_t now)
{
    uint32_t t = now - s_shineAt;
    if (!s_shineOn || t >= SHINE_MS) {
        return 0;
    }
    if (t < SHINE_UP_MS) {
        return s_shineFrom + (1 - s_shineFrom) * easeInOut(t / (float) SHINE_UP_MS);
    }
    return 1 - easeInOut(part(t, SHINE_UP_MS, SHINE_MS));
}

// --- start: the cube flies in, turns into the logo

void startBack()
{
    P.clear(BLACK);
    P.glow(160, 60, 210, 130, ORANGE, 0.15f);
}

void startFront(uint32_t, uint32_t t)
{
    constexpr float CX = 160, CY = 53;
    float spin = ease(part(t, 0, 1500));
    float logo = easeInOut(part(t, 1350, 1650));
    if (logo < 1) {
        CubeStyle st;
        st.width = 3 + 4.5f * spin;
        st.alpha = clamp01(t / 350.0f) * (1 - logo);
        st.core = 0.75f;
        cube(CX, CY, 8 + 18 * spin, 45 + 450 * (1 - spin), 35.26f - 25 * (1 - spin), st);
    }
    if (logo > 0) {
        P.glow(CX, CY, 90, 80, ORANGE, 0.22f * logo);
        P.image(osm_img_start_cube, (int) CX - 39, (int) CY - 45, Fill(mix(ORANGE, AMBER, 0.45f), ORANGE, logo, logo));
    }
    // shock wave
    float wave = part(t, 1500, 2200);
    if (wave > 0 && wave < 1) {
        P.ring(CX, CY, 44 + 130 * ease(wave), 2.5f, AMBER, 0.55f * (1 - wave));
        P.ring(CX, CY, 44 + 100 * ease(wave), 7, ORANGE, 0.16f * (1 - wave));
    }
    float word = ease(part(t, 1600, 2100));
    if (word > 0) {
        P.image(osm_img_start_word, 66, 104 + (int) lroundf(9 * (1 - word)), Fill(WHITE, SOFT, word, word));
    }
    float name = ease(part(t, 1900, 2400));
    if (name > 0) {
        P.text(osm_text16, 160, 146, s_device, Fill(GRAY, name), Align::Center);
        P.text(osm_text11, 160, 160, s_version, Fill(DIM, name), Align::Center);
    }
    float w = W * easeInOut(part(t, 0, 2900));
    P.rect(0, 167, w, 3, Fill(ORANGE));
    P.glow(w, 168, 40, 14, AMBER, 0.8f * (1 - part(t, 2700, 3000)));
}

Rect startAnimate(uint32_t, uint32_t t)
{
    return t < 3100 ? ALL : NONE;
}

// --- connect

constexpr int CUBE_X = 34, CUBE_Y = 118;

void connectBack()
{
    backdrop(90, 20);
    header(s_device);
    glass(6, 30, 206, 58);
    P.image(osm_img_head_cube, 14 + OSM_IMG_HEAD_CUBE_X, 36 + OSM_IMG_HEAD_CUBE_Y, Fill(AMBER, ORANGE));
    P.image(osm_img_head_word, 14 + OSM_IMG_HEAD_WORD_X, 36 + OSM_IMG_HEAD_WORD_Y, Fill(WHITE));
    glass(6, 94, 206, 48);
    P.text(osm_text11, 9, 159, "UI based on NerdOS by @bitmaker", Fill(DIM));
    glass(218, 30, 96, 134);
    caption(266, 44, "DONATE", Align::Center);
    qr(OSM_PAGE_CONNECT, 225, 51, 82);
    P.text(osm_text13, 266, 146, "Scan me", Fill(WHITE), Align::Center);
    caption(266, 158, "BTCPAY", Align::Center, ORANGE);
}

void connectFront(uint32_t now, uint32_t)
{
    CubeStyle st;
    st.width = 2;
    st.core = 0.35f;
    cube(CUBE_X, CUBE_Y, 10, now * 0.12f, 28, st);
    caption(62, 112, "STATUS");
    textFit(osm_text13, 62, 129, 144, s_status, Fill(WHITE));
    P.text(osm_text11, 311, 17, s_version, Fill(GRAY), Align::Right);
}

Rect connectAnimate(uint32_t, uint32_t)
{
    return {CUBE_X - 22, CUBE_Y - 22, 44, 44};
}

// --- portal

void portalBack()
{
    backdrop(250, 60);
    header("WIFI SETUP");
    P.text(osm_text20, 9, 47, "Let's connect", Fill(WHITE));
    static const char *const steps[3] = {"Scan the code to join the WiFi", "Open 192.168.4.1 in a browser", "Enter your WiFi and pool"};
    for (int i = 0; i < 3; i++) {
        int y = 66 + 19 * i;
        char n[2] = {(char) ('1' + i), 0};
        P.disc(16, y - 4, 7, ORANGE, 0.22f);
        P.ring(16, y - 4, 7, 1, ORANGE, 0.9f);
        P.text(osm_text11, 16, y, n, Fill(AMBER), Align::Center);
        P.text(osm_text11, 29, y, steps[i], Fill(SOFT));
    }
    glass(6, 121, 182, 43);
    caption(15, 136, "WIFI NETWORK");
    glass(196, 32, 118, 132, 10);
    qr(OSM_PAGE_PORTAL, 202, 38, 106);
}

void portalFront(uint32_t, uint32_t)
{
    textFit(osm_text16, 15, 155, 166, s_ssid, Fill(AMBER, ORANGE));
    caption(255, 157, "SCAN TO JOIN", Align::Center);
}

// --- home

constexpr float GX = 72, GY = 97, GR = 57;
constexpr Rect GAUGE = {0, 28, 146, 136};
constexpr float CHX = 149, CHY = 52, CHW = 164, CHH = 23;

constexpr int TX[2] = {148, 233}, TY[2] = {84, 124}, TW = 81, TH = 36;

void homeBack()
{
    backdrop(GX, 95);
    header(s_device);
    glass(CHX - 1, 30, CHW + 2, 50);
    static const char *const icons[4] = {icon::TEMP, icon::FAN, icon::POWER, icon::GAUGE};
    static const char *const units[4] = {("\xC2\xB0"
                                          "C"),
                                         "RPM", "W", "J/TH"};
    for (int i = 0; i < 4; i++) {
        int x = TX[i & 1], y = TY[i >> 1];
        glass(x, y, TW, TH);
        // icon above the unit, the number has the rest of the tile
        P.text(osm_icon14, x + 18, y + 17, icons[i], Fill(SOFT), Align::Center);
        P.text(osm_text11, x + 18, y + 29, units[i], Fill(GRAY), Align::Center);
    }
}

// bar: along the lower edge
void tileValue(int i, const char *value, Rgb c = WHITE, float bar = -1, Rgb barColor = GRAY)
{
    int x = TX[i & 1], y = TY[i >> 1];
    bool wide = Painter::textWidth(osm_text20, value) > TW - 40;
    P.text(wide ? osm_text16 : osm_text20, x + TW - 8, y + (wide ? 23 : 24), value, Fill(c), Align::Right);
    if (bar >= 0) {
        microBar(x + 8, y + TH - 4, TW - 16, bar, barColor);
    }
}

Rgb tempColor()
{
    return D.chip_temp >= D.chip_temp_limit - TEMP_WARN_MARGIN ? YELLOW : GREEN;
}

void fmtTemp(char *buf, size_t len)
{
    if (D.chip_temp > 0) {
        snprintf(buf, len, "%.0f", D.chip_temp);
    } else {
        snprintf(buf, len, "--");
    }
}

void fmtEfficiency(char *buf, size_t len)
{
    float ths = D.hashrate / 1000.0f;
    if (ths > 0 && D.power > 0 && D.power / ths < 1000) {
        snprintf(buf, len, "%.1f", D.power / ths);
    } else {
        snprintf(buf, len, "--");
    }
}

void homeFront(uint32_t now, uint32_t)
{
    char buf[32];
    Rect c = P.clip();
    const Rgb hashTop = online() ? AMBER : SOFT, hashBottom = online() ? ORANGE : GRAY;
    if (c.x < GAUGE.x + GAUGE.w) {
        // without a pool the last hashrate is only a memory: gray
        float full = D.hashrate_expected > 0 ? D.hashrate_expected : std::max(D.hashrate_1h, D.hashrate);
        gauge((int) GX, (int) GY, GR, 9, full > 0 ? s_hash / full : 0, online(), s_shinePaint);
        fmtHash(buf, sizeof(buf), s_hash);
        const lv_font_t &font = Painter::textWidth(osm_num40, buf) > 92 ? osm_text28 : osm_num40;
        P.textGlow(font, (int) GX, 104, buf, hashBottom, 0.35f, Align::Center);
        P.text(font, (int) GX, 104, buf, Fill(hashTop, hashBottom), Align::Center);
        P.text(osm_text13, (int) GX, 121, "TH/s", Fill(GRAY), Align::Center);
        caption((int) GX, 145, "1 H AVG", Align::Center);
        if (D.hashrate_1h > 0) {
            fmtHash(buf, sizeof(buf), D.hashrate_1h);
        } else {
            snprintf(buf, sizeof(buf), "--");
        }
        P.text(osm_text13, (int) GX, 158, buf, Fill(WHITE), Align::Center);
    }
    if (c.y < 24) {
        P.text(osm_text11, 230, 16, s_ip, Fill(GRAY), Align::Right);
        statusIcons();
    }
    if (c.x + c.w > CHX) {
        P.text(osm_icon14, (int) CHX + 8, 47, icon::TROPHY, Fill(GRAY));
        caption((int) CHX + 26, 45, "BEST SHARE");
        fmtDiff(buf, sizeof(buf), D.best_diff);
        P.text(osm_text13, (int) (CHX + CHW) - 8, 45, buf, Fill(WHITE), Align::Right);
        chart(CHX + 1, CHY, CHW - 12, CHH, 79, 1, 1.7f);
        Point p;
        if (chartEnd(CHX + 1, CHY, CHW - 12, CHH, p)) {
            beacon(p, online() ? AMBER : GRAY, now);
        }
        fmtTemp(buf, sizeof(buf));
        Rgb t = tempColor();
        tileValue(0, buf, t.b == GREEN.b ? WHITE : t, (D.chip_temp - 20) / std::max(1, (int) D.chip_temp_limit - 20), t);
        snprintf(buf, sizeof(buf), "%d", (int) D.fan_rpm);
        tileValue(1, buf, WHITE, D.fan_percent / 100.0f, SOFT);
        snprintf(buf, sizeof(buf), "%.*f", D.power >= 99.95f ? 0 : 1, D.power);
        tileValue(2, buf);
        fmtEfficiency(buf, sizeof(buf));
        tileValue(3, buf);
    }
    pageDots(0);
}

Rect homeAnimate(uint32_t now, uint32_t)
{
    Rect r = NONE;
    if (counting(now)) {
        r = GAUGE;
    }
    Point p;
    // the wave of the end point, every second frame
    if (!r.w && (now / FRAME_MS) % 2 == 0 && chartEnd(CHX + 1, CHY, CHW - 12, CHH, p)) {
        r = {(int) p.x - 11, (int) p.y - 11, 23, 23};
    }
    return r;
}

// --- large hashrate

constexpr float FCY = 78, FCH = 38;

void focusBack()
{
    backdrop(160, 50, ORANGE, 0.20f);
    P.image(osm_img_cube, 8, 5, Fill(AMBER, ORANGE));
}

void focusFront(uint32_t, uint32_t)
{
    char buf[32];
    Rect c = P.clip();
    chart(0, FCY, W, FCH, 136, 0.62f, 1.8f);
    const Rgb top = online() ? hex(0xFFC477) : SOFT, bottom = online() ? ORANGE : GRAY;
    fmtHash(buf, sizeof(buf), s_hash);
    int w = Painter::textWidth(osm_num96, buf), u = Painter::textWidth(osm_text20, "TH/s");
    int x = (W - w - 8 - u) / 2;
    if (c.y < 100) {
        P.textGlow(osm_num96, x, 88, buf, bottom, 0.5f);
        P.text(osm_num96, x, 88, buf, Fill(top, bottom));
        P.text(osm_text20, x + w + 8, 52, "TH/s", Fill(SOFT));
    }
    if (c.y < 24) {
        statusIcons();
    }
    if (c.y + c.h > 118) {
        // three values on a dark glass
        P.rrect(6, 122, 308, 42, 9, Fill(hex(0x0A0806), 0.78f));
        glass(6, 122, 308, 42, 9);
        fmtTemp(buf, sizeof(buf));
        Rgb t = tempColor();
        auto value = [](int cx, const char *ic, const char *v, const char *unit, const char *name, Rgb col) {
            int a = Painter::textWidth(osm_text20, v), b = *unit ? Painter::textWidth(osm_text11, unit) + 3 : 0;
            int left = cx - (a + b) / 2;
            P.text(osm_text20, left, 143, v, Fill(col));
            P.text(osm_text11, left + a + 3, 143, unit, Fill(GRAY));
            int n = Painter::textWidth(osm_text11, name);
            P.text(osm_icon14, cx - (n + 17) / 2, 160, ic, Fill(GRAY));
            caption(cx - (n + 17) / 2 + 17, 157, name);
        };
        value(58, icon::TEMP, buf, "\xC2\xB0"
                                   "C",
              "CHIP", t.b == GREEN.b ? WHITE : t);
        snprintf(buf, sizeof(buf), "%.0f", D.power);
        value(160, icon::POWER, buf, "W", "POWER", WHITE);
        fmtDiff(buf, sizeof(buf), D.best_diff);
        value(262, icon::TROPHY, buf, "", "BEST SHARE", WHITE);
        P.rect(109, 130, 1, 26, Fill(WHITE, 0.13f));
        P.rect(211, 130, 1, 26, Fill(WHITE, 0.13f));
    }
}

Rect focusAnimate(uint32_t now, uint32_t)
{
    return counting(now) ? Rect{0, 0, W, 121} : NONE;
}

// --- block hunt

constexpr Rect HUNT_CUBE = {2, 26, 104, 96};

void huntBack()
{
    backdrop(54, 74, ORANGE, 0.20f);
    header("BLOCK HUNT");
    static const char *const names[4] = {"SESSION", "SHARES", "ODDS / DAY", "BLOCKS"};
    for (int i = 0; i < 4; i++) {
        glass(6 + 78 * i, 122, 74, 38);
        caption(43 + 78 * i, 154, names[i], Align::Center);
    }
    caption(116, 40, "BEST SHARE EVER");
    pageDots(1);
}

void huntFront(uint32_t now, uint32_t)
{
    char buf[48];
    Rect c = P.clip();
    if (c.x < HUNT_CUBE.x + HUNT_CUBE.w && c.y < HUNT_CUBE.y + HUNT_CUBE.h) {
        float p = pulse(now);
        CubeStyle st;
        st.width = 2.6f;
        st.core = 0.45f + 0.08f * sinf(now / 420.0f) + 0.5f * (p > 0 ? 1 - p : 0);
        // slowly around, a share gives it a push
        cube(54, 74, 25, now * 0.025f + 90 * ease(p), 26 + 5 * sinf(now / 2600.0f), st);
        if (p > 0) {
            P.ring(54, 74, 20 + 30 * ease(p), 2, AMBER, 0.6f * (1 - p));
        }
    }
    if (c.y < 24) {
        statusIcons();
    }
    if (c.x + c.w > 110 && c.y < 120) {
        fmtDiff(buf, sizeof(buf), D.best_diff, " ");
        P.textGlow(osm_num40, 114, 74, buf, ORANGE, 0.3f);
        P.text(osm_num40, 114, 74, buf, Fill(AMBER, ORANGE));
        if (D.network_diff > 0) {
            char need[24];
            fmtDiff(need, sizeof(need), D.network_diff, " ");
            snprintf(buf, sizeof(buf), "of %s for a block", need);
            P.text(osm_text13, 116, 92, buf, Fill(SOFT));
            // linear: a logarithmic bar looks like "almost there"
            double percent = 100.0 * D.best_diff / D.network_diff;
            P.rrect(116, 98, 198, 4, 2, Fill(WHITE, 0.13f));
            float w = std::max(4.0f, 198 * clamp01(percent / 100));
            P.rrect(116, 98, w, 4, 2, Fill(ORANGE));
            P.glow(116 + w - 2, 100, 12, 9, AMBER, 0.6f);
            if (percent >= 100) {
                snprintf(buf, sizeof(buf), "Good enough for a block!");
            } else if (percent < 0.0001) {
                snprintf(buf, sizeof(buf), "less than 0.0001 %%");
            } else {
                snprintf(buf, sizeof(buf), "%.*f %% of the way", percent >= 0.1 ? 2 : 4, percent);
            }
            P.text(osm_text11, 116, 114, buf, Fill(GRAY));
        }
    }
    if (c.y + c.h > 122) {
        auto value = [](int i, const char *v, Rgb col) {
            const lv_font_t &f = Painter::textWidth(osm_text16, v) > 66 ? osm_text13 : osm_text16;
            P.text(f, 43 + 78 * i, 141, v, Fill(col), Align::Center);
        };
        fmtDiff(buf, sizeof(buf), D.session_diff);
        value(0, buf, WHITE);
        if (D.shares >= 1000000) {
            fmtDiff(buf, sizeof(buf), D.shares);
        } else {
            fmtGroups(buf, sizeof(buf), D.shares, ' ');
        }
        value(1, buf, WHITE);
        // expected blocks per day: hashes per day / (difficulty * 2^32)
        double perDay = D.network_diff > 0 ? (double) D.hashrate * 1e9 * 86400.0 / (D.network_diff * 4294967296.0) : 0;
        if (perDay >= 1) {
            snprintf(buf, sizeof(buf), "> 1");
        } else if (perDay > 0) {
            char n[24];
            fmtDiff(n, sizeof(n), 1 / perDay);
            snprintf(buf, sizeof(buf), "1:%s", n);
        } else {
            snprintf(buf, sizeof(buf), "--");
        }
        value(2, buf, WHITE);
        snprintf(buf, sizeof(buf), "%" PRIu32, D.blocks_found);
        value(3, buf, D.blocks_found ? GOLD : WHITE);
    }
}

Rect huntAnimate(uint32_t, uint32_t)
{
    return HUNT_CUBE;
}

// --- clock

void clockBack()
{
    backdrop(160, 40, ORANGE, 0.15f);
    static const char *const names[3] = {"BTC PRICE", "BLOCK", "HASHRATE"};
    static const char *const icons[3] = {icon::BITCOIN, icon::LAYERS, icon::ACTIVITY};
    for (int i = 0; i < 3; i++) {
        int x = 6 + 104 * i;
        glass(x, 119, 100, 41);
        int w = Painter::textWidth(osm_text11, names[i]) + 17;
        P.text(osm_icon14, x + 50 - w / 2, 156, icons[i], Fill(GRAY));
        caption(x + 50 - w / 2 + 17, 153, names[i]);
    }
    P.rrect(60, 111, 200, 2, 1, Fill(WHITE, 0.12f));
    pageDots(2);
}

void clockFront(uint32_t now, uint32_t)
{
    char buf[48];
    Rect c = P.clip();
    bool valid = D.year >= 2024;
    float second = valid ? D.second + (now - s_dataAt) / 1000.0f : 0;
    if (c.y < 104) {
        int hour = D.hour, minute = D.minute;
        if (valid && second >= 60) { // the next values come within 5 s
            minute++;
            hour = (hour + minute / 60) % 24;
            minute %= 60;
        }
        char h[8], m[8];
        snprintf(h, sizeof(h), valid ? "%02d" : "--", hour);
        snprintf(m, sizeof(m), valid ? "%02d" : "--", minute);
        Fill f(WHITE, hex(0x9A948E));
        P.textGlow(osm_num96, 144, 81, h, ORANGE, 0.22f, Align::Right);
        P.textGlow(osm_num96, 177, 81, m, ORANGE, 0.22f);
        P.text(osm_num96, 144, 81, h, f, Align::Right);
        P.text(osm_num96, 177, 81, m, f);
        // the colon breathes once a second
        float beat = 0.45f + 0.55f * (0.5f + 0.5f * cosf(second * 2 * PI));
        P.disc(160.5f, 33, 6, ORANGE, beat);
        P.disc(160.5f, 63, 6, ORANGE, beat);
        P.glow(160.5f, 48, 22, 44, ORANGE, 0.25f * beat);
        if (valid) {
            static const char *const days[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
            static const char *const months[12] = {"January", "February", "March",     "April",   "May",      "June",
                                                   "July",    "August",   "September", "October", "November", "December"};
            snprintf(buf, sizeof(buf), "%s, %d %s", days[(unsigned) D.weekday % 7], (int) D.day, months[(unsigned) (D.month + 11) % 12]);
            P.text(osm_text13, 160, 102, buf, Fill(SOFT), Align::Center);
        } else {
            P.text(osm_text13, 160, 102, "Waiting for the time server", Fill(GRAY), Align::Center);
        }
    }
    // seconds
    if (valid && c.y < 118 && c.y + c.h > 100) {
        float w = 200 * fmodf(second, 60) / 60;
        P.rrect(60, 111, std::max(2.0f, w), 2, 1, Fill(ORANGE));
        P.glow(60 + w, 112, 13, 8, AMBER, 0.8f);
        P.disc(60 + w, 112, 2, WHITE);
    }
    if (c.y + c.h > 119) {
        auto value = [](int i, const char *v, const Fill &f) {
            P.text(Painter::textWidth(osm_text20, v) > 92 ? osm_text16 : osm_text20, 56 + 104 * i, 139, v, f, Align::Center);
        };
        if (D.btc_price) {
            buf[0] = '$';
            fmtGroups(buf + 1, sizeof(buf) - 1, D.btc_price, ',');
        } else {
            snprintf(buf, sizeof(buf), "--");
        }
        value(0, buf, Fill(WHITE));
        if (D.block_height) {
            fmtGroups(buf, sizeof(buf), D.block_height, ' ');
        } else {
            snprintf(buf, sizeof(buf), "--");
        }
        value(1, buf, Fill(WHITE));
        char h[16];
        fmtHash(h, sizeof(h), D.hashrate);
        snprintf(buf, sizeof(buf), "%s TH", h);
        value(2, buf, online() ? Fill(AMBER, ORANGE) : Fill(GRAY));
    }
}

Rect clockAnimate(uint32_t now, uint32_t)
{
    if (D.year < 2024) {
        return NONE;
    }
    float second = D.second + (now - s_dataAt) / 1000.0f;
    static bool wrapped = false;
    bool w = second >= 60;
    if (w != wrapped) { // the minute changed
        wrapped = w;
        return {0, 0, W, 118};
    }
    // colon and seconds in turns
    return (now / FRAME_MS) % 2 ? Rect{146, 8, 29, 78} : Rect{44, 103, 232, 15};
}

// --- network

void networkBack()
{
    backdrop(66, 90, ORANGE, 0.15f);
    header("BITCOIN NETWORK");
    static const char *const names[4] = {"HEIGHT", "DIFFICULTY", "HASHRATE", "TO HALVING"};
    for (int i = 0; i < 4; i++) {
        int x = 138 + 90 * (i & 1), y = 30 + 43 * (i >> 1);
        glass(x, y, 86, 39);
        caption(x + 8, y + 14, names[i]);
    }
    glass(138, 116, 176, 44);
    caption(146, 131, "FEES");
    P.text(osm_text11, 146, 150, "sat/vB", Fill(DIM));
    pageDots(3);
}

void networkFront(uint32_t, uint32_t shown)
{
    char buf[32];
    Rect c = P.clip();
    if (c.x < 136) {
        float f = D.block_height ? D.halving_percent / 100.0f : 0;
        gauge(68, 88, 50, 8, f * ease(part(shown, 200, 1200)), true, 0);
        if (D.block_height) {
            snprintf(buf, sizeof(buf), "%" PRIu32, D.halving_percent);
            int w = Painter::textWidth(osm_num40, buf);
            P.text(osm_num40, 62, 100, buf, Fill(WHITE, SOFT), Align::Center);
            P.text(osm_text16, 62 + w / 2 + 2, 100, "%", Fill(GRAY));
        } else {
            P.text(osm_text28, 68, 97, "--", Fill(GRAY), Align::Center);
        }
        caption(68, 130, "HALVING", Align::Center);
        if (D.block_height && D.year >= 2024) {
            static const char *const months[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
            // ten minutes per block
            float ahead = D.blocks_to_halving / 144.0f / 30.44f + (D.day - 1) / 30.44f;
            int m = D.year * 12 + D.month - 1 + (int) ahead;
            snprintf(buf, sizeof(buf), "~ %s %d", months[m % 12], m / 12);
            P.text(osm_text13, 68, 146, buf, Fill(SOFT), Align::Center);
        }
    }
    if (c.x + c.w > 136 && !(c.x == 0 && c.w <= 136)) {
        auto value = [](int i, const char *v, const char *unit, const Fill &f) {
            int x = 146 + 90 * (i & 1), y = 62 + 43 * (i >> 1);
            int w = P.text(osm_text16, x, y, v, f);
            P.text(osm_text11, x + w + 3, y, unit, Fill(GRAY));
        };
        auto groups = [&](uint64_t v) {
            if (v) {
                fmtGroups(buf, sizeof(buf), v, ' ');
            } else {
                snprintf(buf, sizeof(buf), "--");
            }
            return buf;
        };
        value(0, groups(D.block_height), "", Fill(WHITE));
        if (D.network_diff > 0) {
            fmtDiff(buf, sizeof(buf), D.network_diff, " ");
        } else {
            snprintf(buf, sizeof(buf), "--");
        }
        value(1, buf, "", Fill(WHITE));
        value(2, groups(D.net_hash), D.net_hash ? "EH/s" : "", Fill(AMBER, ORANGE));
        value(3, groups(D.blocks_to_halving), "", Fill(WHITE));
        static const char *const names[3] = {"LOW", "MID", "HIGH"};
        const uint32_t fees[3] = {D.fee_low, D.fee_medium, D.fee_high};
        const Rgb colors[3] = {GREEN, YELLOW, RED};
        for (int i = 0; i < 3; i++) {
            int x = 206 + 40 * i;
            if (fees[i]) {
                snprintf(buf, sizeof(buf), "%" PRIu32, fees[i]);
            } else {
                snprintf(buf, sizeof(buf), "--");
            }
            P.text(osm_text16, x, 137, buf, Fill(WHITE), Align::Center);
            caption(x, 150, names[i], Align::Center);
            P.rrect(x - 12, 154, 24, 2, 1, Fill(colors[i], fees[i] ? 1 : 0.3f));
        }
    }
}

Rect networkAnimate(uint32_t, uint32_t shown)
{
    return shown >= 200 && shown < 1300 ? Rect{0, 25, 136, 127} : NONE;
}

// --- details

void detailsBack()
{
    backdrop(40, 20, ORANGE, 0.13f);
    header("DETAILS");
    P.text(osm_text11, 313, 16, s_version, Fill(GRAY), Align::Right);
    glass(6, 29, 308, 31);
    static const char *const names[8] = {"Frequency", "Core voltage", "Input", "Current", "Regulator", "Fan", "Uptime", "Network"};
    for (int k = 0; k < 2; k++) {
        int x = k ? 162 : 6;
        glass(x, 64, 152, 96);
        for (int i = 0; i < 4; i++) {
            int y = 81 + 23 * i;
            P.text(osm_text11, x + 9, y, names[4 * k + i], Fill(GRAY));
            if (i) {
                P.rect(x + 9, y - 16, 134, 1, Fill(WHITE, 0.09f));
            }
        }
    }
    pageDots(4);
}

void detailsFront(uint32_t, uint32_t)
{
    char buf[32];
    P.text(osm_text11, 160, 16, s_ip, Fill(SOFT), Align::Center);
    if (D.show_pool) {
        Rgb c = poolColor();
        P.glow(19, 44.5f, 11, 11, c, 0.5f);
        P.disc(19, 44.5f, 4, c);
        char host[80];
        snprintf(host, sizeof(host), D.pool_number ? "%d: %s" : "%.0d%s", (int) D.pool_number, D.pool_host[0] ? D.pool_host : "--");
        int right = 306;
        if (D.pool_connected && D.ping_ms > 0) {
            snprintf(buf, sizeof(buf), "%d ms", (int) D.ping_ms);
            right -= Painter::textWidth(osm_text11, buf);
            P.text(osm_text11, right, 49, buf, Fill(GRAY));
        }
        textFit(osm_text16, 30, 50, right - 38, host, Fill(WHITE));
    } else {
        P.text(osm_text16, 15, 50, "Jobs from the CAN master", Fill(WHITE));
    }
    auto value = [&](int i, const char *v) { P.text(osm_text13, i < 4 ? 149 : 305, 81 + 23 * (i & 3), v, Fill(WHITE), Align::Right); };
    snprintf(buf, sizeof(buf), "%d MHz", (int) D.frequency);
    value(0, buf);
    snprintf(buf, sizeof(buf), "%d mV", (int) D.vcore_mv);
    value(1, buf);
    snprintf(buf, sizeof(buf), "%.2f V", D.vin);
    value(2, buf);
    snprintf(buf, sizeof(buf), "%.2f A", D.iin);
    value(3, buf);
    if (D.vr_temp > 0) {
        snprintf(buf, sizeof(buf),
                 "%.0f \xC2\xB0"
                 "C",
                 D.vr_temp);
    } else {
        snprintf(buf, sizeof(buf), "--");
    }
    value(4, buf);
    if (D.fan2_rpm >= 0) {
        snprintf(buf, sizeof(buf), "%d / %d", (int) D.fan_rpm, (int) D.fan2_rpm);
    } else {
        snprintf(buf, sizeof(buf), "%d rpm", (int) D.fan_rpm);
    }
    value(5, buf);
    fmtUptime(buf, sizeof(buf), D.uptime);
    value(6, buf);
    if (D.net == OSM_NET_WIFI) {
        snprintf(buf, sizeof(buf), "%d dBm", (int) D.rssi);
    } else {
        snprintf(buf, sizeof(buf), D.net == OSM_NET_CAN ? "CAN" : "LAN");
    }
    value(7, buf);
}

// --- two-factor code, log, power off

void otpBack()
{
    backdrop(80, 80);
    header("TWO-FACTOR LOGIN");
    P.text(osm_text20, 9, 56, "Scan this code", Fill(WHITE));
    P.text(osm_text13, 9, 78, "with your", Fill(SOFT));
    P.text(osm_text13, 9, 94, "authenticator app", Fill(SOFT));
    P.text(osm_text11, 9, 152, "Press a button to cancel", Fill(GRAY));
    qr(OSM_PAGE_OTP, 176, 29, 136);
}

void logBack()
{
    backdrop(40, 20, ORANGE, 0.12f);
    header("SELF TEST");
    glass(6, 30, 308, 134);
}

void logFront(uint32_t, uint32_t)
{
    char line[80];
    int y = 50;
    for (const char *s = s_log; *s && y < 164; y += 18) {
        size_t n = strcspn(s, "\n");
        snprintf(line, sizeof(line), "%.*s", (int) std::min(n, sizeof(line) - 1), s);
        textFit(osm_text13, 16, y, 288, line, Fill(WHITE));
        s += n + (s[n] ? 1 : 0);
    }
}

void offBack()
{
    P.clear(BLACK);
    P.glow(160, 62, 130, 90, GREEN, 0.10f);
    P.ring(160, 58, 32, 2, GREEN, 0.9f);
    P.glow(160, 58, 46, 46, GREEN, 0.18f);
    P.text(osm_icon40, 160, 73, icon::SWITCH, Fill(GREEN), Align::Center);
    P.text(osm_text20, 160, 122, "Safe to unplug", Fill(WHITE), Align::Center);
    P.text(osm_text13, 160, 142, "The miner is switched off", Fill(GRAY), Align::Center);
}

const Page PAGES[OSM_PAGE_COUNT] = {
    {startBack, startFront, startAnimate},       {connectBack, connectFront, connectAnimate},
    {portalBack, portalFront, nullptr},          {homeBack, homeFront, homeAnimate},
    {focusBack, focusFront, focusAnimate},       {huntBack, huntFront, huntAnimate},
    {clockBack, clockFront, clockAnimate},       {networkBack, networkFront, networkAnimate},
    {detailsBack, detailsFront, nullptr},        {otpBack, nullptr, nullptr},
    {logBack, logFront, nullptr},                {offBack, nullptr, nullptr},
};

// ------------------------------------------------------------------ fault and block pages

struct FaultText
{
    const char *title;
    const char *line;
    const char *steps[3];
};

const FaultText FAULTS[] = {
    {"CHIP TOO HOT", nullptr, {"Check that the fan is spinning", "Clean dust from the heatsink", "Restart the miner"}},
    {"REGULATOR TOO HOT", nullptr, {"Check that the fan is spinning", "Give the miner more fresh air", "Restart the miner"}},
    {"POWER SUPPLY", "The input voltage is not correct", {"Check the plug and the cable", "Check the power supply unit", "Restart the miner"}},
    {"CURRENT TOO HIGH", "The regulator switched off", {"Wait, it may restart by itself", "Lower the frequency", "Restart the miner"}},
    {"VOLTAGE FAULT", "The regulator switched off", {"Unplug the miner for a minute", "Use the default frequency", "Restart the miner"}},
    {"POOL CHECK FAILED", "No configured pool passed the check", {"Open the web interface", "Check the pool and your address", "Check the allowed pool fee"}},
    {"FAULT", "Mining stopped", {"Restart the miner", "Open the web interface for details", nullptr}},
};

void paintFault(uint32_t now)
{
    char buf[48];
    float beat = 0.5f + 0.5f * sinf(now / 500.0f);
    if (s_fault == OSM_FAULT_PAUSED) {
        P.clear(hex(0x040302));
        P.glow(160, 60, 220, 130, AMBER, 0.13f);
        P.ring(160, 58, 32, 2, AMBER, 0.45f + 0.5f * beat);
        P.text(osm_icon40, 160, 73, icon::PAUSE, Fill(AMBER), Align::Center);
        P.text(osm_text20, 160, 122, "Mining paused", Fill(WHITE), Align::Center);
        P.text(osm_text13, 160, 142, "Resume in the web interface", Fill(GRAY), Align::Center);
        P.text(osm_text11, 160, 160, s_ip, Fill(DIM), Align::Center);
        return;
    }
    const FaultText &t = FAULTS[std::clamp(s_fault, 0, (int) OSM_FAULT_OTHER)];
    P.clear(hex(0x0A0101));
    P.glow(50, 50, 260, 170, RED, 0.24f);
    P.glow(320, 190, 200, 120, RED, 0.12f);
    P.glow(44, 46, 46, 42, RED, 0.12f + 0.32f * beat);
    P.text(osm_icon40, 44, 62, icon::ALERT, Fill(hex(0xFF8A80), RED), Align::Center);
    P.text(osm_text20, 78, 44, t.title, Fill(WHITE));
    if (t.line) {
        snprintf(buf, sizeof(buf), "%s", t.line);
    } else if (s_faultTemp > 0) {
        snprintf(buf, sizeof(buf),
                 "Mining stopped at %d \xC2\xB0"
                 "C",
                 s_faultTemp);
    } else {
        snprintf(buf, sizeof(buf), "Mining stopped");
    }
    P.text(osm_text13, 78, 62, buf, Fill(hex(0xFFB3AD)));
    glass(8, 82, 304, 66);
    for (int i = 0; i < 3 && t.steps[i]; i++) {
        int y = 100 + 19 * i;
        char n[2] = {(char) ('1' + i), 0};
        P.disc(22, y - 4, 7, RED, 0.35f);
        P.text(osm_text11, 22, y, n, Fill(WHITE), Align::Center);
        P.text(osm_text13, 37, y, t.steps[i], Fill(WHITE));
    }
    snprintf(buf, sizeof(buf), "Code %08" PRIX32, s_faultCode);
    P.text(osm_text11, 311, 163, buf, Fill(hex(0x9A5A56)), Align::Right);
    P.text(osm_text11, 9, 163, s_ip, Fill(hex(0x9A5A56)));
}

// fixed pseudo random numbers: every spark has its own way
float noise(uint32_t i, uint32_t k)
{
    uint32_t v = (i * 374761393u + k * 668265263u) ^ 0x5bd1e995u;
    v = (v ^ (v >> 13)) * 1274126177u;
    return (v >> 8 & 0xffff) / 65535.0f;
}

void paintBlock(uint32_t now)
{
    uint32_t t = now - s_blockAt;
    P.clear(hex(0x050300));
    float flash = 1 - part(t, 0, 700);
    P.glow(84, 80, 260, 190, GOLD, 0.26f + 0.7f * flash * flash);
    // rays behind the cube
    for (int i = 0; i < 10; i++) {
        float a = i * 2 * PI / 10 + t / 4200.0f;
        Point c = {84, 80}, e = {84 + 190 * cosf(a), 80 + 190 * sinf(a)};
        P.line(c, e, 20, GOLD, 0.05f, true);
    }
    // sparks fly out again and again
    for (uint32_t i = 0; i < 34; i++) {
        float life = 1500 + 1500 * noise(i, 1);
        float at = fmodf(t + life * noise(i, 2), life) / life;
        if (t < life * noise(i, 2) * 0.3f) {
            continue;
        }
        float a = 2 * PI * noise(i, 3), v = 60 + 170 * noise(i, 4);
        float x = 84 + cosf(a) * v * at, y = 80 + sinf(a) * v * at + 60 * at * at;
        float r = 0.8f + 1.7f * noise(i, 5);
        Rgb c = mix(GOLD, i & 1 ? ORANGE : WHITE, 0.5f);
        P.glow(x, y, r * 4, r * 4, c, 0.35f * (1 - at));
        P.disc(x, y, r, c, 1 - at);
    }
    CubeStyle st;
    st.edge = GOLD;
    st.light = hex(0xFFE9A8);
    st.width = 3.4f;
    st.core = 0.7f + 0.2f * sinf(now / 260.0f);
    float in = ease(part(t, 0, 900));
    cube(84, 80, 12 + 20 * in, now * 0.07f + 360 * (1 - in), 28, st);
    float s = ease(part(t, 350, 900));
    int x = 160 + (int) lroundf(24 * (1 - s));
    P.text(osm_text28, x, 62, "BLOCK", Fill(WHITE, hex(0xFFE9A8), s, s));
    P.textGlow(osm_text28, x, 91, "FOUND!", GOLD, 0.6f * s);
    P.text(osm_text28, x, 91, "FOUND!", Fill(hex(0xFFE9A8), GOLD, s, s));
    float l = ease(part(t, 900, 1500));
    if (s_blockHeight) {
        char n[24], buf[48];
        fmtGroups(n, sizeof(n), s_blockHeight, ' ');
        snprintf(buf, sizeof(buf), "Height %s", n);
        P.text(osm_text13, 161, 111, buf, Fill(WHITE, l));
    }
    P.text(osm_text11, 161, 128, "You are a legend.", Fill(SOFT, l));
    P.text(osm_text11, 312, 163, "Press a button", Fill(GRAY, l), Align::Right);
}

// ------------------------------------------------------------------ pictures and LVGL

lv_color_t *picture(int w, int h)
{
    lv_color_t *p = (lv_color_t *) pictureAlloc(w * h * sizeof(lv_color_t));
    if (p) {
        memset(p, 0, w * h * sizeof(lv_color_t));
    }
    return p;
}

lv_obj_t *canvas(lv_obj_t *parent, lv_color_t *px, int x, int y, int w, int h)
{
    lv_obj_t *o = lv_canvas_create(parent);
    lv_canvas_set_buffer(o, px, w, h, LV_IMG_CF_TRUE_COLOR);
    lv_obj_set_pos(o, x, y);
    return o;
}

void invalidate(lv_obj_t *o, Rect r)
{
    lv_area_t a = {(lv_coord_t) (o->coords.x1 + r.x), (lv_coord_t) (o->coords.y1 + r.y), (lv_coord_t) (o->coords.x1 + r.x + r.w - 1),
                   (lv_coord_t) (o->coords.y1 + r.y + r.h - 1)};
    lv_obj_invalidate_area(o, &a);
}

// the changing part of the current page
void repaint(Rect r)
{
    Slot &s = s_slot[s_cur];
    if (s.page < 0 || !r.w) {
        return;
    }
    uint32_t now = millis();
    P.clip(r);
    P.copyFrom(s.back);
    if (PAGES[s.page].front) {
        PAGES[s.page].front(now, now - s.shownAt);
    }
    P.toPanel(s.px);
    invalidate(s.canvas, r);
}

// the fixed part, too
void repaintAll()
{
    Slot &s = s_slot[s_cur];
    if (s.page < 0) {
        return;
    }
    P.clip(ALL);
    PAGES[s.page].back();
    P.copyTo(s.back);
    repaint(ALL);
}

// The picture of the gauge in every brightness, not shown yet
void shineKeys()
{
    s_hash = D.hashrate; // no counting during the light
    s_hashAt = millis() - COUNT_UP_MS - FRAME_MS;
    P.clip(GAUGE);
    for (int i = 0; i < SHINE_KEYS; i++) {
        P.copyFrom(s_slot[s_cur].back);
        s_shinePaint = SHINE_KEY[i];
        homeFront(millis(), 0);
        P.pack(s_shineKey[i]);
    }
    s_shinePaint = 0;
    s_shineKeysAt = millis();
}

// The light of a share on the main page; false: nothing to do, the page is painted as usual.
bool shineTick()
{
    if (s_slot[s_cur].page != OSM_PAGE_HOME || s_over.canvas || s_dirtyOverlay || s_dirtyBack || !s_shineKey[0] || !s_shineKey[1] || !s_shineKey[2]) {
        s_dirty = s_dirty || s_shineOn;
        s_shineOn = s_shineNew = false;
        return false;
    }
    if (s_shineNew) {
        s_shineNew = false;
        // new values wait for the end of the light, but not forever
        if (!s_shineOn || (s_dirty && millis() - s_shineKeysAt > 3000)) {
            if (s_dirty) {
                s_dirty = false;
                repaint({GAUGE.x + GAUGE.w, 0, W - GAUGE.x - GAUGE.w, H});
            }
            shineKeys();
        }
        s_shineFrom = shine(millis());
        s_shineAt = millis();
        s_shineOn = true;
    }
    if (!s_shineOn) {
        return false;
    }
    uint32_t start = millis();
    float v = shine(start);
    int i = v < SHINE_KEY[1] ? 0 : 1;
    P.clip(GAUGE);
    P.fade(s_shineKey[i], s_shineKey[i + 1], (int) (256 * (v - SHINE_KEY[i]) / (SHINE_KEY[i + 1] - SHINE_KEY[i])));
    P.toPanel(s_slot[s_cur].px);
    invalidate(s_slot[s_cur].canvas, GAUGE);
    if (millis() - s_shineAt >= SHINE_MS) {
        s_shineOn = false;
        s_dirty = s_dirty || v > 0;
    }
    // the time of this frame only: the first one also paints the keys, the next has to follow soon
    lv_timer_set_period(s_timer, std::max<uint32_t>(FRAME_MS, (millis() - start) * 3));
    return true;
}

// 0 = none, 1 = fault, 2 = block
int overlayKind()
{
    int page = s_slot[s_cur].page;
    if (s_blockOn && page >= OSM_PAGE_HOME && page <= OSM_PAGE_DETAILS) {
        return 2;
    }
    // the other pages stay reachable during a fault
    return s_faultOn && page <= OSM_PAGE_FOCUS ? 1 : 0;
}

void paintOverlay(Rect r)
{
    P.clip(r);
    if (overlayKind() == 2) {
        paintBlock(millis());
    } else {
        paintFault(millis());
    }
    P.toPanel(s_over.px);
    invalidate(s_over.canvas, r);
}

void updateOverlay()
{
    if (!s_ready) {
        return;
    }
    if (!overlayKind()) {
        if (s_over.canvas) {
            lv_obj_del(s_over.canvas);
            s_over.canvas = nullptr;
            pictureFree(s_over.px);
            s_over.px = nullptr;
        }
        return;
    }
    if (!s_over.canvas) {
        s_over.px = picture(W, H);
        if (!s_over.px) {
            return;
        }
        s_over.canvas = canvas(lv_layer_top(), s_over.px, 0, 0, W, H);
        lv_obj_move_background(s_over.canvas); // the box stays above
    }
    paintOverlay(ALL);
}

void tick(lv_timer_t *timer)
{
    uint32_t start = millis();
    if (!s_ready || !s_running) {
        return;
    }
    if (shineTick()) {
        return;
    }
    if (s_dirtyBack) {
        s_dirtyBack = s_dirty = false;
        repaintAll();
    } else if (s_dirty) {
        s_dirty = false;
        repaint(ALL);
    }
    if (s_dirtyOverlay) {
        s_dirtyOverlay = false;
        updateOverlay();
    } else if (s_over.canvas) {
        if (overlayKind() == 2) {
            paintOverlay(ALL);
        } else {
            paintOverlay(s_fault == OSM_FAULT_PAUSED ? Rect{124, 22, 72, 72} : Rect{0, 2, 90, 80});
        }
    } else {
        Slot &s = s_slot[s_cur];
        if (s.page < 0 || !PAGES[s.page].animate) {
            return;
        }
        if (s_hash != D.hashrate) {
            float t = (start - s_hashAt) / (float) COUNT_UP_MS;
            s_hash = t >= 1 ? D.hashrate : s_hashFrom + (D.hashrate - s_hashFrom) * easeInOut(t);
        }
        repaint(PAGES[s.page].animate(start, start - s.shownAt));
    }
    // mining goes first: painting takes at most a fourth of the time (the start animation has it all)
    uint32_t took = millis() - start;
    bool start_page = s_slot[s_cur].page == OSM_PAGE_START;
    lv_timer_set_period(timer, std::max<uint32_t>(FRAME_MS, took * (start_page ? 1 : 4)));
}

} // namespace
} // namespace osm

using namespace osm;

bool osm_ui_create(const char *device_name, const char *version)
{
    if (s_ready) {
        return true;
    }
    snprintf(s_device, sizeof(s_device), "%s", device_name);
    snprintf(s_version, sizeof(s_version), "%s", version);
    D.chip_temp_limit = 70;
    D.fan2_rpm = -1;
    D.rssi = -90;
    D.show_pool = true;
    for (float &v : D.chart) {
        v = -1;
    }
    bool ok = P.init();
    for (Slot &s : s_slot) {
        s.scr = lv_obj_create(NULL);
        lv_obj_remove_style_all(s.scr);
        lv_obj_clear_flag(s.scr, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_bg_color(s.scr, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(s.scr, LV_OPA_COVER, 0);
        s.px = picture(W, H);
        s.back = (uint8_t *) pictureAlloc(W * H * 3);
        ok = ok && s.px && s.back;
        if (s.px) {
            s.canvas = canvas(s.scr, s.px, 0, 0, W, H);
        }
    }
    // without them there is no light, everything else works
    for (uint8_t *&k : s_shineKey) {
        k = (uint8_t *) pictureAlloc(GAUGE.w * GAUGE.h * 3);
    }
    s_ready = ok;
    if (ok) {
        s_timer = lv_timer_create(tick, FRAME_MS, NULL);
    }
    return ok;
}

lv_obj_t *osm_ui_page(int page)
{
    if (!s_ready || page < 0 || page >= OSM_PAGE_COUNT) {
        return s_slot[0].scr;
    }
    if (s_slot[s_cur].page != page) {
        s_cur ^= 1;
    }
    Slot &s = s_slot[s_cur];
    s.page = page;
    s.shownAt = millis();
    s_hash = D.hashrate;
    s_dirty = s_dirtyBack = false;
    s_shineOn = s_shineNew = false;
    repaintAll();
    updateOverlay();
    return s.scr;
}

void osm_ui_update(const osm_data_t *d)
{
    if (!s_ready) {
        return;
    }
    uint32_t now = millis();
    bool changed = d->hashrate != D.hashrate;
    D = *d;
    D.pool_host[sizeof(D.pool_host) - 1] = 0;
    // sensors without a value
    for (float *v : {&D.hashrate, &D.hashrate_expected, &D.hashrate_1h, &D.chip_temp, &D.vr_temp, &D.power, &D.vin, &D.iin}) {
        if (!isfinite(*v)) {
            *v = 0;
        }
    }
    s_haveData = true;
    s_dataAt = now;
    if (changed) {
        s_hashFrom = s_hash;
        s_hashAt = now;
    }
    if (!s_running) {
        s_hash = D.hashrate; // nobody sees it count
    }
    prepareChart();
    s_dirty = true;
}

void osm_ui_share()
{
    if (!s_ready || !s_running) {
        return;
    }
    s_pulse = true;
    s_pulseAt = millis();
    s_shineNew = true;
    lv_timer_set_period(s_timer, FRAME_MS);
}

void osm_ui_set_ip(const char *ip)
{
    snprintf(s_ip, sizeof(s_ip), "%s", ip);
    s_dirty = s_dirtyOverlay = true;
}

void osm_ui_set_ssid(const char *ssid)
{
    snprintf(s_ssid, sizeof(s_ssid), "%s", ssid);
    s_dirty = true;
}

void osm_ui_set_status(const char *text)
{
    snprintf(s_status, sizeof(s_status), "%s", text);
    s_dirty = true;
}

void osm_ui_log(const char *text)
{
    snprintf(s_log, sizeof(s_log), "%s", text);
    s_dirty = true;
}

void osm_ui_set_qr(int page, const uint8_t *modules, int n)
{
    if (page < 0 || page >= OSM_PAGE_COUNT) {
        return;
    }
    Qr &q = s_qr[page];
    if (q.m) {
        pictureFree(q.m);
    }
    q.n = 0;
    q.m = modules && n > 0 ? (uint8_t *) pictureAlloc(n * n) : nullptr;
    if (q.m) {
        memcpy(q.m, modules, n * n);
        q.n = n;
    }
    s_dirtyBack = s_dirtyBack || s_slot[s_cur].page == page;
}

void osm_ui_fault(int fault, int temp, uint32_t code)
{
    s_faultOn = true;
    s_fault = fault;
    s_faultTemp = temp;
    s_faultCode = code;
    s_dirtyOverlay = true;
}

void osm_ui_fault_hide(void)
{
    s_faultOn = false;
    s_dirtyOverlay = true;
}

void osm_ui_block_found(uint32_t height)
{
    s_blockOn = true;
    s_blockHeight = height;
    s_blockAt = millis();
    s_dirtyOverlay = true;
}

void osm_ui_block_found_hide(void)
{
    s_blockOn = false;
    s_dirtyOverlay = true;
}

void osm_ui_box(const char *text, float fraction)
{
    constexpr int BW = 208, BH = 58, BX = (W - BW) / 2, BY = (H - BH) / 2;
    if (!s_ready) {
        return;
    }
    if (!text) {
        if (s_box) {
            lv_obj_del(s_box);
            s_box = nullptr;
            pictureFree(s_boxPx);
            s_boxPx = nullptr;
        }
        return;
    }
    if (!s_box) {
        s_boxPx = picture(BW, BH);
        if (!s_boxPx) {
            return;
        }
        s_box = canvas(lv_layer_top(), s_boxPx, BX, BY, BW, BH);
        s_boxStep = -1;
    }
    // called on every cycle: paint only what is new
    int step = (int) (clamp01(fraction) * 40);
    if (step == s_boxStep && !strcmp(text, s_boxText)) {
        return;
    }
    s_boxStep = step;
    snprintf(s_boxText, sizeof(s_boxText), "%s", text);
    P.clip({0, 0, BW, BH});
    P.clear(hex(0x141210));
    P.glow(BW / 2, 0, BW * 0.7f, BH, ORANGE, 0.16f);
    P.rrectBorder(0, 0, BW, BH, 1, 1, Fill(ORANGE, 0.8f));
    P.text(osm_text16, BW / 2, 28, text, Fill(WHITE), Align::Center);
    P.rrect(20, 40, BW - 40, 5, 2.5f, Fill(WHITE, 0.14f));
    P.rrect(20, 40, std::max(5.0f, (BW - 40) * clamp01(fraction)), 5, 2.5f, Fill(ORANGE));
    P.toPanel(s_boxPx, BW);
    lv_obj_invalidate(s_box);
}

void osm_ui_run(bool on)
{
    if (on == s_running) {
        return;
    }
    s_running = on;
    if (!s_timer) {
        return;
    }
    if (on) {
        lv_timer_resume(s_timer);
        s_dirty = true;
    } else {
        lv_timer_pause(s_timer);
    }
}
