#pragma once

#include "bm1373.h"
#include "nerdqaxeplus.h"

// Nexus S1 (deviceModel of the vendor firmware: "NexusS1_2"): 2x BM1373 in series, TPS546 in
// dual-phase mode (2 voltage domains), EMC2302 for 2 fans, TMP1075 (ASIC 0x48, VR 0x49), on-board
// W5500, T-Display S3, ARGB strip on GPIO4. Board layout close to the NerdQAxe++ rev7, but the LDO
// enable moved to GPIO21 and there is no regulator enable GPIO (GPIO10/13 are W5500 pins).
// Pin map read from the device on 10.12.2026 (registers via JTAG, boot log, machine code of the
// vendor firmware nexus.v1.0.4.4), see OSM-OS messungen/2026-12-10-nexus-s1.
class NexusS1 : public NerdQaxePlus {
  protected:
    void LDO_enable() override;
    void LDO_disable() override;
    void VREG_enable() override;
    void VREG_disable() override;
    void setAsicReset(bool state) override;

  public:
    NexusS1();

    bool initBoard() override;
    bool initAsics() override;
    bool setVoltage(float core_voltage) override;
    void requestChipTemps() override;
    // regulator temperature from the TMP1075 at 0x49 next to the TPS546 (as the vendor firmware);
    // the TPS546 internal sensor reads about 4 C higher and stays available as vrTempInt
    float getVRTemp() override;

    // no CAN extension and no pluggable HAT: the W5500 is on the board
    bool hasCanExtension() override { return false; }
    const EthPins *getEthPins() override;
    void detectEthernet() override {}
    bool hasEthernet() override { return true; }
};
