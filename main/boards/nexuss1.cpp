#include <algorithm>
#include <string.h>

#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "nexuss1.h"
#include "nvs_config.h"
#include "serial.h"
#include "../displays/displayDriver.h"
#include "drivers/EMC2302.h"
#include "drivers/TMP1075.h"
#include "drivers/i2c_master.h"
#include "drivers/rev7/TPS546.h"

static const char *TAG = "nexus_s1";

#define NEXUS_ASIC_RST_PIN GPIO_NUM_1 // 0 = ASICs in reset
#define NEXUS_LDO_EN_PIN GPIO_NUM_21  // 1 = LDOs on


// on-board W5500 on SPI2, interrupt on GPIO2, reset by RC
static const EthPins kNexusEthPins = {.sclk = GPIO_NUM_12, .mosi = GPIO_NUM_11, .miso = GPIO_NUM_13,
                                      .cs = GPIO_NUM_10, .rst = GPIO_NUM_NC, .irq = GPIO_NUM_2};

// TPS546 as configured by the vendor firmware (boot log): dual phase, 650 kHz, 12 V input,
// 0.25 V/V loop scale, output 1.8-2.6 V for the two chips in series, 90/100 A
static Rev7TPS546::TPS546_CONFIG nexusTpsConfig()
{
    Rev7TPS546::TPS546_CONFIG c = Rev7TPS546::TPS546_create_dual_config();
    c.vin_on = 10.5f;
    c.vin_off = 10.0f;
    c.vin_uv_warn_limit = 10.5f;
    c.vin_ov_fault_limit = 14.0f;
    c.scale_loop = 0.25f;
    c.vout_min = NEXUS_PROBE_VOLTAGE; // vendor 1.8 V; lower for the single-chip probe in initAsics()
    c.vout_max = 2.6f;
    c.vout_command = NEXUS_PROBE_VOLTAGE; // vendor 2.35 V; output is off until setVoltage() anyway
    c.iout_oc_warn_limit = 90.0f;
    c.iout_oc_fault_limit = 100.0f;
    c.compensation_config[0] = 0x22;
    c.compensation_config[1] = 0x18;
    c.compensation_config[2] = 0xc2;
    c.compensation_config[3] = 0x1d;
    c.compensation_config[4] = 0x06;
    return c;
}

