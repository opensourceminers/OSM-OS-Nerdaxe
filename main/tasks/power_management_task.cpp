#include <algorithm>
#include <math.h>

#include "esp_attr.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "mining.h"
#include "periodic.hpp"

#include "boards/board.h"
#include "fan_controller.h"
#include "global_state.h"
#include "influx_task.h"
#include "nvs_config.h"
#include "serial.h"

#define POLL_RATE 2000

// OSM regulator shutdown watch: samples are POLL_RATE apart
#define VR_OFF_SAMPLES 2                           // 4 s of collapsed Vcore = regulator latched off
#define VR_OFF_VOLTS 0.1f
#define VR_TRIPS_BEFORE_STEP 3                     // the 3rd shutdown within the window steps down
#define VR_TRIP_WINDOW_US sec_to_us(3600)
#define VR_TRIP_MAGIC 0x4F534D54u                  // "OSMT"

// OSM temperature guard
#define TEMP_GUARD_SAMPLES 5                       // 10 s above the limit before stepping down
#define TEMP_GUARD_HOLDOFF_US sec_to_us(120)       // the chip needs a minute or two to cool down

// OSM auto-optimizer
#define AO_SETTLE_US sec_to_us(3 * 60)             // ignore the first minutes after a change
#define AO_STABLE_US sec_to_us(20 * 60)            // time at a setting before trying the next step
#define AO_PROBE_US sec_to_us(13 * 60)             // settle + 10 min measuring on a new step
#define AO_MIN_FILL 0.8f                           // share of samples that need a hashrate reading
#define AO_UP_CURRENT_MARGIN_A 1.5f                // headroom to the current guard to try a step up
#define AO_UP_TEMP_MARGIN_C 3.0f                   // headroom to the temperature guard to try a step up
#define AO_UP_VR_MAX_C 85.0f
#define AO_KEEP_CURRENT_MARGIN_A 0.5f              // a new step must stay this far below the guards
#define AO_KEEP_TEMP_MARGIN_C 1.0f
#define AO_BLOCK_FAILED_H 6                        // probe without gain or too close to a limit: 6 h,
#define AO_BLOCK_FAILED_MAX_SHIFT 3                // doubled after each further failure (12, 24, 48 h)
#define AO_BLOCK_GUARD_US sec_to_us(2 * 3600)      // a guard stepped down from it
#define AO_BLOCK_TRIP_US sec_to_us(24 * 3600)      // the regulator latched off on it

static const char *TAG = "power_management";

// OSM: regulator shutdowns are counted across the restart that clears them. RTC
// memory keeps its content over software resets (esp_restart, panic, watchdog),
// not over power loss. elapsedBaseUs + esp_timer_get_time() = runtime since the
// first shutdown of the window; the shutdown handler carries it over a restart.
struct VrTripLog {
    uint32_t magic;
    uint32_t count;
    int64_t elapsedBaseUs;
};
static RTC_NOINIT_ATTR VrTripLog s_vrTrips;

static void vrTripsCarryUptime()
{
    if (s_vrTrips.magic == VR_TRIP_MAGIC && s_vrTrips.count) {
        s_vrTrips.elapsedBaseUs += esp_timer_get_time();
    }
}

static void vrTripsInit()
{
    esp_reset_reason_t reason = esp_reset_reason();
    if (s_vrTrips.magic != VR_TRIP_MAGIC || reason == ESP_RST_POWERON || reason == ESP_RST_BROWNOUT ||
        reason == ESP_RST_UNKNOWN || reason == ESP_RST_EXT) {
        s_vrTrips = {VR_TRIP_MAGIC, 0, 0};
    }
    if (s_vrTrips.count) {
        ESP_LOGW(TAG, "regulator shut down %lu time(s) in the last %lld min", (unsigned long) s_vrTrips.count,
                 (long long) (s_vrTrips.elapsedBaseUs / 60000000LL));
    }
    esp_register_shutdown_handler(vrTripsCarryUptime);
}

// #define MEASURE_LOOP_TIME

