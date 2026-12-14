#pragma once

#include "asic.h"
#include "bm1373.h"
#include "board.h"
#include "nerdaxe.h"

class NerdaxeGaia : public NerdAxe {
  protected:
    int m_initVoltageMillis;

    // W5500 interposer present (auto-detected in the ctor).
    bool m_hasEth = false;

    // TPS546 output over-current limits and switching frequency applied in initBoard().
    // Defaults are for the 1-phase Gaia; the 2-phase Gaia Pro overrides them in its ctor.
    float m_tpsOcWarnA  = 28.0f;
    float m_tpsOcFaultA = 33.0f;
    int   m_tpsSwitchKHz = 400;

    // LDO enable line (GPIO12) — power sequencing helpers
    void LDO_enable();
    void LDO_disable();

  public:
    NerdaxeGaia();

    virtual bool initBoard();
    virtual bool initAsics();

    virtual void shutdown();

    virtual bool setVoltage(float core_voltage);

    virtual float getTemperature(int index);
    virtual float getVRTemp();
    virtual bool isPIDAvailable() { return true; }

    virtual float getVin();
    virtual float getIin();
    virtual float getPin();
    virtual float getVout();
    virtual float getIout();
    virtual float getPout();

    virtual bool hasEthernet() override { return m_hasEth; }
    virtual const EthPins *getEthPins() override;

    // OSM: the TPS546 latches off at m_tpsOcFaultA without a fault report. The power
    // management restarts it (and steps down after repeated shutdowns); the
    // auto-optimizer keeps 2 A below the limit. No step-down before the limit
    // (since v1.1.3.10-osm).
    virtual float getCurrentGuardA() override { return m_tpsOcFaultA - 2.0f; }

    // OSM: frequency/voltage pairs when stepping down after regulator shutdowns.
    // On three Copper Pro (2026-12-03) 400/980, 420/1000, 440/1020, 450/1030
    // and 460/1040 ran stable, about frequency + 580 mV; 440/1000 already lost
    // 2-6 % hashrate. Not below the Gaia's stock 940 mV.
    virtual int getCurrentGuardVoltageMillis(int frequency) override
    {
        int mv = frequency + 580;
        return mv < 940 ? 940 : mv;
    }

    // OSM: with the stock cooler the fan runs at 100 % and the chip at 63-67 C at
    // 380/940 (four boards, 2026-12-03) - only a few degrees below the 70 C
    // shutdown, which stays off until a restart. Step down 2 C before it instead.
    virtual float getTempGuardMarginC() override { return 2.0f; }

    // OSM: steps measured on four stock-cooler Gaias (2026-12-03): 380/940 is the
    // most that runs below the current guard; 400/960 only on cold days.
    virtual const std::vector<TuneStep> &getAutoOptimizeSteps() override
    {
        static const std::vector<TuneStep> steps = {{350, 940}, {360, 940}, {380, 940}, {400, 960}};
        return steps;
    }
};