NexusS1::NexusS1() : NerdQaxePlus()
{
    // Nexus S1-2 = 2 chips, Nexus S1-1 = 1 chip (vendor model NexusS1_2 / NexusS1_1). The model
    // name must differ between both: the update page and the flashers pick the image by it, and
    // this image would put twice the chip voltage on a single-chip board.
    m_deviceModel = "Nexus S1-2";
    m_displayName = "Open Nexus S2";
    m_miningAgent = "Nexus-S1-2";
    m_version = 1010; // board version reported by the vendor firmware
    m_asicModel = "BM1373";
    m_asicCount = 2;
    m_numPhases = 2;
    m_imax = 90;
    m_ifault = 100.0f;

    // voltages per chip (the regulator outputs twice the value): vendor range 1800-2600 mV total
    m_asicJobIntervalMs = 500;
    m_asicFrequencies = {400, 450, 500, 550, 600, 650, 700, 750, 800, 850, 875, 900};
    m_asicVoltages = {900, 925, 950, 975, 1000, 1025, 1050, 1075, 1100, 1125, 1150, 1175, 1200, 1225, 1250, 1275, 1300};
    m_defaultAsicFrequency = m_asicFrequency = 800;
    m_defaultAsicVoltageMillis = m_asicVoltageMillis = 1150;
    m_absMaxAsicFrequency = 900;
    m_absMinAsicVoltageMillis = 900;
    m_absMaxAsicVoltageMillis = 1300;
    m_initVoltageMillis = 1175;

    m_maxPin = 240.0f;
    m_minPin = 60.0f;
    m_maxVin = 13.0f;
    m_minVin = 11.0f;
    m_minCurrentA = 0.0f;
    m_maxCurrentA = 22.0f;

    m_numFans = 2;
    m_fanLabels[0] = "Fan 1";
    m_fanLabels[1] = "Fan 2";
    m_pidSettings[0].targetTemp = 60;
    m_pidSettings[1].targetTemp = 65; // regulator
    m_fanMode[0] = 2;                 // PID

    m_asicMaxDifficulty = 2048;
    m_asicMinDifficulty = 512;
    m_asicMinDifficultyDualPool = 256;

#if defined(NEXUSS1) || defined(NEXUSS1_1)
    m_theme = new ThemeOSM(); // OSM display theme instead of the device name on the generic one
#endif
    m_swarmColorName = "#e700d8";

    m_asics = new BM1373();
    m_hasHashCounter = true;
    m_vrFrequency = m_defaultVrFrequency = m_asics->getDefaultVrFrequency();

    delete m_tps;
    m_tps = new Rev7TPS546::TPS546(2, nexusTpsConfig());
    m_vr_maxTemp = TPS546_THROTTLE_TEMP;

    // The vendor firmware stores the regulator output for both chips (e.g. 2350 mV), this
    // firmware the voltage per chip. Board::loadSettings() would clamp 2350 to the per-chip
    // maximum of 1300 mV = 2.6 V on the regulator, so convert it before the settings are loaded.
    // First start after the vendor firmware (hostname "nexus"): its pool (with the vendor's
    // address), fan, PID and protection values are replaced by the OSM defaults; WiFi, best
    // difficulty and the voltage (converted below) stay.
    // v1.1.3.5/v1.1.3.6-osm called the board "OSM-S1" (hostname OSM-S1, default 1175 mV): rename
    // and move the old default to the current one.
    // v1.1.3.7 to v1.1.3.10-osm used the host name Nexus-S1 for both models: replaced by the new
    // default, a name chosen by the owner stays.
    char *host = Config::getHostname();
    bool vendor = host && !strcmp(host, "nexus");
    bool old_osm_name = host && !strcmp(host, "OSM-S1");
    if (vendor) {
        static const char *const vendor_keys[] = {
            NVS_CONFIG_STRATUM_URL, NVS_CONFIG_STRATUM_PORT, NVS_CONFIG_STRATUM_USER, NVS_CONFIG_STRATUM_PASS,
            NVS_CONFIG_STRATUM_ENONCE_SUB, NVS_CONFIG_STRATUM_TLS, NVS_CONFIG_STRATUM_FALLBACK_URL,
            NVS_CONFIG_STRATUM_FALLBACK_PORT, NVS_CONFIG_STRATUM_FALLBACK_USER, NVS_CONFIG_STRATUM_FALLBACK_PASS,
            NVS_CONFIG_STRATUM_FALLBACK_ENONCE_SUB, NVS_CONFIG_STRATUM_FALLBACK_TLS, NVS_CONFIG_STRATUM_DIFFICULTY,
            NVS_CONFIG_AUTO_FAN_SPEED, NVS_CONFIG_FAN_SPEED, NVS_CONFIG_OVERHEAT_TEMP, NVS_CONFIG_PID_TARGET_TEMP,
            NVS_CONFIG_PID_P, NVS_CONFIG_PID_I, NVS_CONFIG_PID_D, NVS_CONFIG_FAN1_SPEED, NVS_CONFIG_FAN1_MODE,
            NVS_CONFIG_FAN1_PID_TEMP, NVS_CONFIG_FAN1_PID_P, NVS_CONFIG_FAN1_PID_I, NVS_CONFIG_FAN1_PID_D,
            NVS_CONFIG_FAN1_OVERHEAT, NVS_CONFIG_FAN_PID_USE_MAX,
        };
        for (const char *key : vendor_keys) {
            Config::cfgRemove(key);
        }
        ESP_LOGW(TAG, "settings of the vendor firmware found: pool, fan and protection values reset to the OSM defaults");
    }
    bool old_default = host && (!strcmp(host, "Nexus-S1") || !strcmp(host, CONFIG_LWIP_LOCAL_HOSTNAME));
    if (vendor || old_osm_name || old_default) {
        Config::setHostname(NEXUS_HOSTNAME);
    }
    free(host);

    uint16_t stored = Config::getAsicVoltage(0);
    if ((vendor && stored == 2350) || (old_osm_name && stored == 1175)) {
        // unchanged vendor default (2 x 1175 mV) or our old default: use the measured default
        ESP_LOGW(TAG, "stored voltage %u mV is an old default, using %u mV per chip", stored, m_defaultAsicVoltageMillis);
        Config::setAsicVoltage(m_defaultAsicVoltageMillis);
    } else if (stored > 1600) {
        uint16_t per_chip = std::clamp<uint16_t>(stored / 2, m_absMinAsicVoltageMillis, m_absMaxAsicVoltageMillis);
        ESP_LOGW(TAG, "stored voltage %u mV is for both chips, using %u mV per chip", stored, per_chip);
        Config::setAsicVoltage(per_chip);
    }
    // the setters above only change the settings in RAM: write them now, otherwise the takeover
    // would run again on every start until something else saves the settings
    Config::flush();
}