PowerManagementTask::PowerManagementTask()
{
    m_mutex = xSemaphoreCreateRecursiveMutex();
}

void PowerManagementTask::taskWrapper(void *pvParameters)
{
    PowerManagementTask *powerManagementTask = (PowerManagementTask *) pvParameters;
    powerManagementTask->task();
}

void PowerManagementTask::restart()
{
    ESP_LOGW(TAG, "Shutdown requested ...");
    // stops the main task
    lock();

    ESP_LOGW(TAG, "HW lock acquired!");
    // shutdown asics and LDOs before reset
    shutdown();

    ESP_LOGW(TAG, "restart");
    esp_restart();

    // unreachable
    unlock();
}

void PowerManagementTask::shutdown()
{
    lock();
    if (m_board) {
        m_shutdown = true;
        m_board->shutdown();
    }
    unlock();
}

uint16_t PowerManagementTask::getFanRPM(int channel)
{
    return m_fanController.getRPM(channel);
}

void PowerManagementTask::checkCoreVoltageChanged()
{
    static uint16_t last_core_voltage = 0;

    uint16_t core_voltage = m_board->getAsicVoltageMillis();

    if (core_voltage != last_core_voltage) {
        ESP_LOGI(TAG, "setting new vcore voltage to %umV", core_voltage);
        m_board->setVoltage((float) core_voltage / 1000.0);
        last_core_voltage = core_voltage;
    }
}

void PowerManagementTask::checkAsicFrequencyChanged()
{
    static uint16_t last_asic_frequency = 0;

    uint16_t asic_frequency = m_board->getAsicFrequency();

    if (asic_frequency != last_asic_frequency) {
        ESP_LOGI(TAG, "setting new asic frequency to %uMHz", asic_frequency);
        if (!m_board->setAsicFrequency((float) asic_frequency)) {
            ESP_LOGE(TAG, "pll setting not found for %uMHz", asic_frequency);
        }
        last_asic_frequency = asic_frequency;
    }
}

void PowerManagementTask::checkVrFrequencyChanged()
{
    static uint32_t lastVrFrequency = 0;

    uint32_t vrFrequency = m_board->getVrFrequency();
    if (vrFrequency != lastVrFrequency) {
        m_board->setVrFrequency(vrFrequency);
        ESP_LOGI(TAG, "setting version rolling frequency to %luHz", vrFrequency);
        lastVrFrequency = vrFrequency;
    }
}

// Saves the next lower entry of the board's frequency list as the ASIC frequency,
// and the board's voltage for it if that is lower than the current one (a too high
// voltage would keep the current up and cost further steps). applyAsicSettings()
// applies both on the next loop. False if there is no lower frequency.
bool PowerManagementTask::lowerAsicFrequency()
{
    int current = m_board->getAsicFrequency();

    // with the auto-optimizer on, step along its measured frequency/voltage pairs
    const auto &steps = m_board->getAutoOptimizeSteps();
    if (!steps.empty() && Config::isAutoOptimizeEnabled()) {
        for (int i = (int) steps.size() - 1; i >= 0; i--) {
            if (steps[i].mhz < current) {
                Config::setAsicFrequency(steps[i].mhz);
                Config::setAsicVoltage(steps[i].mv);
                m_board->loadSettings();
                return true;
            }
        }
        // below the lowest step: continue with the board's frequency list
    }

    int lower = 0;
    for (uint32_t f : m_board->getFrequencyOptions()) {
        if ((int) f < current && (int) f > lower) {
            lower = (int) f;
        }
    }
    if (!lower) {
        return false;
    }
    Config::setAsicFrequency(lower);
    int voltage = m_board->getCurrentGuardVoltageMillis(lower);
    if (voltage > 0 && voltage < m_board->getAsicVoltageMillis()) {
        Config::setAsicVoltage(voltage);
    }
    m_board->loadSettings();
    return true;
}

