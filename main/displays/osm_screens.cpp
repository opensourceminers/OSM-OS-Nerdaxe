#include "osm_screens.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>

#include "images/osm_logo.h"

// styles are built from "part | state" of two different LVGL enums
#pragma GCC diagnostic ignored "-Wdeprecated-enum-enum-conversion"

LV_FONT_DECLARE(osm_font_11);
LV_FONT_DECLARE(osm_font_13);
LV_FONT_DECLARE(osm_font_16);
LV_FONT_DECLARE(osm_font_20);
LV_FONT_DECLARE(osm_font_30);
LV_FONT_DECLARE(osm_font_40);
LV_FONT_DECLARE(osm_font_72); // digits, ":" and "-" only
LV_FONT_DECLARE(osm_font_88); // digits, "." and "-" only

// Colours of the logo "OpenSourceMiners 02". The dark greys are multiples of 8: RGB565 has 5 bits
// for red and blue but 6 for green, other values turn greenish on the display.
static constexpr uint32_t C_BG = 0x000000;
static constexpr uint32_t C_CARD = 0x181818;
static constexpr uint32_t C_LINE = 0x303030;
static constexpr uint32_t C_DIM = 0x505050;
static constexpr uint32_t C_GRAY = 0xA3A3A3;
static constexpr uint32_t C_WHITE = 0xFFFFFF;
static constexpr uint32_t C_ORANGE = 0xFF6500;
static constexpr uint32_t C_GREEN = 0x34C759;
static constexpr uint32_t C_AMBER = 0xFFCC00;
static constexpr uint32_t C_RED = 0xFF453A;
static constexpr uint32_t C_FAULT_BG = 0x380808;

static constexpr lv_text_align_t LEFT = LV_TEXT_ALIGN_LEFT;
static constexpr lv_text_align_t CENTER = LV_TEXT_ALIGN_CENTER;
static constexpr lv_text_align_t RIGHT = LV_TEXT_ALIGN_RIGHT;

// the chip temperature turns yellow this many degrees below the shutdown temperature
static constexpr int TEMP_WARN_MARGIN = 5;

// time after the start in which a missing pool connection is not a fault yet
static constexpr uint32_t POOL_START_S = 60;

// hashrate curve on the home screen
static constexpr int SPARK_W = OsmData::SPARK_POINTS;
static constexpr int SPARK_H = 24;

static constexpr int PAGES = 5;

// ------------------------------------------------------------------ building blocks

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color, int radius = 0)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, radius, 0);
    return o;
}

static lv_obj_t *card(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *o = box(parent, x, y, w, h, C_CARD, 5);
    lv_obj_set_style_border_width(o, 1, 0);
    lv_obj_set_style_border_color(o, lv_color_hex(C_LINE), 0);
    return o;
}

// text in a field of fixed width and one line height; too long texts end with "..."
static lv_obj_t *label(lv_obj_t *parent, int x, int y, int w, lv_text_align_t align, const lv_font_t &font, uint32_t color,
                       const char *text)
{
    lv_obj_t *o = lv_label_create(parent);
    lv_label_set_long_mode(o, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, font.line_height);
    lv_obj_set_style_text_font(o, &font, 0);
    lv_obj_set_style_text_align(o, align, 0);
    lv_obj_set_style_text_color(o, lv_color_hex(color), 0);
    lv_label_set_text(o, text);
    return o;
}

static lv_obj_t *image(lv_obj_t *parent, const lv_img_dsc_t &img, int x, int y, uint32_t color)
{
    lv_obj_t *o = lv_img_create(parent);
    lv_img_set_src(o, &img);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_style_img_recolor(o, lv_color_hex(color), 0);
    lv_obj_set_style_img_recolor_opa(o, LV_OPA_COVER, 0);
    return o;
}