const EthPins *NexusS1::getEthPins()
{
    return &kNexusEthPins;
}

bool NexusS1::initBoard()
{
    Board::initBoard();

    SERIAL_init();

    if (i2c_master_init() != ESP_OK) {
        ESP_LOGE(TAG, "I2C initializing failed");
        return false;
    }

    m_numTempSensors = detectNumTempSensors();
    ESP_LOGI(TAG, "found %d ASIC temp measuring sensors", m_numTempSensors);

    EMC2302_init(m_fanInvertPolarity);
    setFanSpeed(m_fanPerc);

    // power stays off until initAsics(): LDOs off, ASICs in reset
    gpio_reset_pin(NEXUS_LDO_EN_PIN);
    gpio_set_direction(NEXUS_LDO_EN_PIN, GPIO_MODE_OUTPUT);
    gpio_set_level(NEXUS_LDO_EN_PIN, 0);

    gpio_reset_pin(NEXUS_ASIC_RST_PIN);
    gpio_set_direction(NEXUS_ASIC_RST_PIN, GPIO_MODE_OUTPUT);
    gpio_set_level(NEXUS_ASIC_RST_PIN, 0);

    return true;
}

// same sequence as the vendor firmware and the NerdQAxe++ rev7
bool NexusS1::initAsics()
{
    setVoltage(0.0f);
    LDO_disable();
    setAsicReset(false);
    vTaskDelay(pdMS_TO_TICKS(250));

    LDO_enable();
    vTaskDelay(pdMS_TO_TICKS(100));

    if (!m_tps->init(m_numPhases, m_imax, m_ifault)) {
        ESP_LOGE(TAG, "error initializing buck regulator");
        return false;
    }

    if (!checkBoardVariant()) {
        return false;
    }

    const float init_voltage = static_cast<float>(std::max(m_initVoltageMillis, m_asicVoltageMillis)) / 1000.0f;
    if (!setVoltage(init_voltage)) {
        ESP_LOGE(TAG, "failed to set init voltage");
        return false;
    }
    vTaskDelay(pdMS_TO_TICKS(500));
    m_isBuckInitialized = true;

    setAsicReset(true);
    vTaskDelay(pdMS_TO_TICKS(250));

    SERIAL_clear_buffer();
    m_chipsDetected = m_asics->init(m_asicFrequency, m_asicCount, m_asicMaxDifficulty, m_vrFrequency);
    if (!m_chipsDetected) {
        ESP_LOGE(TAG, "error initializing asics!");
        return false;
    }

    int maxBaud = m_asics->setMaxBaud();
    vTaskDelay(pdMS_TO_TICKS(500));
    SERIAL_set_baud(maxBaud);
    SERIAL_clear_buffer();
    vTaskDelay(pdMS_TO_TICKS(500));

    if (!setVoltage(static_cast<float>(m_asicVoltageMillis) / 1000.0f)) {
        ESP_LOGE(TAG, "failed to set final voltage");
        return false;
    }

    m_isInitialized = true;
    return true;
}

