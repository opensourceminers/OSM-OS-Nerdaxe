#pragma once

#include "bm1373.h"
#include "nerdqaxeplus.h"

// Regulator output (all chips together) for the board check in initAsics(): below the voltage a
// single BM1373 runs at. The chip of an S1-1 answers, and so do both chips of an S1-2 with half of
// it each (measured 11.12.2026: 2 chips at 1.15 V) - the check counts them.
#define NEXUS_PROBE_VOLTAGE 1.2f

// Default host name and beginning of the hotspot name (connect.cpp). Names since v1.1.3.11-osm
// (operator 22.12.2026): Open Nexus S1 = one chip (deviceModel "Nexus S1-1"), Open Nexus S2 = two
// chips ("Nexus S1-2"). deviceModel and the image names stay, updates and flashers depend on them.
#ifdef NEXUSS1_1
#define NEXUS_HOSTNAME "Open-Nexus-S1"
#else
#define NEXUS_HOSTNAME "Open-Nexus-S2"
#endif

// Open Nexus S2, formerly Nexus S1-2 (deviceModel of the vendor firmware: "NexusS1_2"): 2x BM1373 in series, TPS546 in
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

    // number of chips answering with NEXUS_PROBE_VOLTAGE on the regulator, -1 on error
    int chipsAnsweringAtProbeVoltage();
    // true if this image may power the board (see nexuss1.cpp)
    virtual bool checkBoardVariant();
    bool m_wrongBoard = false; // board check failed (wrong image): regulator stays off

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

// Open Nexus S1, formerly Nexus S1-1 (deviceModel of the vendor firmware: "NexusS1_1"): the same board with a single
// BM1373. Regulator, fans, display and network as on the S1-2; the TPS546 output is the chip
// voltage itself (0.9-1.3 V, vendor IOUT limits 80/90 A). Read from the device on 11.12.2026
// (vendor boot log), see OSM-OS messungen/2026-12-11-nexus-s1-1.
class NexusS1_1 : public NexusS1 {
  protected:
    // this image never puts more than a single chip's voltage on the regulator: only report
    bool checkBoardVariant() override;

  public:
    NexusS1_1();
    // the only TMP1075 (0x48) of the S1-1, as the vendor firmware; the TPS546 internal sensor
    // stays available as vrTempInt
    float getVRTemp() override;
};