// OSM: Some regulators (TPS546 on the Gaia) latch off at their over-current limit
// without reporting a fault: Vcore drops to 0 V and the miner idles at a few watts
// until a restart. A restart clears the latch, so restart with the same settings.
// Only when the regulator shuts down VR_TRIPS_BEFORE_STEP times within an hour, the
// board cannot run this frequency: save one step lower and restart.
// (Until v1.1.3.9-osm a current guard also stepped down 2 A before the limit; that
// cost Copper Pros the 440 MHz they run fine at, so it was removed.)
void PowerManagementTask::checkCurrentGuard(float vout, float iout)
{
    (void) iout;
    if (m_board->getCurrentGuardA() <= 0.0f || m_shutdown || !m_board->isInitialized() ||
        SYSTEM_MODULE.getBoardError() != Board::Error::NONE) {
        m_vrOffSamples = 0;
        return;
    }

    float vset = (float) m_board->getAsicVoltageMillis() / 1000.0f;
    if (!(vset > 0.5f && vout < VR_OFF_VOLTS)) {
        m_vrOffSamples = 0;
        return;
    }
    if (++m_vrOffSamples < VR_OFF_SAMPLES) {
        return;
    }

    int frequency = m_board->getAsicFrequency();
    int voltage = m_board->getAsicVoltageMillis();
    SYSTEM_MODULE.setBoardError(Board::Error::IOUT_OC_FAULT, (uint32_t) frequency);

    // the auto-optimizer probes its steps: step down at once, it must not retry this one
    bool optimizer = Config::isAutoOptimizeEnabled() && !m_board->getAutoOptimizeSteps().empty();

    int64_t now = (int64_t) esp_timer_get_time();
    if (s_vrTrips.magic == VR_TRIP_MAGIC && s_vrTrips.count && s_vrTrips.elapsedBaseUs + now <= (int64_t) VR_TRIP_WINDOW_US) {
        s_vrTrips.count++;
    } else {
        s_vrTrips = {VR_TRIP_MAGIC, 1, -now};
    }

    if (!optimizer && s_vrTrips.count < VR_TRIPS_BEFORE_STEP) {
        ESP_LOGE(TAG, "regulator shut down at %d MHz / %d mV (vout %.2f V), shutdown %lu of %d within an hour: "
                      "restarting with the same settings", frequency, voltage, vout, (unsigned long) s_vrTrips.count,
                 VR_TRIPS_BEFORE_STEP);
        restart();
        return;
    }

    bool lowered = lowerAsicFrequency();
    if (!lowered) {
        // stays off with "CURRENT PROTECTION" on the display, as before
        ESP_LOGE(TAG, "regulator shut down at %d MHz (vout %.2f V), already at the lowest frequency", frequency, vout);
        return;
    }
    ESP_LOGE(TAG, "regulator shut down at %d MHz / %d mV (vout %.2f V) %lu times within an hour: "
                  "%d MHz / %d mV saved, restarting", frequency, voltage, vout, (unsigned long) s_vrTrips.count,
             m_board->getAsicFrequency(), m_board->getAsicVoltageMillis());
    s_vrTrips.count = 0;
    if (optimizer) {
        Config::setAutoOptimizeTripMhz((uint16_t) frequency);
    }
    // the flush task writes the new frequency after ~100 ms
    Config::flush();
    vTaskDelay(pdMS_TO_TICKS(1000));
    restart();
}

// OSM: chip temperature at which the temperature guard steps down; 0 = no guard.
float PowerManagementTask::tempGuardLimitC()
{
    float margin = m_board->getTempGuardMarginC();
    uint16_t overheat = m_fanController.getOverheatTemp(0);
    if (margin <= 0.0f || overheat == 0) {
        return 0.0f;
    }
    return (float) overheat - margin;
}