// Power the chain with NEXUS_PROBE_VOLTAGE on the regulator and count the chips that answer.
// The regulator output is per chip times the number of voltage domains (= chips on the Nexus).
int NexusS1::chipsAnsweringAtProbeVoltage()
{
    if (!m_tps->set_vout(NEXUS_PROBE_VOLTAGE / static_cast<float>(m_asicCount))) {
        ESP_LOGE(TAG, "failed to set probe voltage");
        return -1;
    }
    vTaskDelay(pdMS_TO_TICKS(500));
    setAsicReset(true);
    vTaskDelay(pdMS_TO_TICKS(250));
    SERIAL_clear_buffer();
    int answered = m_asics->probeChipCount(m_asicCount);
    setAsicReset(false);
    m_tps->disable_vout();
    vTaskDelay(pdMS_TO_TICKS(250));
    return answered;
}

// The Nexus S1-1 (one BM1373) looks like the S1-2 and takes the same flash layout. This image puts
// the voltage of two chips in series on the regulator (2 x 1150 mV); on an S1-1 that would destroy
// the chip. So before that, power the chain with the voltage of a single chip and count the chips
// that answer: one on an S1-1, two on an S1-2 (they answer with half the voltage each). If none
// answers, the board is unknown and the voltage stays off as well.
bool NexusS1::checkBoardVariant()
{
    int answered = chipsAnsweringAtProbeVoltage();
    if (answered == 0) {
        ESP_LOGW(TAG, "no chip answered at %.2f V, trying again", NEXUS_PROBE_VOLTAGE);
        answered = chipsAnsweringAtProbeVoltage();
    }
    if (answered < 0) {
        return false;
    }
    if (answered < 2) {
        m_wrongBoard = true;
        LDO_disable();
        if (answered == 1) {
            ESP_LOGE(TAG, "1 chip answered at %.2f V: this is a single-chip board (Nexus S1-1), not a Nexus S1-2. "
                          "Power stays off, flash the Nexus S1-1 image.", NEXUS_PROBE_VOLTAGE);
        } else {
            ESP_LOGE(TAG, "no chip answered at %.2f V: board not recognized, power stays off", NEXUS_PROBE_VOLTAGE);
        }
        return false;
    }
    ESP_LOGI(TAG, "%d chips answered at %.2f V: two chips in series (Nexus S1-2)", answered, NEXUS_PROBE_VOLTAGE);
    return true;
}

bool NexusS1::setVoltage(float core_voltage)
{
    if (!validateVoltage(core_voltage)) {
        return false;
    }
    if (m_wrongBoard && core_voltage != 0.0f) {
        ESP_LOGE(TAG, "board check failed (wrong image for this Nexus), voltage stays off");
        return false;
    }
    if (core_voltage == 0.0f) {
        ESP_LOGW(TAG, "Disable ASIC voltage");
        return m_tps->disable_vout();
    }
    ESP_LOGI(TAG, "Set ASIC voltage = %.3fV per chip", core_voltage);
    return m_tps->set_vout(core_voltage);
}

void NexusS1::requestChipTemps()
{
    // the ASIC temperature comes from the TMP1075 next to the chips
}

float NexusS1::getVRTemp()
{
    float t = TMP1075_read_temperature(1);
    return t ? t : m_tps->get_temperature();
}

void NexusS1::LDO_enable()
{
    ESP_LOGI(TAG, "Enabled LDOs");
    gpio_set_level(NEXUS_LDO_EN_PIN, 1);
}

void NexusS1::LDO_disable()
{
    ESP_LOGI(TAG, "Disable LDOs");
    gpio_set_level(NEXUS_LDO_EN_PIN, 0);
}

// the TPS546 is switched by PMBus OPERATION (ON_OFF_CONFIG 0x18), there is no enable GPIO
void NexusS1::VREG_enable() {}
void NexusS1::VREG_disable() {}

void NexusS1::setAsicReset(bool state)
{
    gpio_set_level(NEXUS_ASIC_RST_PIN, state ? 1 : 0);
}
