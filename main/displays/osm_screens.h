#pragma once

#include <stdint.h>

#include "lvgl.h"

// Screens of the OSM display design (Open Source Miners), 320 x 170, drawn with LVGL objects.
//
// No ESP-IDF or firmware dependencies on purpose: tools/display_sim compiles this file on the
// computer and writes every screen as a picture. The firmware side (reading the values, buttons,
// changing the screens) is in displayDriver.cpp and ui.cpp.

// Values shown on the screens; filled by DisplayDriver::updateOsmScreens() every 5 s
struct OsmData
{
    static constexpr int SPARK_POINTS = 184; // one point per pixel column of the hashrate curve

    // hashrate in GH/s
    float hashrate = 0;
    float hashrate1h = 0;               // average of the last hour, 0 = not available yet
    const float *spark = nullptr;       // SPARK_POINTS values, oldest first, < 0 = no data
    bool showPool = true;               // false on CAN slaves (the master has the pool connection)
    bool poolConnected = false;

    enum class Net : uint8_t { Wifi, Ethernet, Can } net = Net::Wifi;
    int rssi = -90; // dBm

    float chipTemp = 0;
    int chipTempLimit = 70; // switches off at this temperature
    float vrTemp = 0;
    int fanRpm = 0;
    int fanPercent = 0;
    int fan2Rpm = -1; // -1 = no second fan

    float power = 0;    // W
    float vin = 0;      // V
    float iin = 0;      // A
    int vcoreMv = 0;
    int frequency = 0;  // MHz
    uint32_t uptime = 0; // s

    uint64_t bestDiff = 0;
    uint64_t sessionDiff = 0;
    double networkDiff = 0; // 0 = unknown
    uint64_t shares = 0;
    uint32_t blocksFound = 0;

    const char *poolHost = "";
    int poolNumber = 0; // dual pool: 1 or 2, else 0
    int pingMs = 0;

    // clock; year < 2024 = time not set yet
    int year = 0, month = 0, day = 0, weekday = 0, hour = 0, minute = 0; // month 1-12, weekday 0 = Sunday

    // from the mempool API; 0 = not available
    uint32_t btcPrice = 0;
    uint32_t blockHeight = 0;
    uint64_t netHash = 0; // EH/s
    uint64_t netDifficultyT = 0;
    uint32_t blocksToHalving = 0;
    uint32_t halvingPercent = 0;
    uint32_t feeLow = 0, feeMedium = 0, feeHigh = 0;
};

// Text of the fault page. title and line: one line each, steps: up to three lines
struct OsmFault
{
    const char *title;
    const char *line;
    const char *steps[3];
};

class OsmScreens {
  public:
    // screens
    lv_obj_t *start = nullptr;
    lv_obj_t *connect = nullptr;
    lv_obj_t *portal = nullptr;
    lv_obj_t *home = nullptr;
    lv_obj_t *focus = nullptr; // large hashrate, shown instead of home if selected
    lv_obj_t *hunt = nullptr;
    lv_obj_t *clock = nullptr;
    lv_obj_t *network = nullptr;
    lv_obj_t *details = nullptr;

    // labels set by the firmware directly
    lv_obj_t *lbStatus = nullptr; // connect: "Connecting to WiFi..."
    lv_obj_t *lbSsid = nullptr;   // portal: name of the hotspot

    // white field of the donation QR code on the connect screen (code: UI::addDonationQr())
    static constexpr int QR_X = 226, QR_Y = 46, QR_SIZE = 80;

    void create(const char *deviceName, const char *version);
    void setIp(const char *ip);
    void update(const OsmData &d);

    // fault page as a child of parent (it covers the whole screen), delete it with lv_obj_del()
    lv_obj_t *createFault(lv_obj_t *parent, const OsmFault &fault, uint32_t code);

  protected:
    // pool and network status in the top bar
    struct Status
    {
        lv_obj_t *dot = nullptr;
        lv_obj_t *label = nullptr;
        lv_obj_t *bars[4] = {};
        lv_obj_t *net = nullptr; // "LAN" / "CAN" instead of the bars
    };

    char m_ip[24] = "";
    lv_color_t *m_sparkBuf = nullptr;
    lv_obj_t *m_spark = nullptr;

    // home
    Status m_homeStatus;
    lv_obj_t *m_homeIp = nullptr, *m_homeHash = nullptr, *m_homeUnit = nullptr, *m_homeAvg = nullptr;
    lv_obj_t *m_homeTemp = nullptr, *m_homeTempBar = nullptr, *m_homeFan = nullptr, *m_homeFanBar = nullptr;
    lv_obj_t *m_homePower = nullptr, *m_homeEff = nullptr, *m_homeBest = nullptr, *m_homeUptime = nullptr;
    // focus
    lv_obj_t *m_focusDot = nullptr, *m_focusHash = nullptr, *m_focusUnit = nullptr;
    lv_obj_t *m_focusTemp = nullptr, *m_focusTempUnit = nullptr, *m_focusPower = nullptr, *m_focusPowerUnit = nullptr;
    lv_obj_t *m_focusBest = nullptr;
    // hunt
    Status m_huntStatus;
    lv_obj_t *m_huntBest = nullptr, *m_huntNet = nullptr, *m_huntBar = nullptr, *m_huntPercent = nullptr;
    lv_obj_t *m_huntSession = nullptr, *m_huntShares = nullptr, *m_huntBlocks = nullptr;
    // clock
    lv_obj_t *m_clockTime = nullptr, *m_clockDate = nullptr, *m_clockPrice = nullptr, *m_clockBlock = nullptr;
    lv_obj_t *m_clockHash = nullptr;
    // network
    lv_obj_t *m_netDiff = nullptr, *m_netHash = nullptr, *m_netBlock = nullptr, *m_netHalving = nullptr;
    lv_obj_t *m_netHalvingPct = nullptr, *m_netFee[3] = {};
    // details
    lv_obj_t *m_detIp = nullptr, *m_detPoolDot = nullptr, *m_detPool = nullptr, *m_detPing = nullptr;
    lv_obj_t *m_detValue[8] = {};

    void createStart(const char *deviceName, const char *version);
    void createConnect(const char *deviceName);
    void createPortal();
    void createHome(const char *deviceName);
    void createFocus();
    void createHunt();
    void createClock();
    void createNetwork();
    void createDetails(const char *version);

    void createStatus(lv_obj_t *scr, Status &s);
    void updateStatus(Status &s, const OsmData &d);
    void drawSpark(const float *values, lv_color_t color);
};