// OSM: Above the overheat temperature the firmware switches the chip off, and it
// stays off until a restart. Boards that run close to it (the Gaia with its stock
// cooler: fan at 100 %, chip 63-67 C) step the frequency down shortly before
// instead, like the current guard does for the regulator limit.
void PowerManagementTask::checkTempGuard()
{
    float limit = tempGuardLimitC();
    if (limit <= 0.0f || m_shutdown || !m_board->isInitialized() ||
        SYSTEM_MODULE.getBoardError() != Board::Error::NONE || m_chipTempMax <= limit) {
        m_tempGuardSamples = 0;
        return;
    }
    if (++m_tempGuardSamples < TEMP_GUARD_SAMPLES) {
        return;
    }
    uint64_t now = esp_timer_get_time();
    if (m_lastTempStepUs && now - m_lastTempStepUs < TEMP_GUARD_HOLDOFF_US) {
        return;
    }
    m_lastTempStepUs = now;
    m_tempGuardSamples = 0;

    int frequency = m_board->getAsicFrequency();
    int voltage = m_board->getAsicVoltageMillis();
    if (lowerAsicFrequency()) {
        Config::flush();
        ESP_LOGW(TAG, "temp guard: chip %.1f C above %.1f C, %d MHz / %d mV -> %d MHz / %d mV (saved)", m_chipTempMax,
                 limit, frequency, voltage, m_board->getAsicFrequency(), m_board->getAsicVoltageMillis());
    } else {
        ESP_LOGW(TAG, "temp guard: chip %.1f C above %.1f C, already at the lowest frequency %d MHz", m_chipTempMax, limit,
                 frequency);
    }
}

// Highest auto-optimizer step at or below the frequency, -1 if below all steps.
int PowerManagementTask::autoOptimizeStepIndex(int mhz)
{
    const auto &steps = m_board->getAutoOptimizeSteps();
    int idx = -1;
    for (int i = 0; i < (int) steps.size() && i < AO_MAX_STEPS; i++) {
        if (steps[i].mhz <= mhz) {
            idx = i;
        }
    }
    return idx;
}

void PowerManagementTask::autoOptimizeSet(uint16_t mhz, uint16_t mv)
{
    Config::setAsicFrequency(mhz);
    Config::setAsicVoltage(mv);
    m_board->loadSettings();
    Config::flush();
    m_ao.lastMhz = mhz;
    m_ao.lastMv = mv;
}

void PowerManagementTask::autoOptimizeRestartWindow(uint64_t now, bool settle)
{
    m_ao.phaseStartUs = now;
    m_ao.settleUntilUs = settle ? now + AO_SETTLE_US : now;
    m_ao.samples = 0;
    m_ao.hashSamples = 0;
    m_ao.hashSum = 0;
    m_ao.ioutMax = 0;
    m_ao.tempMax = 0;
    m_ao.vrMax = 0;
}

void PowerManagementTask::autoOptimizeBlock(int idx, uint64_t now, uint64_t forUs)
{
    if (idx >= 0 && idx < AO_MAX_STEPS) {
        m_ao.blockedUntilUs[idx] = std::max(m_ao.blockedUntilUs[idx], now + forUs);
    }
}

// A failed probe leaves the step alone for 6 h, and twice as long after each
// further failure, so a board that cannot hold it stops trying every few hours.
// Returns the hours.
int PowerManagementTask::autoOptimizeFail(int idx, uint64_t now)
{
    if (idx < 0 || idx >= AO_MAX_STEPS) {
        return 0;
    }
    int hours = AO_BLOCK_FAILED_H << std::min<int>(m_ao.fails[idx], AO_BLOCK_FAILED_MAX_SHIFT);
    if (m_ao.fails[idx] < 255) {
        m_ao.fails[idx]++;
    }
    autoOptimizeBlock(idx, now, sec_to_us(3600ULL * hours));
    return hours;
}

