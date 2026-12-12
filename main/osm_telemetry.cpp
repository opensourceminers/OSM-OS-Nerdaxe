#include "osm_telemetry.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "esp_app_desc.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/md.h"
#include "mbedtls/sha256.h"

#include "crt_bundle.h"
#include "global_state.h"
#include "macros.h"
#include "nvs_config.h"
#include "psram_allocator.h"
#include "utils.h"

static const char *TAG = "telemetry";

#define PAYLOAD_LEN 1024
#define START_DELAY_MIN_S 5
#define START_DELAY_MAX_S 60
#define SWITCH_ON_DELAY_S 3
#define RETRY_AFTER_MAX_S 3600
#define HTTP_TIMEOUT_MS 10000

OsmTelemetry OSM_TELEMETRY;

static void to_hex(const uint8_t *in, size_t len, char *out)
{
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < len; i++) {
        out[2 * i] = digits[in[i] >> 4];
        out[2 * i + 1] = digits[in[i] & 0x0f];
    }
    out[2 * len] = '\0';
}

static bool from_hex(const char *in, uint8_t *out, size_t len)
{
    if (!in || strlen(in) != 2 * len) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        unsigned int v;
        if (sscanf(in + 2 * i, "%2x", &v) != 1) {
            return false;
        }
        out[i] = (uint8_t) v;
    }
    return true;
}

static void hmac_sha256(const uint8_t *key, size_t key_len, const char *msg, uint8_t out[32])
{
    mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), key, key_len, (const unsigned char *) msg, strlen(msg),
                    out);
}

static int64_t now_us()
{
    return esp_timer_get_time();
}

static int64_t random_delay_us(int min_s, int max_s)
{
    return (int64_t) (min_s + esp_random() % (uint32_t) (max_s - min_s + 1)) * 1000000LL;
}

// must be called with m_mutex held
void OsmTelemetry::deriveKeysLocked(const char *secretHex)
{
    uint8_t secret[32];
    if (!from_hex(secretHex, secret, sizeof(secret))) {
        m_haveKeys = false;
        m_id[0] = m_postKey[0] = m_readKey[0] = m_readKeyHash[0] = '\0';
        return;
    }

    uint8_t mac[32];
    hmac_sha256(secret, sizeof(secret), "id", mac);
    to_hex(mac, 16, m_id);
    hmac_sha256(secret, sizeof(secret), "post", mac);
    to_hex(mac, 32, m_postKey);
    hmac_sha256(secret, sizeof(secret), "read", mac);
    to_hex(mac, 32, m_readKey);

    // the service stores sha256 over the readKey as the app sends it (64 hex characters)
    mbedtls_sha256((const unsigned char *) m_readKey, strlen(m_readKey), mac, 0);
    to_hex(mac, 32, m_readKeyHash);

    memset(secret, 0, sizeof(secret));
    memset(mac, 0, sizeof(mac));
    m_haveKeys = true;
}

void OsmTelemetry::loadSettings()
{
    bool enabled = Config::isTelemetryEnabled();
    uint16_t interval = Config::getTelemetryInterval();
    if (interval < OSM_TELEMETRY_INTERVAL_MIN) interval = OSM_TELEMETRY_INTERVAL_MIN;
    if (interval > OSM_TELEMETRY_INTERVAL_MAX) interval = OSM_TELEMETRY_INTERVAL_MAX;
    char *url = Config::getTelemetryURL();
    char *secret = Config::getTelemetrySecret();

    PThreadGuard lock(m_mutex);

    bool switchedOn = enabled && !m_enabled;
    m_enabled = enabled;
    m_intervalS = interval;
    strlcpy(m_url, (url && url[0]) ? url : OSM_TELEMETRY_DEFAULT_URL, sizeof(m_url));
    deriveKeysLocked(secret);

    int64_t t = now_us();
    if (!m_enabled) {
        m_lastError[0] = '\0';
    } else if (switchedOn && m_taskStarted) {
        // switched on from the app: report soon so the app can confirm it
        m_nextPostUs = t + SWITCH_ON_DELAY_S * 1000000LL;
    } else if (m_nextPostUs > t + (int64_t) m_intervalS * 1000000LL) {
        // shorter interval: don't wait for the old one
        m_nextPostUs = t + (int64_t) m_intervalS * 1000000LL;
    }

    if (secret) {
        memset(secret, 0, strlen(secret));
    }
    free(url);
    free(secret);
}

