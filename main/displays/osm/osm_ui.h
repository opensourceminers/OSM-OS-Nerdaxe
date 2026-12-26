#pragma once

// The display of the OSM firmware (Open Source Miners), 320 x 170: start animation, setup pages,
// the pages of the running miner, fault and block pages. Everything is painted by osm_paint.cpp;
// LVGL shows the pictures, moves the pages and calls the animation timer.
//
// C interface for components/rust_core/src/display/ui.rs. No firmware dependencies:
// tools/display_sim compiles the same files on the computer. All functions need the LVGL lock;
// osm_ui_page() and osm_ui_box() paint, the others only store and the next LVGL timer tick paints.

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OSM_CHART_POINTS 160

typedef enum
{
    OSM_PAGE_START,
    OSM_PAGE_CONNECT,
    OSM_PAGE_PORTAL,
    OSM_PAGE_HOME,
    OSM_PAGE_FOCUS, // large hashrate, instead of the home page if selected
    OSM_PAGE_HUNT,
    OSM_PAGE_CLOCK,
    OSM_PAGE_NETWORK,
    OSM_PAGE_DETAILS,
    OSM_PAGE_OTP,
    OSM_PAGE_LOG,
    OSM_PAGE_OFF,
    OSM_PAGE_COUNT
} osm_page_t;

typedef enum
{
    OSM_NET_WIFI,
    OSM_NET_ETH,
    OSM_NET_CAN
} osm_net_t;

typedef enum
{
    OSM_FAULT_CHIP_TEMP,
    OSM_FAULT_VR_TEMP,
    OSM_FAULT_POWER_SUPPLY,
    OSM_FAULT_CURRENT,
    OSM_FAULT_VOLTAGE,
    OSM_FAULT_POOL_CHECK,
    OSM_FAULT_OTHER,
    OSM_FAULT_PAUSED // not a fault: mining paused by the user
} osm_fault_t;

// The values shown (a mirror is in display/ui.rs: same order and types)
typedef struct
{
    float hashrate;          // GH/s
    float hashrate_expected; // of frequency and chips, 0 = unknown
    float hashrate_1h;       // average, 0 = not available yet
    float chart[OSM_CHART_POINTS]; // last hour, oldest first, < 0 = no data
    float chip_temp;
    float vr_temp;
    float power; // W
    float vin;   // V
    float iin;   // A
    double network_diff; // 0 = unknown
    uint64_t best_diff;
    uint64_t session_diff;
    uint64_t shares;
    int32_t chip_temp_limit; // switches off at this temperature
    int32_t fan_rpm;
    int32_t fan_percent;
    int32_t fan2_rpm; // -1 = no second fan
    int32_t vcore_mv;
    int32_t frequency; // MHz
    int32_t rssi;      // dBm
    int32_t ping_ms;
    int32_t pool_number; // dual pool: 1 or 2, else 0
    uint32_t uptime;     // s
    uint32_t blocks_found;
    int32_t year, month, day, weekday, hour, minute, second; // year < 2024 = not set, weekday 0 = Sunday
    uint32_t btc_price; // these from the mempool API, 0 = not available
    uint32_t block_height;
    uint32_t net_hash; // EH/s
    uint32_t blocks_to_halving;
    uint32_t halving_percent;
    uint32_t fee_low, fee_medium, fee_high;
    uint8_t net; // osm_net_t
    bool show_pool; // false on CAN slaves (the master has the pool connection)
    bool pool_connected;
    char pool_host[64];
} osm_data_t;

// false without memory (nothing is shown then)
bool osm_ui_create(const char *device_name, const char *version);

// Paints a page and returns its screen, to be loaded with lv_scr_load_anim(). There are two
// screens in turns, so the page before stays visible during the animation.
lv_obj_t *osm_ui_page(int page);

void osm_ui_update(const osm_data_t *d);
void osm_ui_share(void); // the pool accepted a share
void osm_ui_set_ip(const char *ip);
void osm_ui_set_ssid(const char *ssid);
void osm_ui_set_status(const char *text); // connect page
void osm_ui_log(const char *text);        // log page

// QR codes: n x n modules, one byte each (1 = dark), copied
void osm_ui_set_qr(int page, const uint8_t *modules, int n);

// Fault or pause page. It covers the main and the setup pages; the others stay reachable.
void osm_ui_fault(int fault, int temp, uint32_t code);
void osm_ui_fault_hide(void);

void osm_ui_block_found(uint32_t height); // 0 = height unknown
void osm_ui_block_found_hide(void);

// A small box above everything: a text and a bar (fraction 0..1). NULL: hide
void osm_ui_box(const char *text, float fraction);

// Display off: no animations
void osm_ui_run(bool on);

#ifdef __cplusplus
}
#endif
