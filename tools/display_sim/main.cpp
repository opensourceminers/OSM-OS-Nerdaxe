// Renders the pages of main/displays/osm on the computer, see run.sh
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <string>

#include "osm_ui.h"

static lv_color_t s_frame[320 * 170];
static std::string s_out;

static void flush(lv_disp_drv_t *drv, const lv_area_t *a, lv_color_t *c)
{
    for (int y = a->y1; y <= a->y2; y++) {
        for (int x = a->x1; x <= a->x2; x++) {
            s_frame[y * 320 + x] = *c++;
        }
    }
    lv_disp_flush_ready(drv);
}

static void run(int ms)
{
    for (int t = 0; t < ms; t += 20) {
        lv_tick_inc(20);
        lv_timer_handler();
    }
}

static void save(const char *name)
{
    lv_refr_now(NULL);
    FILE *f = fopen((s_out + "/" + name + ".ppm").c_str(), "wb");
    fprintf(f, "P6\n320 170\n255\n");
    for (const lv_color_t &c : s_frame) {
        uint32_t rgb = lv_color_to32(c);
        unsigned char p[3] = {(unsigned char) (rgb >> 16), (unsigned char) (rgb >> 8), (unsigned char) rgb};
        fwrite(p, 1, 3, f);
    }
    fclose(f);
}

// a picture every 60 ms, for a preview of the animations
static void film(int ms)
{
    static int frame = 0;
    for (int t = 0; t < ms; t += 60) {
        run(60);
        char name[24];
        snprintf(name, sizeof(name), "f%05d", frame++);
        save(name);
    }
}

static void show(int page, const char *name, int ms = 1500)
{
    lv_scr_load(osm_ui_page(page));
    run(ms);
    if (name) {
        save(name);
    }
}

// not a real code, only its look
static void fakeQr(int page, int n)
{
    static uint8_t m[64 * 64];
    uint32_t v = 12345;
    for (int i = 0; i < n * n; i++) {
        int x = i % n, y = i / n;
        v = v * 1103515245 + 12345;
        m[i] = (v >> 16) & 1;
        for (int k = 0; k < 3; k++) {
            int cx = k == 1 ? n - 4 : 3, cy = k == 2 ? n - 4 : 3;
            int d = std::max(abs(x - cx), abs(y - cy));
            if (d <= 4) {
                m[i] = d != 2 && d != 4;
            }
        }
    }
    osm_ui_set_qr(page, m, n);
}

static void fillChart(osm_data_t &d, float scale, int from = 0)
{
    for (int i = 0; i < OSM_CHART_POINTS; i++) {
        float x = i;
        d.chart[i] = i < from ? -1 : scale * (4890 + 25 * sinf(x / 3.1f) + 20 * sinf(x / 7.7f) + 30 * sinf(x / 19.0f));
    }
}

