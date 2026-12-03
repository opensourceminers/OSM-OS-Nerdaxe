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

    // OSM: the TPS546 latches off at m_tpsOcFaultA without a fault report, and the
    // current needed for one frequency differs by several amps between boards.
    // Step the frequency down 2 A before the limit.
    virtual float getCurrentGuardA() override { return m_tpsOcFaultA - 2.0f; }

    // OSM: on three Copper Pro (2026-12-03) 400/980, 420/1000, 440/1020, 450/1030
    // and 460/1040 ran stable, about frequency + 580 mV; 440/1000 already lost
    // 2-6 % hashrate. Not below the Gaia's stock 940 mV.
    virtual int getCurrentGuardVoltageMillis(int frequency) override
    {
        int mv = frequency + 580;
        return mv < 940 ? 940 : mv;
    }
};