void OsmTelemetry::ensureSecret()
{
    char *secret = Config::getTelemetrySecret();
    uint8_t probe[32];
    bool valid = from_hex(secret, probe, sizeof(probe));
    if (secret) {
        memset(secret, 0, strlen(secret));
    }
    free(secret);
    memset(probe, 0, sizeof(probe));
    if (valid) {
        return;
    }

    uint8_t raw[32];
    char hex[65];
    esp_fill_random(raw, sizeof(raw));
    to_hex(raw, sizeof(raw), hex);
    Config::setTelemetrySecret(hex);
    memset(raw, 0, sizeof(raw));
    memset(hex, 0, sizeof(hex));
    ESP_LOGI(TAG, "created a new telemetry identity");
}

void OsmTelemetry::setError(const char *msg)
{
    bool changed;
    {
        PThreadGuard lock(m_mutex);
        changed = strncmp(m_lastError, msg, sizeof(m_lastError)) != 0;
        strlcpy(m_lastError, msg, sizeof(m_lastError));
    }
    if (changed) {
        ESP_LOGW(TAG, "report failed: %s", msg);
    }
}

void OsmTelemetry::getInfoJson(JsonObject obj)
{
    PThreadGuard lock(m_mutex);
    obj["enabled"] = m_enabled;
    if (m_haveKeys) {
        obj["id"] = (const char *) m_id;
    } else {
        obj["id"] = nullptr;
    }
    obj["intervalS"] = m_intervalS;
    if (m_lastOkUs) {
        obj["lastOkAgoS"] = (uint32_t) ((now_us() - m_lastOkUs) / 1000000LL);
    } else {
        obj["lastOkAgoS"] = nullptr;
    }
    if (m_lastError[0]) {
        obj["lastError"] = (const char *) m_lastError;
    } else {
        obj["lastError"] = nullptr;
    }
}

void OsmTelemetry::getLocalJson(JsonObject obj)
{
    PThreadGuard lock(m_mutex);
    obj["enabled"] = m_enabled;
    if (m_haveKeys) {
        obj["id"] = (const char *) m_id;
        obj["readKey"] = (const char *) m_readKey;
    } else {
        obj["id"] = nullptr;
        obj["readKey"] = nullptr;
    }
}

