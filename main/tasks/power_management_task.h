#pragma once

#include <pthread.h>
#include "boards/board.h"
#include "fan_controller.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_timer.h"


template <class T>
class LockGuard {
public:
    LockGuard(T& obj) : m_obj(obj) { m_obj.lock(); }
    ~LockGuard() { m_obj.unlock(); }
private:
    T& m_obj;
};

class PowerManagementTask {
  protected:
    pthread_mutex_t m_loop_mutex = PTHREAD_MUTEX_INITIALIZER;
    pthread_cond_t m_loop_cond = PTHREAD_COND_INITIALIZER;

    SemaphoreHandle_t m_mutex;
    TimerHandle_t m_timer;

    char m_logBuffer[256]{};
    float m_chipTempMax = 0;
    float m_vrTemp = 0;
    float m_vrTempInt = 0;
    float m_voltage = 0;
    float m_power = 0;
    float m_current = 0;
    bool m_shutdown = false;
    FanController m_fanController;
    Board* m_board = nullptr;

    // OSM current guard (see checkCurrentGuard())
    int m_currentGuardSamples = 0;
    int m_vrOffSamples = 0;
    uint64_t m_lastGuardStepUs = 0;
    float m_lastIout = 0.0f;

    // OSM temperature guard (see checkTempGuard())
    int m_tempGuardSamples = 0;
    uint64_t m_lastTempStepUs = 0;

    // OSM auto-optimizer (see autoOptimize())
    static constexpr int AO_MAX_STEPS = 8;
    struct AutoOptimizeState {
        bool active = false;               // enabled and initialized in the last loop
        bool probing = false;              // trying the next step
        int probeIdx = -1;
        uint16_t prevMhz = 0, prevMv = 0;  // setting before the probe
        uint16_t lastMhz = 0, lastMv = 0;  // to notice changes by the guards or the user
        uint64_t phaseStartUs = 0;         // start of the current window
        uint64_t settleUntilUs = 0;        // samples before this are ignored
        uint64_t blockedUntilUs[AO_MAX_STEPS] = {};
        uint8_t fails[AO_MAX_STEPS] = {};  // failed probes per step since the last success
        uint32_t samples = 0, hashSamples = 0;
        double hashSum = 0;
        float baseline = 0;                // mean chip hashrate before the probe
        float ioutMax = 0, tempMax = 0, vrMax = 0;
    } m_ao;
    char m_aoStatus[96] = "off";

    void checkCoreVoltageChanged();
    void checkAsicFrequencyChanged();
    void checkVrFrequencyChanged();
    bool lowerAsicFrequency();
    void checkCurrentGuard(float vout, float iout);
    float tempGuardLimitC();
    void checkTempGuard();
    void autoOptimize();
    int autoOptimizeStepIndex(int mhz);
    void autoOptimizeSet(uint16_t mhz, uint16_t mv);
    void autoOptimizeRestartWindow(uint64_t now, bool settle);
    void autoOptimizeBlock(int idx, uint64_t now, uint64_t forUs);
    int autoOptimizeFail(int idx, uint64_t now);
    void readAndPublishPowerTelemetry();
    void applyAsicSettings();
    void task();

    bool startTimer();
    void trigger();

    void logChipTemps();
    void requestChipTemps();

  public:
    PowerManagementTask();

    // synchronized rebooting to now mess up i2c comms
    void restart();

    static void taskWrapper(void *pvParameters);
    static void create_job_timer(TimerHandle_t xTimer);

    float getPower()
    {
        return m_power;
    };
    float getVoltage()
    {
        return m_voltage;
    };
    float getCurrent()
    {
        return m_current;
    };
    float getChipTempMax()
    {
        return m_chipTempMax;
    };
    float getVRTemp()
    {
        return m_vrTemp;
    };
    float getVRTempInt()
    {
        return m_vrTempInt;
    }

    uint16_t getFanRPM(int channel);

    // OSM: one-line state of the auto-optimizer for the API
    const char *getAutoOptimizeStatus()
    {
        return m_aoStatus;
    }

    uint16_t getFanPerc(int ch = 0)
    {
        return m_fanController.getSpeedPerc(ch);
    };

    FanController& getFanController()
    {
        return m_fanController;
    }

    void lock() {
        xSemaphoreTakeRecursive(m_mutex, portMAX_DELAY);
    }

    void unlock() {
        xSemaphoreGiveRecursive(m_mutex);
    }

    void shutdown();

    bool isShutdown() {
        return m_shutdown;
    }
};