// OSM auto-optimizer (off by default, setting "autoopt"). Boards with measured
// frequency/voltage steps (getAutoOptimizeSteps()) try the next step up when the
// current, chip and regulator temperatures had headroom for 20 minutes, keep it
// only if the chip hashrate really rose and the limits kept their distance, and
// otherwise go back and leave that step alone for a few hours. Stepping down is
// left to the current and temperature guards, which follow the same steps while
// the optimizer is on.
void PowerManagementTask::autoOptimize()
{
    const auto &steps = m_board->getAutoOptimizeSteps();
    uint64_t now = esp_timer_get_time();

    if (steps.empty() || !m_board->hasHashrateCounter() || !Config::isAutoOptimizeEnabled()) {
        if (m_ao.active) {
            ESP_LOGI(TAG, "auto-optimize: off, staying at %d MHz / %d mV", m_board->getAsicFrequency(),
                     m_board->getAsicVoltageMillis());
        }
        m_ao.active = false;
        snprintf(m_aoStatus, sizeof(m_aoStatus), "%s", steps.empty() ? "unsupported" : "off");
        return;
    }
    if (m_shutdown || !m_board->isInitialized() || SYSTEM_MODULE.getBoardError() != Board::Error::NONE) {
        snprintf(m_aoStatus, sizeof(m_aoStatus), "paused");
        if (m_ao.active) {
            autoOptimizeRestartWindow(now, true);
        }
        return;
    }

    uint16_t mhz = (uint16_t) m_board->getAsicFrequency();
    uint16_t mv = (uint16_t) m_board->getAsicVoltageMillis();
    int nsteps = std::min((int) steps.size(), AO_MAX_STEPS);

    // just switched on or booted
    if (!m_ao.active) {
        m_ao = AutoOptimizeState();
        m_ao.active = true;
        m_ao.lastMhz = mhz;
        m_ao.lastMv = mv;
        uint16_t tripped = Config::getAutoOptimizeTripMhz();
        if (tripped) {
            for (int i = 0; i < nsteps; i++) {
                if (steps[i].mhz == tripped) {
                    autoOptimizeBlock(i, now, AO_BLOCK_TRIP_US);
                }
            }
            Config::setAutoOptimizeTripMhz(0);
            ESP_LOGW(TAG, "auto-optimize: regulator latched off at %u MHz before the restart, not trying it for 24 h",
                     tripped);
        }
        ESP_LOGI(TAG, "auto-optimize: on at %u MHz / %u mV", mhz, mv);
        autoOptimizeRestartWindow(now, true);
        return;
    }

    // changed by a guard or by hand
    if (mhz != m_ao.lastMhz || mv != m_ao.lastMv) {
        if (mhz < m_ao.lastMhz) {
            int left = autoOptimizeStepIndex(m_ao.lastMhz);
            int hours = 2;
            if (m_ao.probing) {
                hours = autoOptimizeFail(left, now);
            } else {
                autoOptimizeBlock(left, now, AO_BLOCK_GUARD_US);
            }
            ESP_LOGW(TAG, "auto-optimize: stepped down from %u MHz by a guard, not trying it for %d h", m_ao.lastMhz,
                     hours);
        } else {
            ESP_LOGI(TAG, "auto-optimize: setting changed to %u MHz / %u mV", mhz, mv);
        }
        m_ao.probing = false;
        m_ao.lastMhz = mhz;
        m_ao.lastMv = mv;
        autoOptimizeRestartWindow(now, true);
        return;
    }

    // collect
    if (now >= m_ao.settleUntilUs) {
        m_ao.samples++;
        float ghs = HASHRATE_MONITOR.getHashrate();
        if (ghs > 0.0f) {
            m_ao.hashSamples++;
            m_ao.hashSum += ghs;
        }
        m_ao.ioutMax = std::max(m_ao.ioutMax, m_lastIout);
        m_ao.tempMax = std::max(m_ao.tempMax, m_chipTempMax);
        m_ao.vrMax = std::max(m_ao.vrMax, m_vrTemp);
    }

    float guardA = m_board->getCurrentGuardA();
    float guardC = tempGuardLimitC();
    if (guardC <= 0.0f) {
        guardC = (float) m_fanController.getOverheatTemp(0) - 2.0f;
    }
    bool filled = m_ao.samples > 0 && (float) m_ao.hashSamples >= AO_MIN_FILL * (float) m_ao.samples;
    uint32_t minutes = (uint32_t) ((now - m_ao.phaseStartUs) / sec_to_us(60));

    if (m_ao.probing) {
        snprintf(m_aoStatus, sizeof(m_aoStatus), "trying %u/%u (%lu of %d min)", mhz, mv, (unsigned long) minutes,
                 (int) (AO_PROBE_US / sec_to_us(60)));
        if (now - m_ao.phaseStartUs < AO_PROBE_US) {
            return;
        }
        if (!filled) {
            // no reliable hashrate (pool outage?): measure again
            autoOptimizeRestartWindow(now, false);
            return;
        }
        float mean = (float) (m_ao.hashSum / m_ao.hashSamples);
        float gain = (float) mhz / (float) m_ao.prevMhz - 1.0f;
        float need = m_ao.baseline * (1.0f + 0.5f * gain);
        bool currentOk = guardA <= 0.0f || m_ao.ioutMax <= guardA - AO_KEEP_CURRENT_MARGIN_A;
        bool tempOk = m_ao.tempMax <= guardC - AO_KEEP_TEMP_MARGIN_C;
        if (mean >= need && currentOk && tempOk) {
            if (m_ao.probeIdx >= 0 && m_ao.probeIdx < AO_MAX_STEPS) {
                m_ao.fails[m_ao.probeIdx] = 0;
            }
            ESP_LOGI(TAG,
                     "auto-optimize: keeping %u MHz / %u mV: %.0f GH/s (before %.0f), iout max %.2f A, chip max %.1f C",
                     mhz, mv, mean, m_ao.baseline, m_ao.ioutMax, m_ao.tempMax);
        } else {
            int hours = autoOptimizeFail(m_ao.probeIdx, now);
            ESP_LOGW(TAG,
                     "auto-optimize: back to %u MHz / %u mV: %.0f GH/s (needed %.0f), iout max %.2f A, chip max %.1f C"
                     " - not trying %u MHz for %d h",
                     m_ao.prevMhz, m_ao.prevMv, mean, need, m_ao.ioutMax, m_ao.tempMax, mhz, hours);
            autoOptimizeSet(m_ao.prevMhz, m_ao.prevMv);
        }
        m_ao.probing = false;
        autoOptimizeRestartWindow(now, true);
        return;
    }

    int idx = autoOptimizeStepIndex(mhz);
    int next = idx + 1;
    if (next >= nsteps) {
        snprintf(m_aoStatus, sizeof(m_aoStatus), "%u/%u: highest step", mhz, mv);
        if (now - m_ao.phaseStartUs >= AO_STABLE_US) {
            autoOptimizeRestartWindow(now, false);
        }
        return;
    }
    snprintf(m_aoStatus, sizeof(m_aoStatus), "%u/%u: watching (%lu of %d min)", mhz, mv, (unsigned long) minutes,
             (int) (AO_STABLE_US / sec_to_us(60)));
    if (now - m_ao.phaseStartUs < AO_STABLE_US) {
        return;
    }

    bool room = filled && (guardA <= 0.0f || m_ao.ioutMax <= guardA - AO_UP_CURRENT_MARGIN_A) &&
                m_ao.tempMax <= guardC - AO_UP_TEMP_MARGIN_C && m_ao.vrMax <= AO_UP_VR_MAX_C;
    if (now < m_ao.blockedUntilUs[next] || !room) {
        ESP_LOGI(TAG, "auto-optimize: staying at %u MHz / %u mV (%s; iout max %.2f A, chip max %.1f C, vr max %.1f C)", mhz,
                 mv, now < m_ao.blockedUntilUs[next] ? "next step on hold" : (filled ? "no headroom" : "no hashrate"),
                 m_ao.ioutMax, m_ao.tempMax, m_ao.vrMax);
        autoOptimizeRestartWindow(now, false);
        return;
    }

    m_ao.baseline = (float) (m_ao.hashSum / m_ao.hashSamples);
    m_ao.prevMhz = mhz;
    m_ao.prevMv = mv;
    m_ao.probeIdx = next;
    m_ao.probing = true;
    ESP_LOGI(TAG, "auto-optimize: trying %u MHz / %u mV (now %.0f GH/s, iout max %.2f A, chip max %.1f C)",
             steps[next].mhz, steps[next].mv, m_ao.baseline, m_ao.ioutMax, m_ao.tempMax);
    autoOptimizeSet(steps[next].mhz, steps[next].mv);
    autoOptimizeRestartWindow(now, true);
}