bool OsmTelemetry::buildReport(char *buf, size_t len, const char *id, const char *readKeyHash)
{
    Board *board = SYSTEM_MODULE.getBoard();
    History *history = SYSTEM_MODULE.getHistory();
    if (!board || !history) {
        return false;
    }
    bool shutdown = POWER_MANAGEMENT_MODULE.isShutdown();

    PSRAMAllocator allocator;
    JsonDocument doc(&allocator);

    time_t ts = time(nullptr);

    doc["v"] = 1;
    doc["id"] = id;
    doc["readKeyHash"] = readKeyHash;
    doc["ts"] = (ts > 1609459200) ? (uint32_t) ts : 0;
    doc["model"] = board->getDeviceModel();
    doc["board"] = nullptr; // Bitaxe board number, not used by the Nerd family
    doc["asic"] = board->getAsicModel();
    doc["asicCount"] = board->getAsicCount();
    doc["firmware"] = esp_app_get_description()->version;
    doc["uptimeS"] = (uint32_t) ((now_us() - SYSTEM_MODULE.getStartTime()) / 1000000LL);

    // H/s, like the service and the pool statistics
    doc["hashrate"] = shutdown ? 0.0 : (double) SYSTEM_MODULE.getCurrentHashrate() * 1e9;
    doc["hashrate1h"] = shutdown ? 0.0 : history->getCurrentHashrate1h() * 1e9;
    uint16_t cores = board->getAsics() ? board->getAsics()->getSmallCoreCount() : 0;
    doc["expectedHashrate"] = (double) board->getAsicFrequency() * 1e6 * cores * board->getAsicCount();

    doc["tempChip"] = POWER_MANAGEMENT_MODULE.getChipTempMax();
    doc["tempVr"] = POWER_MANAGEMENT_MODULE.getVRTemp();
    doc["powerW"] = POWER_MANAGEMENT_MODULE.getPower();
    doc["fanPercent"] = POWER_MANAGEMENT_MODULE.getFanPerc(0);
    doc["fanRpm"] = POWER_MANAGEMENT_MODULE.getFanRPM(0);
    doc["fan2Rpm"] = (board->getNumFans() > 1) ? POWER_MANAGEMENT_MODULE.getFanRPM(1) : 0;
    doc["frequency"] = board->getAsicFrequency();
    doc["coreVoltage"] = board->getAsicVoltageMillis();

    char *host = nullptr;
    char *user = nullptr;
    if (STRATUM_MANAGER) {
        doc["sharesAccepted"] = STRATUM_MANAGER->getSharesAccepted();
        doc["sharesRejected"] = STRATUM_MANAGER->getSharesRejected();
        doc["bestDiff"] = STRATUM_MANAGER->getBestDiff();
        doc["bestSessionDiff"] = STRATUM_MANAGER->getBestSessionDiff();

        // the pool it is hashing on; in dual-pool mode the first one
        bool fallback = STRATUM_MANAGER->isUsingFallback();
        host = fallback ? Config::getStratumFallbackURL() : Config::getStratumURL();
        user = fallback ? Config::getStratumFallbackUser() : Config::getStratumUser();
        JsonObject pool = doc["pool"].to<JsonObject>();
        pool["host"] = host ? host : "";
        pool["port"] = fallback ? Config::getStratumFallbackPortNumber() : Config::getStratumPortNumber();
        pool["user"] = user ? user : "";
        pool["connected"] = STRATUM_MANAGER->isAnyConnected();
        pool["fallback"] = fallback;
    }

    char ip[20];
    bool isEth = false;
    NETWORK.getPreferredIpAddr(ip, sizeof(ip), &isEth);
    if (isEth) {
        doc["wifiRssi"] = nullptr;
    } else {
        doc["wifiRssi"] = SYSTEM_MODULE.get_wifi_rssi();
    }

    size_t needed = measureJson(doc);
    bool ok = needed < len;
    if (ok) {
        serializeJson(doc, buf, len);
    } else {
        ESP_LOGE(TAG, "report too large (%u bytes)", (unsigned) needed);
    }
    free(host);
    free(user);
    return ok;
}

static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    if (evt->event_id == HTTP_EVENT_ON_HEADER && evt->header_key && evt->header_value &&
        strcasecmp(evt->header_key, "Retry-After") == 0) {
        int *retryAfter = (int *) evt->user_data;
        if (retryAfter) {
            *retryAfter = atoi(evt->header_value);
        }
    }
    return ESP_OK;
}