int main(int argc, char **argv)
{
    s_out = argc > 1 ? argv[1] : ".";
    lv_init();
    static lv_disp_draw_buf_t buf;
    static lv_color_t mem[320 * 170 / 4]; // same size as on the device
    lv_disp_draw_buf_init(&buf, mem, NULL, 320 * 170 / 4);
    static lv_disp_drv_t drv;
    lv_disp_drv_init(&drv);
    drv.hor_res = 320;
    drv.ver_res = 170;
    drv.flush_cb = flush;
    drv.draw_buf = &buf;
    lv_disp_drv_register(&drv);

    if (!osm_ui_create("NerdQaxe ++", "v2.0.0.1-osm")) {
        return 1;
    }
    fakeQr(OSM_PAGE_CONNECT, 37);
    fakeQr(OSM_PAGE_PORTAL, 29);
    fakeQr(OSM_PAGE_OTP, 41);

    lv_scr_load(osm_ui_page(OSM_PAGE_START));
    static const int at[] = {300, 800, 1200, 1500, 1700, 2000, 3200};
    int t = 0;
    for (int ms : at) {
        run(ms - t);
        t = ms;
        char name[32];
        snprintf(name, sizeof(name), ms == 3200 ? "01_start" : "00_start_%04d", ms);
        save(name);
    }
    osm_ui_set_status("Connecting to WiFi...");
    show(OSM_PAGE_CONNECT, "02_connect");
    osm_ui_set_ssid("Nerdaxe_A1B2");
    show(OSM_PAGE_PORTAL, "03_portal");
    osm_ui_set_ip("192.168.1.100");
    show(OSM_PAGE_HOME, "04_home_empty"); // before the first values

    osm_data_t d = {};
    d.hashrate = 4872.9f;
    d.hashrate_expected = 4902;
    d.hashrate_1h = 4889.7f;
    fillChart(d, 1);
    d.chip_temp = 60;
    d.chip_temp_limit = 70;
    d.vr_temp = 59.9f;
    d.fan_rpm = 1150;
    d.fan_percent = 36;
    d.fan2_rpm = -1;
    d.power = 85.5f;
    d.vin = 11.64f;
    d.iin = 7.38f;
    d.vcore_mv = 1148;
    d.frequency = 600;
    d.uptime = 448321;
    d.best_diff = 578344884237ull;
    d.session_diff = 287030354;
    d.network_diff = 134.676e12;
    d.shares = 56484;
    d.show_pool = d.pool_connected = true;
    d.rssi = -61;
    d.ping_ms = 17;
    d.year = 2026, d.month = 12, d.day = 22, d.weekday = 2, d.hour = 13, d.minute = 47, d.second = 33;
    d.btc_price = 47605;
    d.block_height = 979567;
    d.net_hash = 967;
    d.blocks_to_halving = 70433;
    d.halving_percent = 66;
    d.fee_low = 1, d.fee_medium = 2, d.fee_high = 5;
    strcpy(d.pool_host, "pool.opensourceminers.de");
    const osm_data_t normal = d;

    auto pages = [&](const char *suffix) {
        static const char *const names[] = {"04_home", "05_focus", "06_hunt", "07_clock", "08_network", "09_details"};
        for (int p = OSM_PAGE_HOME; p <= OSM_PAGE_DETAILS; p++) {
            show(p, (std::string(names[p - OSM_PAGE_HOME]) + suffix).c_str());
        }
    };
    osm_ui_update(&d);

    if (argc > 2 && !strcmp(argv[2], "film")) {
        lv_scr_load(osm_ui_page(OSM_PAGE_START));
        film(3400);
        auto next = [&](int page, bool share, int ms) {
            lv_scr_load_anim(osm_ui_page(page), LV_SCR_LOAD_ANIM_MOVE_LEFT, 350, 0, false);
            film(900);
            if (share) {
                d.shares++;
                d.hashrate += 31;
                osm_ui_update(&d);
                osm_ui_share();
            }
            film(ms);
        };
        next(OSM_PAGE_HOME, true, 2100);
        next(OSM_PAGE_FOCUS, true, 1200);
        next(OSM_PAGE_HUNT, true, 2400);
        next(OSM_PAGE_CLOCK, false, 1500);
        next(OSM_PAGE_NETWORK, false, 1200);
        next(OSM_PAGE_DETAILS, false, 900);
        osm_ui_block_found(979568);
        film(3600);
        osm_ui_block_found_hide();
        return 0;
    }
    pages("");

    // a share: the gauge lights up green, the cube gets a push
    show(OSM_PAGE_HOME, nullptr);
    d.shares++;
    osm_ui_update(&d);
    osm_ui_share();
    run(200);
    save("10_home_share");
    run(500);
    save("10_home_share_fading");
    run(700);
    save("10_home_share_over");
    show(OSM_PAGE_HUNT, nullptr);
    d.shares++;
    osm_ui_update(&d);
    osm_ui_share();
    run(300);
    save("11_hunt_share");

    d = normal;
    d.chip_temp = 68;
    osm_ui_update(&d);
    show(OSM_PAGE_HOME, "12_home_hot");
    d = normal;
    d.pool_connected = false;
    osm_ui_update(&d);
    show(OSM_PAGE_HOME, "13_home_nopool");
    show(OSM_PAGE_FOCUS, "14_focus_nopool");

    // wide values
    d = normal;
    d.hashrate = 20120;
    d.hashrate_expected = 20480;
    d.hashrate_1h = 20480;
    fillChart(d, 4.1f, 60);
    d.power = 1240.4f;
    d.fan_rpm = 12500;
    d.fan2_rpm = 12480;
    d.fan_percent = 100;
    d.uptime = 99 * 86400 + 23 * 3600;
    d.best_diff = 999400000000ull;
    d.session_diff = 88800000000ull;
    d.shares = 12345678;
    d.blocks_found = 2;
    d.btc_price = 1234567;
    d.net_hash = 12345;
    d.fee_low = 120, d.fee_medium = 450, d.fee_high = 1200;
    d.net = OSM_NET_ETH;
    d.pool_number = 2;
    d.hour = 20, d.minute = 0;
    d.month = 9, d.weekday = 3;
    strcpy(d.pool_host, "a-very-long-pool-name.somewhere.example.com");
    osm_ui_update(&d);
    pages("_wide");

    // small miner, no mempool values, clock not set, CAN slave
    d = {};
    d.hashrate = 512.3f;
    d.hashrate_expected = 530;
    d.chip_temp_limit = 70;
    d.fan2_rpm = -1;
    d.net = OSM_NET_CAN;
    for (float &v : d.chart) {
        v = -1;
    }
    osm_ui_update(&d);
    pages("_bare");

    // sensors without a value
    d.chip_temp = d.vr_temp = d.power = NAN;
    d.hashrate = d.hashrate_expected = 0;
    osm_ui_update(&d);
    pages("_nan");

    osm_ui_update(&normal);
    show(OSM_PAGE_OTP, "20_otp");
    osm_ui_log("Self test\nASICs found: 4 of 4\nPower: 85.5 W\nPASSED");
    show(OSM_PAGE_LOG, "21_log");
    show(OSM_PAGE_OFF, "22_off");
    show(OSM_PAGE_HOME, nullptr);
    for (int i = 0; i <= OSM_FAULT_PAUSED; i++) {
        osm_ui_fault(i, 71, 0x47);
        run(500);
        char name[32];
        snprintf(name, sizeof(name), "3%d_fault", i);
        save(name);
    }
    show(OSM_PAGE_DETAILS, "38_details_during_fault");
    osm_ui_fault_hide();
    show(OSM_PAGE_HOME, nullptr);
    osm_ui_block_found(979568);
    run(300);
    save("40_block_0300");
    run(2200);
    save("41_block");
    osm_ui_block_found_hide();
    osm_ui_box("Shutdown in 3", 0.4f);
    run(100);
    save("42_box");
    osm_ui_box(nullptr, 0);
    osm_ui_run(false);
    osm_ui_update(&normal);
    osm_ui_run(true);
    run(200);
    save("43_home_again");
    return 0;
}
