#pragma once

#include "nerdaxegaia.h"

// NerdAxe Gaia Pro: the Gaia with a 2-phase TPS546D24A stack (master + slave) and an
// onboard W5500 on the same pins the Gaia interposer uses. The second phase is
// transparent to firmware (pin-strap + BCX; only the master answers PMBus 0x24), so
// this board just lifts the VR over-current cap, runs at the strapped switching
// frequency, and reuses the Gaia artwork. Everything else is inherited from NerdaxeGaia.
class NerdaxeGaiaPro : public NerdaxeGaia {
  public:
    NerdaxeGaiaPro();

    // OSM: steps measured on seven Copper Pro (2026-12-03): 440/1020 ran on 6/7,
    // 450/1020 on 5/7, 460/1040 on 1/7. The optimizer keeps a step only if the
    // hashrate really rises and the current stays below the guard.
    virtual const std::vector<TuneStep> &getAutoOptimizeSteps() override
    {
        static const std::vector<TuneStep> steps = {{420, 1000}, {440, 1020}, {450, 1020}, {460, 1040}};
        return steps;
    }
};