static lv_obj_t *screen()
{
    lv_obj_t *o = lv_obj_create(NULL);
    lv_obj_remove_style_all(o);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(o, lv_color_hex(C_BG), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    return o;
}

static void topbar(lv_obj_t *scr, const char *title)
{
    box(scr, 0, 0, 320, 21, C_CARD);
    box(scr, 0, 21, 320, 1, C_LINE);
    box(scr, 0, 21, 64, 1, C_ORANGE);
    image(scr, osm_img_cube, 4, 2, C_ORANGE);
    label(scr, 24, 6, 124, LEFT, osm_font_13, C_WHITE, title);
}

// dots at the bottom: which of the pages is shown
static void pageDots(lv_obj_t *scr, int current)
{
    for (int i = 0; i < PAGES; i++) {
        box(scr, 142 + 8 * i, 165, 4, 4, i == current ? C_ORANGE : C_DIM, 2);
    }
}

static lv_obj_t *bar(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color)
{
    box(parent, x, y, w, h, C_LINE, h / 2);
    return box(parent, x, y, h, h, color, h / 2);
}

static void setBar(lv_obj_t *fill, int fullWidth, float fraction)
{
    int h = lv_obj_get_style_height(fill, 0);
    fraction = std::clamp(fraction, 0.0f, 1.0f);
    lv_obj_set_width(fill, std::max(h, (int) lroundf(fullWidth * fraction)));
}

static void setColor(lv_obj_t *lbl, uint32_t color)
{
    lv_obj_set_style_text_color(lbl, lv_color_hex(color), 0);
}

static void setBg(lv_obj_t *o, uint32_t color)
{
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
}

static void show(lv_obj_t *o, bool visible)
{
    if (visible) {
        lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
}

static int textWidth(const char *text, const lv_font_t &font)
{
    return lv_txt_get_width(text, strlen(text), &font, 0, LV_TEXT_FLAG_NONE);
}

// value above, small caption below, both centered in a card
static lv_obj_t *valueCard(lv_obj_t *scr, int x, int y, int w, int h, const char *caption, uint32_t color = C_WHITE)
{
    card(scr, x, y, w, h);
    int dy = (h - 48) / 2;
    label(scr, x, y + 30 + dy, w, CENTER, osm_font_11, C_GRAY, caption);
    return label(scr, x, y + 6 + dy, w, CENTER, osm_font_20, color, "--");
}

// ------------------------------------------------------------------ number formats

// 578344884237 -> "578 G" (gap = " ") or "578G" (gap = "")
static void fmtDiff(char *buf, size_t len, double v, const char *gap)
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
static void fmtGroups(char *buf, size_t len, uint64_t v, char separator)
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

static void fmtUptime(char *buf, size_t len, uint32_t s)
{
    unsigned days = s / 86400, hours = s % 86400 / 3600, minutes = s % 3600 / 60;
    if (days >= 10) {
        snprintf(buf, len, "%ud", days);
    } else if (days) {
        snprintf(buf, len, "%ud %uh", days, hours);
    } else {
        snprintf(buf, len, "%u:%02u", hours, minutes);
    }
}

// ------------------------------------------------------------------ screens

void OsmScreens::create(const char *deviceName, const char *version)
{
    createStart(deviceName, version);
    createConnect(deviceName);
    createPortal();
    createHome(deviceName);
    createFocus();
    createHunt();
    createClock();
    createNetwork();
    createDetails(version);
}

void OsmScreens::createStart(const char *deviceName, const char *version)
{
    lv_obj_t *s = start = screen();
    const int x = 52, y = -4; // complete logo: 216 x 136
    image(s, osm_img_start_cube, x + OSM_IMG_START_CUBE_X, y + OSM_IMG_START_CUBE_Y, C_ORANGE);
    image(s, osm_img_start_word, x + OSM_IMG_START_WORD_X, y + OSM_IMG_START_WORD_Y, C_WHITE);
    label(s, 0, 126, 320, CENTER, osm_font_16, C_GRAY, deviceName);
    label(s, 0, 148, 320, CENTER, osm_font_11, C_DIM, version);
    box(s, 0, 167, 320, 3, C_ORANGE);
}

void OsmScreens::createConnect(const char *deviceName)
{
    lv_obj_t *s = connect = screen();
    topbar(s, deviceName);
    card(s, 4, 26, 208, 140);
    image(s, osm_img_head_cube, 12 + OSM_IMG_HEAD_CUBE_X, 36 + OSM_IMG_HEAD_CUBE_Y, C_ORANGE);
    image(s, osm_img_head_word, 12 + OSM_IMG_HEAD_WORD_X, 36 + OSM_IMG_HEAD_WORD_Y, C_WHITE);
    box(s, 12, 92, 192, 1, C_LINE);
    label(s, 14, 100, 190, LEFT, osm_font_11, C_GRAY, "STATUS");
    lbStatus = label(s, 14, 115, 190, LEFT, osm_font_13, C_WHITE, "Connecting...");
    label(s, 14, 147, 194, LEFT, osm_font_11, C_GRAY, "UI based on NerdOS by @bitmaker");

    card(s, 216, 26, 100, 140);
    label(s, 216, 31, 100, CENTER, osm_font_11, C_GRAY, "DONATE");
    box(s, QR_X, QR_Y, QR_SIZE, QR_SIZE, C_WHITE, 4);
    label(s, 216, 134, 100, CENTER, osm_font_11, C_WHITE, "SCAN ME");
    label(s, 216, 148, 100, CENTER, osm_font_11, C_ORANGE, "BTCPAY");
}

void OsmScreens::createPortal()
{
    lv_obj_t *s = portal = screen();
    topbar(s, "WIFI SETUP");
    card(s, 4, 26, 226, 140);
    label(s, 14, 33, 212, LEFT, osm_font_16, C_WHITE, "No connection to the");
    label(s, 14, 51, 212, LEFT, osm_font_16, C_WHITE, "configured WiFi network.");
    box(s, 12, 74, 210, 1, C_LINE);
    label(s, 14, 81, 212, LEFT, osm_font_11, C_GRAY, "1. Connect to the WiFi below");
    label(s, 14, 95, 212, LEFT, osm_font_11, C_GRAY, "2. Open 192.168.4.1 in a browser");
    label(s, 14, 109, 212, LEFT, osm_font_11, C_GRAY, "3. Enter your WiFi and pool");
    label(s, 14, 127, 212, LEFT, osm_font_11, C_GRAY, "WIFI NETWORK (SSID)");
    lbSsid = label(s, 14, 142, 212, LEFT, osm_font_16, C_ORANGE, "");

    // phone with WiFi waves
    card(s, 234, 26, 82, 140);
    lv_obj_t *phone = box(s, 252, 40, 46, 112, C_CARD, 7);
    lv_obj_set_style_border_width(phone, 1, 0);
    lv_obj_set_style_border_color(phone, lv_color_hex(C_WHITE), 0);
    box(s, 268, 44, 14, 3, C_GRAY, 1);
    for (int r = 6; r <= 18; r += 6) {
        lv_obj_t *arc = lv_arc_create(s);
        lv_obj_remove_style_all(arc);
        lv_obj_clear_flag(arc, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(arc, 2 * r, 2 * r);
        lv_obj_set_pos(arc, 275 - r, 104 - r);
        lv_arc_set_bg_angles(arc, 225, 315);
        lv_obj_set_style_arc_color(arc, lv_color_hex(C_ORANGE), LV_PART_MAIN);
        lv_obj_set_style_arc_width(arc, 2, LV_PART_MAIN);
    }
    box(s, 273, 102, 4, 4, C_ORANGE, 2);
}

void OsmScreens::createStatus(lv_obj_t *scr, Status &st)
{
    st.dot = box(scr, 243, 8, 7, 7, C_DIM, 4);
    st.label = label(scr, 254, 6, 36, LEFT, osm_font_11, C_GRAY, "POOL");
    static const int heights[4] = {3, 6, 8, 11};
    for (int i = 0; i < 4; i++) {
        st.bars[i] = box(scr, 297 + 4 * i, 15 - heights[i], 3, heights[i], C_DIM);
    }
    st.net = label(scr, 290, 6, 26, RIGHT, osm_font_11, C_WHITE, "LAN");
    show(st.net, false);
}

void OsmScreens::createHome(const char *deviceName)
{
    lv_obj_t *s = home = screen();
    topbar(s, deviceName);
    m_homeIp = label(s, 136, 6, 100, CENTER, osm_font_11, C_GRAY, "");
    createStatus(s, m_homeStatus);

    card(s, 4, 26, 200, 84);
    m_homeHash = label(s, 12, 31, 130, LEFT, osm_font_40, C_ORANGE, "--");
    m_homeUnit = label(s, 96, 49, 40, LEFT, osm_font_16, C_GRAY, "TH/s");
    label(s, 146, 33, 50, RIGHT, osm_font_11, C_GRAY, "1 H AVG");
    m_homeAvg = label(s, 146, 47, 50, RIGHT, osm_font_13, C_WHITE, "--");
    m_sparkBuf = (lv_color_t *) lv_mem_alloc(SPARK_W * SPARK_H * sizeof(lv_color_t));
    if (m_sparkBuf) {
        m_spark = lv_canvas_create(s);
        lv_canvas_set_buffer(m_spark, m_sparkBuf, SPARK_W, SPARK_H, LV_IMG_CF_TRUE_COLOR);
        lv_canvas_fill_bg(m_spark, lv_color_hex(C_CARD), LV_OPA_COVER);
        lv_obj_set_pos(m_spark, 12, 82);
    }

    card(s, 208, 26, 108, 84);
    label(s, 216, 33, 34, LEFT, osm_font_11, C_GRAY, "CHIP");
    m_homeTemp = label(s, 250, 30, 58, RIGHT, osm_font_16, C_WHITE, "--");
    m_homeTempBar = bar(s, 216, 55, 92, 4, C_GREEN);
    box(s, 216, 67, 92, 1, C_LINE);
    label(s, 216, 75, 30, LEFT, osm_font_11, C_GRAY, "FAN");
    m_homeFan = label(s, 240, 72, 68, RIGHT, osm_font_16, C_WHITE, "--");
    m_homeFanBar = bar(s, 216, 97, 92, 4, C_GRAY);

    m_homePower = valueCard(s, 4, 114, 75, 48, "WATT");
    m_homeEff = valueCard(s, 83, 114, 75, 48, "J/TH");
    m_homeBest = valueCard(s, 162, 114, 75, 48, "BEST DIFF");
    m_homeUptime = valueCard(s, 241, 114, 75, 48, "UPTIME");
    pageDots(s, 0);
}

void OsmScreens::createFocus()
{
    lv_obj_t *s = focus = screen();
    m_focusDot = box(s, 302, 9, 8, 8, C_DIM, 4);
    m_focusHash = label(s, 0, 26, 260, LEFT, osm_font_88, C_ORANGE, "-");
    m_focusUnit = label(s, 260, 66, 50, LEFT, osm_font_20, C_GRAY, "TH/s");
    box(s, 12, 109, 296, 1, C_LINE);
    m_focusTemp = label(s, 0, 114, 60, LEFT, osm_font_30, C_WHITE, "--");
    m_focusTempUnit = label(s, 60, 127, 24, LEFT, osm_font_13, C_GRAY, "°C");
    label(s, 0, 150, 106, CENTER, osm_font_11, C_GRAY, "CHIP");
    m_focusPower = label(s, 107, 114, 70, LEFT, osm_font_30, C_WHITE, "--");
    m_focusPowerUnit = label(s, 170, 127, 24, LEFT, osm_font_13, C_GRAY, "W");
    label(s, 107, 150, 106, CENTER, osm_font_11, C_GRAY, "POWER");
    m_focusBest = label(s, 214, 114, 106, CENTER, osm_font_30, C_WHITE, "--");
    label(s, 214, 150, 106, CENTER, osm_font_11, C_GRAY, "BEST DIFF");
}

void OsmScreens::createHunt()
{
    lv_obj_t *s = hunt = screen();
    topbar(s, "BLOCK HUNT");
    createStatus(s, m_huntStatus);
    card(s, 4, 26, 312, 78);
    label(s, 12, 31, 150, LEFT, osm_font_11, C_GRAY, "BEST SHARE EVER");
    label(s, 168, 31, 140, RIGHT, osm_font_11, C_GRAY, "NEEDED FOR A BLOCK");
    m_huntBest = label(s, 12, 44, 145, LEFT, osm_font_30, C_ORANGE, "--");
    m_huntNet = label(s, 163, 44, 145, RIGHT, osm_font_30, C_WHITE, "--");
    m_huntBar = bar(s, 12, 79, 296, 5, C_ORANGE);
    m_huntPercent = label(s, 12, 87, 296, CENTER, osm_font_11, C_GRAY, "");
    m_huntSession = valueCard(s, 4, 108, 101, 54, "THIS SESSION");
    m_huntShares = valueCard(s, 109, 108, 102, 54, "SHARES");
    m_huntBlocks = valueCard(s, 215, 108, 101, 54, "BLOCKS FOUND");
    pageDots(s, 1);
}

void OsmScreens::createClock()
{
    lv_obj_t *s = clock = screen();
    m_clockTime = label(s, 0, 16, 320, CENTER, osm_font_72, C_WHITE, "--:--");
    m_clockDate = label(s, 0, 84, 320, CENTER, osm_font_13, C_GRAY, "");
    m_clockPrice = valueCard(s, 4, 108, 101, 54, "BTC PRICE");
    m_clockBlock = valueCard(s, 109, 108, 102, 54, "BLOCK");
    m_clockHash = valueCard(s, 215, 108, 101, 54, "TH/s", C_ORANGE);
    pageDots(s, 2);
}

void OsmScreens::createNetwork()
{
    lv_obj_t *s = network = screen();
    topbar(s, "NETWORK");
    static const struct
    {
        int x, y;
        const char *caption;
    } cards[4] = {{4, 26, "DIFFICULTY"}, {162, 26, "HASHRATE (EH/s)"}, {4, 71, "BLOCK HEIGHT"}, {162, 71, "BLOCKS TO HALVING"}};
    lv_obj_t **values[4] = {&m_netDiff, &m_netHash, &m_netBlock, &m_netHalving};
    for (int i = 0; i < 4; i++) {
        card(s, cards[i].x, cards[i].y, 154, 42);
        label(s, cards[i].x + 8, cards[i].y + 4, 140, LEFT, osm_font_11, C_GRAY, cards[i].caption);
        *values[i] = label(s, cards[i].x + 8, cards[i].y + 17, 95, LEFT, osm_font_20, i == 1 ? C_ORANGE : C_WHITE, "--");
    }
    m_netHalvingPct = label(s, 254, 94, 54, RIGHT, osm_font_13, C_ORANGE, "");
    card(s, 4, 116, 312, 46);
    label(s, 12, 121, 92, LEFT, osm_font_11, C_GRAY, "FEES (sat/vB)");
    static const char *const fees[3] = {"LOW", "MEDIUM", "HIGH"};
    for (int i = 0; i < 3; i++) {
        int x = 112 + 68 * i;
        box(s, x - 4, 122, 1, 34, C_LINE);
        label(s, x, 121, 60, CENTER, osm_font_11, C_GRAY, fees[i]);
        m_netFee[i] = label(s, x, 135, 60, CENTER, osm_font_20, C_WHITE, "--");
    }
    pageDots(s, 3);
}

void OsmScreens::createDetails(const char *version)
{
    lv_obj_t *s = details = screen();
    topbar(s, "DETAILS");
    m_detIp = label(s, 100, 6, 104, LEFT, osm_font_11, C_GRAY, "");
    label(s, 206, 6, 108, RIGHT, osm_font_11, C_GRAY, version);
    card(s, 4, 26, 312, 36);
    m_detPoolDot = box(s, 12, 40, 8, 8, C_DIM, 4);
    m_detPool = label(s, 27, 34, 220, LEFT, osm_font_16, C_WHITE, "--");
    m_detPing = label(s, 250, 38, 58, RIGHT, osm_font_11, C_GRAY, "");
    static const char *const names[8] = {"Frequency", "Core voltage", "Input", "Current", "Regulator", "Fan 1", "Fan 2", "Network"};
    for (int c = 0; c < 2; c++) {
        int x = c ? 162 : 4;
        card(s, x, 66, 154, 96);
        for (int r = 0; r < 4; r++) {
            int y = 71 + 23 * r;
            label(s, x + 8, y + 1, 76, LEFT, osm_font_11, C_GRAY, names[4 * c + r]);
            m_detValue[4 * c + r] = label(s, x + 74, y, 72, RIGHT, osm_font_13, C_WHITE, "--");
            if (r) {
                box(s, x + 8, y - 4, 138, 1, C_LINE);
            }
        }
    }
    pageDots(s, 4);
}

// ------------------------------------------------------------------ values

void OsmScreens::setIp(const char *ip)
{
    snprintf(m_ip, sizeof(m_ip), "%s", ip);
    lv_label_set_text(m_homeIp, m_ip);
    lv_label_set_text(m_detIp, m_ip);
}

// green = connected, red = no pool; gray while the miner is still starting
static uint32_t poolColor(const OsmData &d)
{
    if (d.poolConnected) {
        return C_GREEN;
    }
    return d.uptime < POOL_START_S ? C_DIM : C_RED;
}

void OsmScreens::updateStatus(Status &s, const OsmData &d)
{
    show(s.dot, d.showPool);
    show(s.label, d.showPool);
    setBg(s.dot, poolColor(d));
    setColor(s.label, poolColor(d) == C_RED ? C_RED : C_GRAY);

    bool wifi = d.net == OsmData::Net::Wifi;
    int level = d.rssi >= -55 ? 4 : d.rssi >= -67 ? 3 : d.rssi >= -75 ? 2 : d.rssi > -90 ? 1 : 0;
    for (int i = 0; i < 4; i++) {
        show(s.bars[i], wifi);
        setBg(s.bars[i], i < level ? C_WHITE : C_DIM);
    }
    show(s.net, !wifi);
    lv_label_set_text(s.net, d.net == OsmData::Net::Can ? "CAN" : "LAN");
}

// Hashrate curve of the last hour with a filled area, written directly into the canvas buffer.
void OsmScreens::drawSpark(const float *v, lv_color_t color)
{
    if (!m_spark) {
        return;
    }
    const lv_color_t bg = lv_color_hex(C_CARD);
    const lv_color_t area = lv_color_mix(color, bg, 56);
    std::fill(m_sparkBuf, m_sparkBuf + SPARK_W * SPARK_H, bg);

    // Scale: single dips (restart of a chip, pool change) must not flatten the curve, so the
    // lowest 3 % do not count. At least 2 % of the hashrate, otherwise noise looks dramatic.
    static float sorted[SPARK_W];
    int n = 0;
    for (int i = 0; v && i < SPARK_W; i++) {
        if (v[i] >= 0) {
            sorted[n++] = v[i];
        }
    }
    if (n >= 2) {
        std::sort(sorted, sorted + n);
        float hi = sorted[n - 1], lo = sorted[n * 3 / 100];
        float span = std::max({hi - lo, 0.02f * hi, 1.0f});
        float mid = (hi + lo) / 2;
        lo = mid - span * 0.65f;
        hi = mid + span * 0.5f;

        auto yOf = [&](int i) { return (1.0f - std::clamp((v[i] - lo) / (hi - lo), 0.0f, 1.0f)) * (SPARK_H - 2) + 0.5f; };
        for (int x = 0; x < SPARK_W; x++) {
            if (v[x] < 0) {
                continue;
            }
            // vertical extent of the line in this column: half way to both neighbours
            float y = yOf(x), top = y, bottom = y;
            for (int k = x - 1; k <= x + 1; k += 2) {
                if (k >= 0 && k < SPARK_W && v[k] >= 0) {
                    float m = (y + yOf(k)) / 2;
                    top = std::min(top, m);
                    bottom = std::max(bottom, m);
                }
            }
            top -= 0.25f;
            bottom += 1.25f; // 1.5 px thick
            for (int row = 0; row < SPARK_H; row++) {
                float cover = std::clamp(std::min(bottom, row + 1.0f) - std::max(top, (float) row), 0.0f, 1.0f);
                lv_color_t back = row + 0.5f > y ? area : bg;
                m_sparkBuf[row * SPARK_W + x] = lv_color_mix(color, back, (uint8_t) (cover * 255));
            }
        }
    }
    lv_obj_invalidate(m_spark);
}

void OsmScreens::update(const OsmData &d)
{
    char buf[48];

    // without a pool the last hashrate is only a memory: gray
    const bool online = d.poolConnected || !d.showPool;
    const uint32_t hashColor = online ? C_ORANGE : C_GRAY;
    const float ths = d.hashrate / 1000.0f;

    updateStatus(m_homeStatus, d);
    updateStatus(m_huntStatus, d);

    // --- hashrate ---
    char hash[16];
    snprintf(hash, sizeof(hash), "%.*f", ths >= 99.995f ? 1 : 2, ths);
    lv_label_set_text(m_homeHash, hash);
    setColor(m_homeHash, hashColor);
    // unit right behind the number, smaller for two digits before the point
    int w = textWidth(hash, osm_font_40);
    bool wide = w > 88;
    lv_obj_set_style_text_font(m_homeUnit, wide ? &osm_font_13 : &osm_font_16, 0);
    lv_obj_set_pos(m_homeUnit, 12 + w + 4, wide ? 51 : 49);
    if (d.hashrate1h > 0) {
        snprintf(buf, sizeof(buf), "%.2f", d.hashrate1h / 1000.0f);
        lv_label_set_text(m_homeAvg, buf);
    } else {
        lv_label_set_text(m_homeAvg, "--");
    }
    drawSpark(d.spark, lv_color_hex(hashColor));

    // --- temperature and fan ---
    int temp = (int) lroundf(d.chipTemp);
    uint32_t tempColor = temp >= d.chipTempLimit - TEMP_WARN_MARGIN ? C_AMBER : C_GREEN;
    if (temp > 0) {
        snprintf(buf, sizeof(buf), "%d °C", temp);
    } else {
        snprintf(buf, sizeof(buf), "--");
    }
    lv_label_set_text(m_homeTemp, buf);
    setColor(m_homeTemp, tempColor == C_AMBER ? C_AMBER : C_WHITE);
    setBg(m_homeTempBar, tempColor);
    setBar(m_homeTempBar, 92, (d.chipTemp - 20) / std::max(1, d.chipTempLimit - 20)); // 20 C .. shutdown
    snprintf(buf, sizeof(buf), "%d", d.fanRpm);
    lv_label_set_text(m_homeFan, buf);
    setBar(m_homeFanBar, 92, d.fanPercent / 100.0f);

    // --- power, efficiency, best share, uptime ---
    char best[16], efficiency[16], power[16];
    snprintf(power, sizeof(power), "%.*f", d.power >= 99.95f ? 0 : 1, d.power);
    if (ths > 0 && d.power > 0 && d.power / ths < 1000) {
        snprintf(efficiency, sizeof(efficiency), "%.1f", d.power / ths);
    } else {
        snprintf(efficiency, sizeof(efficiency), "--");
    }
    fmtDiff(best, sizeof(best), d.bestDiff, "");
    lv_label_set_text(m_homePower, power);
    lv_label_set_text(m_homeEff, efficiency);
    lv_label_set_text(m_homeBest, best);
    fmtUptime(buf, sizeof(buf), d.uptime);
    lv_label_set_text(m_homeUptime, buf);

    // --- large hashrate ---
    setBg(m_focusDot, poolColor(d));
    show(m_focusDot, d.showPool);
    lv_label_set_text(m_focusHash, hash);
    setColor(m_focusHash, hashColor);
    int wNumber = textWidth(hash, osm_font_88), wUnit = textWidth("TH/s", osm_font_20);
    int x = std::max(0, (320 - wNumber - 10 - wUnit) / 2);
    lv_obj_set_width(m_focusHash, wNumber + 2);
    lv_obj_set_x(m_focusHash, x);
    lv_obj_set_x(m_focusUnit, x + wNumber + 10);
    auto pair = [](lv_obj_t *number, lv_obj_t *unit, const char *unitText, const char *text, int left, int width) {
        int a = textWidth(text, osm_font_30), b = textWidth(unitText, osm_font_13);
        int start = left + (width - a - 4 - b) / 2;
        lv_label_set_text(number, text);
        lv_obj_set_x(number, start);
        lv_obj_set_width(number, a + 2);
        lv_obj_set_x(unit, start + a + 4);
    };
    snprintf(buf, sizeof(buf), temp > 0 ? "%d" : "--", temp);
    pair(m_focusTemp, m_focusTempUnit, "°C", buf, 0, 106);
    setColor(m_focusTemp, tempColor == C_AMBER ? C_AMBER : C_WHITE);
    snprintf(buf, sizeof(buf), "%.0f", d.power);
    pair(m_focusPower, m_focusPowerUnit, "W", buf, 107, 106);
    lv_label_set_text(m_focusBest, best);

    // --- block hunt ---
    fmtDiff(buf, sizeof(buf), d.bestDiff, " ");
    lv_label_set_text(m_huntBest, buf);
    if (d.networkDiff > 0) {
        fmtDiff(buf, sizeof(buf), d.networkDiff, " ");
        lv_label_set_text(m_huntNet, buf);
        double percent = 100.0 * d.bestDiff / d.networkDiff; // linear: a logarithmic bar looks like "almost there"
        setBar(m_huntBar, 296, percent / 100.0);
        if (percent >= 100) {
            snprintf(buf, sizeof(buf), "Good enough for a block!");
        } else if (percent < 0.0001) {
            snprintf(buf, sizeof(buf), "less than 0.0001 %% of the block target");
        } else {
            snprintf(buf, sizeof(buf), "%.*f %% of the block target", percent >= 0.1 ? 2 : 4, percent);
        }
        lv_label_set_text(m_huntPercent, buf);
    } else {
        lv_label_set_text(m_huntNet, "--");
        lv_label_set_text(m_huntPercent, "");
        setBar(m_huntBar, 296, 0);
    }
    fmtDiff(buf, sizeof(buf), d.sessionDiff, "");
    lv_label_set_text(m_huntSession, buf);
    if (d.shares >= 10000000) {
        fmtDiff(buf, sizeof(buf), d.shares, "");
    } else {
        fmtGroups(buf, sizeof(buf), d.shares, ' ');
    }
    lv_label_set_text(m_huntShares, buf);
    snprintf(buf, sizeof(buf), "%" PRIu32, d.blocksFound);
    lv_label_set_text(m_huntBlocks, buf);
    setColor(m_huntBlocks, d.blocksFound ? C_ORANGE : C_WHITE);

    // --- clock ---
    if (d.year >= 2024) {
        static const char *const days[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
        static const char *const months[12] = {"January", "February", "March",     "April",   "May",      "June",
                                               "July",    "August",   "September", "October", "November", "December"};
        snprintf(buf, sizeof(buf), "%02d:%02d", d.hour, d.minute);
        lv_label_set_text(m_clockTime, buf);
        snprintf(buf, sizeof(buf), "%s, %d %s", days[d.weekday % 7], d.day, months[(d.month + 11) % 12]);
        lv_label_set_text(m_clockDate, buf);
    } else {
        lv_label_set_text(m_clockTime, "--:--");
        lv_label_set_text(m_clockDate, "Waiting for the time server");
    }
    if (d.btcPrice >= 1000000) {
        snprintf(buf, sizeof(buf), "$%.2fM", d.btcPrice / 1e6);
        lv_label_set_text(m_clockPrice, buf);
    } else if (d.btcPrice) {
        buf[0] = '$';
        fmtGroups(buf + 1, sizeof(buf) - 1, d.btcPrice, ',');
        lv_label_set_text(m_clockPrice, buf);
    } else {
        lv_label_set_text(m_clockPrice, "--");
    }
    lv_label_set_text(m_clockHash, hash);
    setColor(m_clockHash, hashColor);

    // --- network ---
    auto number = [&buf](lv_obj_t *lbl, uint64_t v, const char *suffix) {
        if (v) {
            snprintf(buf, sizeof(buf), "%" PRIu64 "%s", v, suffix);
            lv_label_set_text(lbl, buf);
        } else {
            lv_label_set_text(lbl, "--");
        }
    };
    if (d.blockHeight) {
        fmtGroups(buf, sizeof(buf), d.blockHeight, ' ');
        lv_label_set_text(m_clockBlock, buf);
        lv_label_set_text(m_netBlock, buf);
        fmtGroups(buf, sizeof(buf), d.blocksToHalving, ' ');
        lv_label_set_text(m_netHalving, buf);
        snprintf(buf, sizeof(buf), "%" PRIu32 "%%", d.halvingPercent);
        lv_label_set_text(m_netHalvingPct, buf);
    } else {
        lv_label_set_text(m_clockBlock, "--");
        lv_label_set_text(m_netBlock, "--");
        lv_label_set_text(m_netHalving, "--");
        lv_label_set_text(m_netHalvingPct, "");
    }
    number(m_netDiff, d.netDifficultyT, " T");
    number(m_netHash, d.netHash, "");
    number(m_netFee[0], d.feeLow, "");
    number(m_netFee[1], d.feeMedium, "");
    number(m_netFee[2], d.feeHigh, "");

    // --- details ---
    show(m_detPoolDot, d.showPool);
    setBg(m_detPoolDot, poolColor(d));
    if (d.poolNumber) {
        snprintf(buf, sizeof(buf), "%d: %s", d.poolNumber, d.poolHost);
    } else {
        snprintf(buf, sizeof(buf), "%s", d.poolHost && d.poolHost[0] ? d.poolHost : "--");
    }
    lv_label_set_text(m_detPool, buf);
    if (d.pingMs > 0) {
        snprintf(buf, sizeof(buf), "%d ms", d.pingMs);
        lv_label_set_text(m_detPing, buf);
    } else {
        lv_label_set_text(m_detPing, "");
    }
    auto detail = [&](int i, bool valid, const char *fmt, auto value) {
        if (valid) {
            snprintf(buf, sizeof(buf), fmt, value);
            lv_label_set_text(m_detValue[i], buf);
        } else {
            lv_label_set_text(m_detValue[i], "--");
        }
    };
    detail(0, d.frequency > 0, "%d MHz", d.frequency);
    detail(1, d.vcoreMv > 0, "%d mV", d.vcoreMv);
    detail(2, d.vin > 0, "%.2f V", d.vin);
    detail(3, d.iin > 0, "%.2f A", d.iin);
    detail(4, d.vrTemp > 0, "%.0f °C", d.vrTemp);
    detail(5, true, "%d rpm", d.fanRpm);
    detail(6, d.fan2Rpm > 0, "%d rpm", d.fan2Rpm);
    if (d.net == OsmData::Net::Wifi) {
        detail(7, d.rssi > -90, "%d dBm", d.rssi);
    } else {
        lv_label_set_text(m_detValue[7], d.net == OsmData::Net::Can ? "CAN" : "Ethernet");
    }
}

// ------------------------------------------------------------------ fault page

lv_obj_t *OsmScreens::createFault(lv_obj_t *parent, const OsmFault &fault, uint32_t code)
{
    lv_obj_t *s = box(parent, 0, 0, 320, 170, C_FAULT_BG);
    box(s, 0, 0, 320, 6, C_RED);
    label(s, 4, 15, 312, CENTER, osm_font_30, C_WHITE, fault.title);
    label(s, 4, 52, 312, CENTER, osm_font_16, C_WHITE, fault.line);
    card(s, 16, 80, 288, 62);
    for (int i = 0; i < 3; i++) {
        if (fault.steps[i]) {
            char buf[64];
            snprintf(buf, sizeof(buf), "%d. %s", i + 1, fault.steps[i]);
            label(s, 26, 85 + 18 * i, 272, LEFT, osm_font_13, C_WHITE, buf);
        }
    }
    // for support: address of the web interface and the fault code
    char buf[48];
    snprintf(buf, sizeof(buf), "%s%sCode %08" PRIX32, m_ip, m_ip[0] ? "   -   " : "", code);
    label(s, 4, 150, 312, CENTER, osm_font_11, C_GRAY, buf);
    return s;
}
