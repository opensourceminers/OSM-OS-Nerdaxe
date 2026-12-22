#include "esp_log.h"

#include "nexuss1.h"
#include "drivers/TMP1075.h"
#include "drivers/rev7/TPS546.h"

static const char *TAG = "nexus_s1_1";

// TPS546 as configured by the vendor firmware (boot log 11.12.2026): dual phase like the S1-2,
// 650 kHz, 12 V input, 0.25 V/V loop scale, output 0.9-1.3 V for the single chip, 80/90 A
static Rev7TPS546::TPS546_CONFIG nexus1TpsConfig()
{
    Rev7TPS546::TPS546_CONFIG c = Rev7TPS546::TPS546_create_dual_config();
    c.vin_on = 10.5f;
    c.vin_off = 10.0f;
    c.vin_uv_warn_limit = 10.5f;
    c.vin_ov_fault_limit = 14.0f;
    c.scale_loop = 0.25f;
    c.vout_min = 0.9f;
    c.vout_max = 1.3f;
    c.vout_command = 1.2f;
    c.iout_oc_warn_limit = 80.0f;
    c.iout_oc_fault_limit = 90.0f;
    c.compensation_config[0] = 0x22;
    c.compensation_config[1] = 0x18;
    c.compensation_config[2] = 0xc2;
    c.compensation_config[3] = 0x1d;
    c.compensation_config[4] = 0x06;
    return c;
}

NexusS1_1::NexusS1_1() : NexusS1()
{
    // the NexusS1 constructor has already taken over the settings of the vendor firmware; the
    // S1-1 vendor firmware stores the chip voltage itself (1225 mV), nothing to convert
    m_deviceModel = "Nexus S1-1";
    m_displayName = "Open Nexus S1";
    m_miningAgent = "Nexus-S1-1";
    m_asicCount = 1;
    m_imax = 80;
    m_ifault = 90.0f;

    // vendor defaults 875 MHz / 1225 mV (5.6 TH/s); own measurement pending
    m_defaultAsicFrequency = m_asicFrequency = 875;
    m_defaultAsicVoltageMillis = m_asicVoltageMillis = 1225;
    m_initVoltageMillis = 1225;

    m_maxPin = 120.0f;
    m_minPin = 30.0f;
    m_maxCurrentA = 11.0f;

    delete m_tps;
    m_tps = new Rev7TPS546::TPS546(1, nexus1TpsConfig());

    ESP_LOGI(TAG, "Nexus S1-1: 1x BM1373");
}

float NexusS1_1::getVRTemp()
{
    float t = TMP1075_read_temperature(0);
    return t ? t : m_tps->get_temperature();
}

// The same check as the S1-2 image. This image never puts more than a single chip's voltage on the
// regulator, so it only refuses a board where two chips answer (Nexus S1-2: they would run with
// half the voltage each). No answer stays harmless, the normal init below decides.
bool NexusS1_1::checkBoardVariant()
{
    int answered = chipsAnsweringAtProbeVoltage();
    if (answered >= 2) {
        m_wrongBoard = true;
        LDO_disable();
        ESP_LOGE(TAG, "%d chips answered at %.2f V: this is a Nexus S1-2 (two chips), flash the Nexus S1-2 image. "
                      "Power stays off.", answered, NEXUS_PROBE_VOLTAGE);
        return false;
    }
    if (answered == 1) {
        ESP_LOGI(TAG, "1 chip answered at %.2f V: single chip (Nexus S1-1)", NEXUS_PROBE_VOLTAGE);
    } else if (answered == 0) {
        ESP_LOGW(TAG, "no chip answered at %.2f V", NEXUS_PROBE_VOLTAGE);
    }
    return true;
}