void PowerManagementTask::logChipTemps()
{
    size_t offset = 0;

    // no chip temp to report
    if (m_board->getMaxChipTemp() == 0.0f) {
        return;
    }

    // Iterate through each ASIC and append its count to the log message
    for (int i = 0; i < m_board->getAsicCount(); i++) {
        offset += snprintf(m_logBuffer + offset, sizeof(m_logBuffer) - offset, "%.2f°C / ", m_board->getChipTemp(i));
    }
    if (offset >= 2) {
        m_logBuffer[offset - 2] = 0; // remove trailing slash
    }

    ESP_LOGI(TAG, "chip temperatures: %s", m_logBuffer);
}

void PowerManagementTask::create_job_timer(TimerHandle_t xTimer)
{
    // Retrieve 'this' pointer from timer ID
    PowerManagementTask *task = (PowerManagementTask *) pvTimerGetTimerID(xTimer);
    if (!task) {
        return;
    }
    task->trigger();
}

void PowerManagementTask::trigger()
{
    pthread_mutex_lock(&m_loop_mutex);
    pthread_cond_signal(&m_loop_cond);
    pthread_mutex_unlock(&m_loop_mutex);
}

bool PowerManagementTask::startTimer()
{
    // Create the timer
    m_timer = xTimerCreate(TAG, pdMS_TO_TICKS(POLL_RATE), pdTRUE, (void *) this, create_job_timer);

    if (m_timer == NULL) {
        ESP_LOGE(TAG, "Failed to create timer");
        return false;
    }

    // Start the timer
    if (xTimerStart(m_timer, 0) != pdPASS) {
        ESP_LOGE(TAG, "Failed to start timer");
        return false;
    }
    return true;
}

