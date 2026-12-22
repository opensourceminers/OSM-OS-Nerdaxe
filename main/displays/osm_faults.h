#pragma once

#include <stdio.h>

#include "osm_screens.h"

// Texts of the fault page (OsmScreens::createFault) for the board errors: what happened and what
// the owner can do. No firmware dependencies, see tools/display_sim.
enum class OsmFaultId : uint8_t
{
    ChipTemp,
    RegulatorTemp,
    PowerSupply,
    Current,
    Voltage,
    PoolCheck,
    Other,
    COUNT
};

// temp: temperature at which the miner switched off, 0 = unknown. line: buffer for the second line
static inline OsmFault osmFault(OsmFaultId id, int temp, char *line, size_t len)
{
    switch (id) {
    case OsmFaultId::ChipTemp:
    case OsmFaultId::RegulatorTemp:
        if (temp > 0) {
            snprintf(line, len, "Mining stopped at %d °C", temp);
        } else {
            snprintf(line, len, "Mining stopped");
        }
        if (id == OsmFaultId::ChipTemp) {
            return {"CHIP TOO HOT", line,
                    {"Check that the fan is spinning", "Clean dust from the heatsink", "Restart the miner"}};
        }
        return {"REGULATOR HOT", line,
                {"Check that the fan is spinning", "Give the miner more fresh air", "Restart the miner"}};
    case OsmFaultId::PowerSupply:
        snprintf(line, len, "The input voltage is not correct");
        return {"POWER SUPPLY", line,
                {"Check the plug and the cable", "Check the power supply unit", "Restart the miner"}};
    case OsmFaultId::Current:
        snprintf(line, len, "The regulator switched off");
        return {"CURRENT TOO HIGH", line,
                {"Wait, it may restart by itself", "Lower the frequency", "Restart the miner"}};
    case OsmFaultId::Voltage:
        snprintf(line, len, "The regulator switched off");
        return {"VOLTAGE FAULT", line,
                {"Unplug the miner for a minute", "Use the default frequency", "Restart the miner"}};
    case OsmFaultId::PoolCheck:
        snprintf(line, len, "No configured pool passed the check");
        return {"POOL CHECK FAILED", line,
                {"Open the web interface", "Check the pool and your address", "Check the allowed pool fee"}};
    default:
        snprintf(line, len, "Mining stopped");
        return {"FAULT", line, {"Restart the miner", "Open the web interface for details", nullptr}};
    }
}
