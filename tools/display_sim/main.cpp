// Renders the display screens of main/displays/osm_screens.cpp on the computer, see run.sh
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include "osm_faults.h"
#include "osm_screens.h"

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

static void save(lv_obj_t *scr, const char *name)
{
    lv_disp_load_scr(scr);
    lv_obj_invalidate(scr);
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

    // hashrate curve: file with 184 values in GH/s or an artificial one
    std::vector<float> spark;
    if (FILE *f = argc > 2 ? fopen(argv[2], "r") : nullptr) {
        float v;
        while (fscanf(f, "%f", &v) == 1) {
            spark.push_back(v);
        }
        fclose(f);
    }
    while (spark.size() < OsmData::SPARK_POINTS) {
        float i = spark.size();
        spark.push_back(4890 + 25 * sinf(i / 3.1f) + 20 * sinf(i / 1.7f) + 15 * sinf(i / 11.0f));
    }

    OsmData d;
    d.hashrate = 4872.9f;
    d.hashrate1h = 4889.7f;
    d.spark = spark.data();
    d.poolConnected = true;
    d.rssi = -61;
    d.chipTemp = 60;
    d.vrTemp = 59.9f;
    d.fanRpm = 1150;
    d.fanPercent = 36;
    d.power = 85.5f;
    d.vin = 11.64f;
    d.iin = 7.38f;
    d.vcoreMv = 1148;
    d.frequency = 600;
    d.uptime = 448321;
    d.bestDiff = 578344884237ull;
    d.sessionDiff = 287030354;
    d.networkDiff = 134.676e12;
    d.shares = 56484;
    d.poolHost = "pool.opensourceminers.de";
    d.pingMs = 17;
    d.year = 2026;
    d.month = 12;
    d.day = 22;
    d.weekday = 2;
    d.hour = 13;
    d.minute = 47;
    d.btcPrice = 47605;
    d.blockHeight = 979567;
    d.netHash = 967;
    d.netDifficultyT = 135;
    d.blocksToHalving = 70433;
    d.halvingPercent = 66;
    d.feeLow = 1;
    d.feeMedium = 2;
    d.feeHigh = 5;

    OsmScreens s;
    s.create("NerdQaxe ++", "v1.1.3.11-osm");
    s.setIp("192.168.20.191");
    lv_label_set_text(s.lbStatus, "Connecting to WiFi...");
    lv_label_set_text(s.lbSsid, "Nerdaxe_A1B2");
    s.update(d);
    save(s.start, "01_start");
    save(s.connect, "02_connect");
    save(s.portal, "03_portal");
    save(s.home, "04_home");
    save(s.focus, "05_focus");
    save(s.hunt, "06_hunt");
    save(s.clock, "07_clock");
    save(s.network, "08_network");
    save(s.details, "09_details");

    OsmData x = d;
    x.chipTemp = 68;
    s.update(x);
    save(s.home, "10_home_hot");
    save(s.focus, "11_focus_hot");
    x = d;
    x.poolConnected = false;
    s.update(x);
    save(s.home, "12_home_nopool");
    save(s.focus, "13_focus_nopool");

    // wide values: two digits before the point, long texts
    x = d;
    for (float &v : spark) {
        v *= 4.1f;
    }
    x.hashrate = 20120;
    x.hashrate1h = 20480;
    x.power = 1240.4f;
    x.fanRpm = 12500;
    x.fanPercent = 100;
    x.uptime = 99 * 86400 + 23 * 3600;
    x.bestDiff = 999400000000ull;
    x.sessionDiff = 88800000000ull;
    x.shares = 12345678;
    x.blocksFound = 2;
    x.btcPrice = 1234567;
    x.blockHeight = 1049999;
    x.feeLow = 1000;
    x.feeMedium = 2000;
    x.feeHigh = 3500;
    x.netHash = 1967;
    x.netDifficultyT = 1135;
    x.net = OsmData::Net::Ethernet;
    x.poolHost = "eu-central.stratum.a-very-long-pool-name.example.org";
    x.poolNumber = 2;
    x.pingMs = 1250;
    x.fan2Rpm = 3150;
    x.iin = 103.52f;
    x.hour = 0;
    x.minute = 0;
    x.weekday = 3;
    x.month = 9;
    x.day = 30;
    s.setIp("192.168.100.100");
    s.update(x);
    save(s.home, "20_wide_home");
    save(s.focus, "21_wide_focus");
    save(s.hunt, "22_wide_hunt");
    save(s.clock, "23_wide_clock");
    save(s.network, "24_wide_network");
    save(s.details, "25_wide_details");

    // right after the start: nothing known yet
    OsmData e;
    s.setIp("");
    s.update(e);
    save(s.home, "30_empty_home");
    save(s.focus, "31_empty_focus");
    save(s.hunt, "32_empty_hunt");
    save(s.clock, "33_empty_clock");
    save(s.network, "34_empty_network");
    save(s.details, "35_empty_details");

    // small miner as CAN slave, curve only partly filled and with a dip
    x = d;
    x.hashrate = 512;
    x.hashrate1h = 498;
    x.power = 14.2f;
    x.bestDiff = 5300000;
    x.showPool = false;
    x.net = OsmData::Net::Can;
    x.uptime = 1935;
    for (int i = 0; i < OsmData::SPARK_POINTS; i++) {
        spark[i] = i < 100 ? -1 : 500 + 10 * sinf(i / 2.0f) - (i == 140 ? 300 : 0);
    }
    s.setIp("CAN ID: 3");
    s.update(x);
    save(s.home, "40_small_home");
    save(s.hunt, "41_small_hunt");

    // all fault pages
    s.setIp("192.168.20.191");
    for (int i = 0; i < (int) OsmFaultId::COUNT; i++) {
        char line[48];
        OsmFault f = osmFault((OsmFaultId) i, 71, line, sizeof(line));
        lv_obj_t *o = s.createFault(s.home, f, 0x47463C41);
        char name[24];
        snprintf(name, sizeof(name), "5%d_fault", i);
        save(s.home, name);
        lv_obj_del(o);
    }
    return 0;
}