void PowerManagementTask::readAndPublishPowerTelemetry()
{
    if (!m_board->isBuckInitialized()) {
        return;
    }

    static Periodic every_15s(sec_to_us(15), /*start_immediately=*/true);

    // request buck telemetry
    if (every_15s.due()) {
        m_board->requestBuckTelemtry();
    }

    float vin = m_board->getVin();
    float iin = m_board->getIin();
    float pin = m_board->getPin();
    float pout = m_board->getPout();
    float vout = m_board->getVout();
    float iout = m_board->getIout();

    m_vrTemp = m_board->getVRTemp();
    m_vrTempInt = m_board->getVRTempInt();

    ESP_LOGI(TAG, "vin: %.2f, iin: %.2f, pin: %.2f, vout: %.2f, iout: %.2f, pout: %.2f, vr-temp: %.2f, vr-temp-int: %.2f", vin, iin,
             pin, vout, iout, pout, m_vrTemp, m_vrTempInt);

    influx_task_set_pwr(vin, iin, pin, vout, iout, pout);

    // currently only implemented for boards with TPS536x7
    uint32_t status = 0;
    Board::Error error = m_board->getFault(&status);
    if (error != Board::Error::NONE) {
        SYSTEM_MODULE.setBoardError(error, status);
        m_board->setVoltage(0.0);
    }

    m_lastIout = iout;
    checkCurrentGuard(vout, iout);

    m_voltage = vin * 1000.0;
    m_current = iin * 1000.0;
    m_power = pin;
}

void PowerManagementTask::applyAsicSettings()
{
    // not available when asics are shutdown
    if (m_shutdown) {
        return;
    }

    // don't change frequency or voltage if
    // asics haven't been initialized
    if (!m_board->isInitialized()) {
        return;
    }

    // check if asic voltage changed
    checkCoreVoltageChanged();

    // check if asic frequency changed
    checkAsicFrequencyChanged();

    // check if version rolling frequency changed
    checkVrFrequencyChanged();
}

void PowerManagementTask::requestChipTemps()
{
    // temperature measurements don't work before ASICs
    // are initialized
    if (!m_board->isInitialized()) {
        return;
    }

    m_board->requestChipTemps();
}

