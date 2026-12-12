#pragma once

// OSM: the miner reports its values to the bitaxe.de app service, so the app can
// show them away from home without a hub or VPN. Off by default, switched on per
// miner from the app (PATCH /api/system {"telemetry": true}).
//
// Identity: a random 32-byte secret S is created on the first switch-on and kept
// in the config (survives OTA, a fresh flash creates a new one). From it:
//   id      = first 16 bytes of HMAC-SHA256(S, "id"), hex   (public)
//   postKey = HMAC-SHA256(S, "post"), hex                   (only sent to the service)
//   readKey = HMAC-SHA256(S, "read"), hex                   (only via GET /api/system/telemetry)
// Interface: docs/TELEMETRIE.md in the bitaxe-de-app repository.

#include <pthread.h>
#include <stdint.h>

#include "ArduinoJson.h"

#define OSM_TELEMETRY_DEFAULT_URL "https://pool.bitaxe.de/api/app/v1/telemetry"
#define OSM_TELEMETRY_INTERVAL_DEFAULT 60
#define OSM_TELEMETRY_INTERVAL_MIN 30
#define OSM_TELEMETRY_INTERVAL_MAX 300
#define OSM_TELEMETRY_URL_MAX 160

class OsmTelemetry {
  protected:
    pthread_mutex_t m_mutex = PTHREAD_MUTEX_INITIALIZER;

    bool m_enabled = false;
    uint16_t m_intervalS = OSM_TELEMETRY_INTERVAL_DEFAULT;
    char m_url[OSM_TELEMETRY_URL_MAX] = {};

    bool m_haveKeys = false;
    char m_id[33] = {};
    char m_postKey[65] = {};
    char m_readKey[65] = {};
    char m_readKeyHash[65] = {};

    int64_t m_lastOkUs = 0;     // esp_timer time of the last accepted report, 0 = none yet
    char m_lastError[64] = {};  // empty = no error
    int64_t m_nextPostUs = 0;   // esp_timer time of the next report
    bool m_taskStarted = false;

    char *m_payload = nullptr;

    static void taskWrapper(void *pv);
    void task();
    int post();  // returns the seconds until the next report
    bool buildReport(char *buf, size_t len, const char *id, const char *readKeyHash);
    void setError(const char *msg);
    void deriveKeysLocked(const char *secretHex);

  public:
    // reads enabled/interval/url/secret from the config (boot and after PATCH)
    void loadSettings();
    // creates the secret on the first switch-on; the caller flushes the config
    void ensureSecret();
    void start();

    // block for GET /api/system/info, without keys
    void getInfoJson(JsonObject obj);
    // block for GET /api/system/telemetry, with the readKey
    void getLocalJson(JsonObject obj);
};

extern OsmTelemetry OSM_TELEMETRY;