int OsmTelemetry::post()
{
    char url[OSM_TELEMETRY_URL_MAX];
    char id[33];
    char readKeyHash[65];
    char auth[7 + 64 + 1];
    int interval;
    {
        PThreadGuard lock(m_mutex);
        strlcpy(url, m_url, sizeof(url));
        strlcpy(id, m_id, sizeof(id));
        strlcpy(readKeyHash, m_readKeyHash, sizeof(readKeyHash));
        snprintf(auth, sizeof(auth), "Bearer %s", m_postKey);
        interval = m_intervalS;
    }

    if (!buildReport(m_payload, PAYLOAD_LEN, id, readKeyHash)) {
        setError("report could not be built");
        memset(auth, 0, sizeof(auth));
        return interval;
    }

    int retryAfter = 0;
    char userAgent[48];
    snprintf(userAgent, sizeof(userAgent), "OSM-OS/%s", esp_app_get_description()->version);

    esp_http_client_config_t config = {};
    config.url = url;
    config.method = HTTP_METHOD_POST;
    config.timeout_ms = HTTP_TIMEOUT_MS;
    config.crt_bundle_attach = crt_bundle_attach;
    config.event_handler = http_event_handler;
    config.user_data = &retryAfter;
    config.user_agent = userAgent;
    // never follow a redirect: it would carry the postKey to another address
    config.disable_auto_redirect = true;

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) {
        setError("HTTP client could not be created");
        memset(auth, 0, sizeof(auth));
        return interval;
    }
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_header(client, "Authorization", auth);
    esp_http_client_set_post_field(client, m_payload, strlen(m_payload));

    esp_err_t err = esp_http_client_perform(client);
    int status = (err == ESP_OK) ? esp_http_client_get_status_code(client) : 0;
    esp_http_client_cleanup(client);
    memset(auth, 0, sizeof(auth));

    if (err != ESP_OK) {
        char msg[64];
        snprintf(msg, sizeof(msg), "connection failed (%s)", esp_err_to_name(err));
        setError(msg);
        return interval;
    }

    if (status >= 200 && status < 300) {
        bool recovered;
        {
            PThreadGuard lock(m_mutex);
            recovered = m_lastError[0] != '\0' || m_lastOkUs == 0;
            m_lastOkUs = now_us();
            m_lastError[0] = '\0';
        }
        if (recovered) {
            ESP_LOGI(TAG, "report accepted (HTTP %d), next every %d s", status, interval);
        }
        return interval;
    }

    char msg[64];
    if (status == 401) {
        snprintf(msg, sizeof(msg), "HTTP 401 (key not accepted)");
    } else if (status == 429) {
        snprintf(msg, sizeof(msg), "HTTP 429 (too many reports)");
    } else {
        snprintf(msg, sizeof(msg), "HTTP %d", status);
    }
    setError(msg);

    if (status == 429 && retryAfter > interval) {
        return retryAfter > RETRY_AFTER_MAX_S ? RETRY_AFTER_MAX_S : retryAfter;
    }
    return interval;
}

void OsmTelemetry::taskWrapper(void *pv)
{
    ((OsmTelemetry *) pv)->task();
}

void OsmTelemetry::task()
{
    m_payload = (char *) MALLOC(PAYLOAD_LEN);
    if (!m_payload) {
        ESP_LOGE(TAG, "no memory for the report buffer");
        vTaskDelete(NULL);
        return;
    }

    {
        PThreadGuard lock(m_mutex);
        // after a power cut many miners start at the same moment: spread the first report
        m_nextPostUs = now_us() + random_delay_us(START_DELAY_MIN_S, START_DELAY_MAX_S);
        m_taskStarted = true;
    }

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(1000));

        bool due;
        {
            PThreadGuard lock(m_mutex);
            due = m_enabled && m_haveKeys && now_us() >= m_nextPostUs;
        }
        if (!due) {
            continue;
        }

        int nextS = post();

        PThreadGuard lock(m_mutex);
        // a switch-on or a shorter interval during the post already set an earlier time
        int64_t next = now_us() + (int64_t) nextS * 1000000LL;
        if (m_nextPostUs <= now_us() || m_nextPostUs > next) {
            m_nextPostUs = next;
        }
    }
}

void OsmTelemetry::start()
{
    loadSettings();
    // TLS needs a few KB of stack; the task never writes flash, so a PSRAM stack is fine
    xTaskCreatePSRAM(taskWrapper, "telemetry", 12288, this, 1, NULL);
}