void PowerManagementTask::task()
{
    m_board = SYSTEM_MODULE.getBoard();

    vrTripsInit();

    // use manual invert polarity setting
    bool invert = m_board->isInvertFanPolarityEnabled();

    m_board->setFanPolarity(invert);

    m_fanController.init(m_board, POLL_RATE);

    vTaskDelay(pdMS_TO_TICKS(1000));
    startTimer();

    uint64_t last_time = esp_timer_get_time();
    while (1) {
        pthread_mutex_lock(&m_loop_mutex);
        pthread_cond_wait(&m_loop_cond, &m_loop_mutex); // Wait for the timer
        pthread_mutex_unlock(&m_loop_mutex);

        uint64_t start = esp_timer_get_time();
        lock();

        applyAsicSettings();

        // request chip temps
        requestChipTemps();

        logChipTemps();

        readAndPublishPowerTelemetry();

        // collect temperatures
        // get the max of all asic measuring temp sensors
        float tmp1075Max = 0.0f;
        for (int i = 0; i < m_board->getNumTempSensors(); i++) {
            float tmp = m_board->getTemperature(i);
            if (tmp) {
                ESP_LOGI(TAG, "Temperature %d: %.2f C", i, tmp);
            }
            tmp1075Max = std::max(tmp1075Max, tmp);
        }

        // get max temp of all chips
        // returns 0 if not available on the hardware
        float intChipTempMax = m_board->getMaxChipTemp();

#ifdef NERDQAXEPLUS
        // NQ+ needs special care - the reading of chip internal temp sensors is way
        // too slow for the PID, so we need to stay compatible.
        // we use the max temp of board temp sensors and ASICs
        // note: m_chipTempMax is not mutexed, single assignment required
        m_chipTempMax = std::max(tmp1075Max, intChipTempMax);
#else
        // on other devices that have the TMUX like the QX we only use
        // the chip temps for the PID
        // note: m_chipTempMax is not mutexed, single assignment required
        m_chipTempMax = intChipTempMax ? intChipTempMax : tmp1075Max;
#endif

        influx_task_set_temperature(m_chipTempMax, m_vrTemp);

        // OSM: step down before the overheat shutdown, then let the optimizer decide
        checkTempGuard();
        autoOptimize();

        // Run fan controller (reads RPM, drives fans, updates overheat flags)
        m_fanController.update(m_chipTempMax, m_vrTemp);

        // Shutdown if any fan channel reports overheat
        if (m_fanController.isOverheated(0) || m_fanController.isOverheated(1)) {
            uint32_t status = ((uint32_t) m_chipTempMax << 24) | ((uint32_t) m_fanController.getOverheatTemp(0) << 16) |
                              ((uint32_t) m_vrTemp << 8) | ((uint32_t) m_fanController.getOverheatTemp(1));

            // over temperature — ASIC takes priority over VReg-only
            Board::Error overheatErr = Board::Error::VREG_TEMP_FAULT;
            if (m_fanController.isOverheated(0)) overheatErr = Board::Error::TEMP_FAULT;
            SYSTEM_MODULE.setBoardError(overheatErr, status);

            // disables the buck
            m_board->setVoltage(0.0);
            ESP_LOGE(TAG, "System overheated (chip=%.1f°C/thresh=%d°C vr=%.2f°C/thresh=%d°C) - Shutting down asic voltage",
                     m_chipTempMax, m_fanController.getOverheatTemp(0), m_vrTemp, m_fanController.getOverheatTemp(1));
        }
        influx_set_fan(m_fanController.getSpeedPerc(0), (float) m_fanController.getRPM(0), m_fanController.getSpeedPerc(1),
                       (float) m_fanController.getRPM(1));
        unlock();
#ifdef MEASURE_LOOP_TIME
        // checks if loop takes too much time
        uint64_t end = esp_timer_get_time();
        uint64_t duration = (end - start) / 1000llu;
        uint64_t interval = (start - last_time) / 1000llu;
        if (duration > POLL_RATE) {
            ESP_LOGE(TAG, "loop taking more then %dms (%llums, interval: %llu)", POLL_RATE, duration, interval);
        }
        last_time = start;
#endif
    }
}
