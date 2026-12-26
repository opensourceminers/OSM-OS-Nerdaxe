//! OSM: the Open Nexus S1 (one BM1373) and S2 (two in series), formerly
//! Nexus S1-1 and S1-2: the regulator's configuration, the default host name
//! and the takeover of the vendor firmware's settings. The power sequence
//! with the check that the image fits the board is in `board/power.rs`, the
//! pins and sensors are in `board/mod.rs`.
//!
//! Pin map and values read from the devices on 2026-12-10/11 (registers,
//! boot log and machine code of the vendor firmware nexus.v1.0.4.4).

use core::ffi::{c_int, CStr};

use super::Buck;
use crate::board::power::NEXUS_PROBE_VOLTS;
use crate::config;
use crate::drivers::tps546::{Config, Tps546, Variant};
use crate::log::log;
use crate::util::ajson::{Json, Num};

const TAG: &CStr = c"nexus_s1";

/// The TPS546 as the vendor firmware configures it: dual phase, 650 kHz,
/// 12 V input, 0.25 V/V loop scale. Output for two chips in series
/// 1.8-2.6 V (here from the probe voltage of the board check), 90/100 A;
/// for one chip 0.9-1.3 V, 80/90 A.
pub(super) fn tps_config(chips: c_int) -> Config {
    let c = Config {
        vin_on: 10.5,
        vin_off: 10.0,
        vin_uv_warn_limit: 10.5,
        vin_ov_fault_limit: 14.0,
        scale_loop: 0.25,
        compensation_config: [0x22, 0x18, 0xc2, 0x1d, 0x06],
        ..Config::rev7_dual()
    };
    if chips >= 2 {
        Config {
            vout_min: NEXUS_PROBE_VOLTS,
            vout_max: 2.6,
            // the output is off until the first voltage is set
            vout_command: NEXUS_PROBE_VOLTS,
            iout_oc_warn_limit: 90.0,
            iout_oc_fault_limit: 100.0,
            ..c
        }
    } else {
        Config {
            vout_min: 0.9,
            vout_max: 1.3,
            vout_command: 1.2,
            iout_oc_warn_limit: 80.0,
            iout_oc_fault_limit: 90.0,
            ..c
        }
    }
}

pub(super) fn regulator(chips: c_int) -> Buck {
    Buck::Rev7(Tps546::new(
        Variant::Rev7,
        tps_config(chips),
        chips.max(1) as u16,
    ))
}

/// The default host name and the beginning of the hotspot's name.
fn host_name(chips: c_int) -> &'static str {
    if chips >= 2 {
        "Open-Nexus-S2"
    } else {
        "Open-Nexus-S1"
    }
}

/// The hotspot's name without the MAC, None on other boards.
pub fn hotspot_name() -> Option<&'static str> {
    match crate::config::sdkconfig::BOARD {
        "NEXUSS1" => Some(host_name(2)),
        "NEXUSS1_1" => Some(host_name(1)),
        _ => None,
    }
}

/// The vendor firmware's settings that OSM's defaults replace. Its pool has
/// the vendor's address; WiFi, best difficulty and the voltage (converted)
/// stay.
const VENDOR_KEYS: [&[u8]; 28] = [
    b"stratumurl",
    b"stratumport",
    b"stratumuser",
    b"stratumpass",
    b"stratumesub",
    b"stratumtls",
    b"fbstratumurl",
    b"fbstratumport",
    b"fbstratumuser",
    b"fbstratumpass",
    b"fbstratumesub",
    b"fbstratumtls",
    b"stratumdiff",
    b"autofanspeed",
    b"fanspeed",
    b"overheat_temp",
    b"pid_temp",
    b"pid_p",
    b"pid_i",
    b"pid_d",
    b"fan1speed",
    b"fan1mode",
    b"fan1_pid_temp",
    b"fan1_pid_p",
    b"fan1_pid_i",
    b"fan1_pid_d",
    b"fan1_overheat",
    b"fan_pid_max",
];

#[derive(Debug, Default, PartialEq, Eq)]
struct TakeOver {
    reset_vendor: bool,
    rename: bool,
    voltage: Option<u16>,
}

/// What to change for the stored host name (or the image's default) and
/// voltage (0: none stored).
///
/// The vendor's S1-2 firmware stores the regulator's output for both chips
/// (e.g. 2350 mV), this one the voltage per chip; `load_settings()` would
/// clamp 2350 to the maximum of 1300 mV per chip, 2.6 V on the regulator.
/// v1.1.3.5/6-osm called the board "OSM-S1" (default 1175 mV), v1.1.3.7 to
/// .10-osm "Nexus-S1" for both models; a name chosen by the owner stays.
fn take_over(host: &[u8], stored_mv: u16, default_mv: u16) -> TakeOver {
    let vendor = host == b"nexus";
    let osm_s1 = host == b"OSM-S1";
    let voltage = if (vendor && stored_mv == 2350) || (osm_s1 && stored_mv == 1175) {
        Some(default_mv)
    } else if stored_mv > 1600 {
        Some((stored_mv / 2).clamp(900, 1300))
    } else {
        None
    };
    TakeOver {
        reset_vendor: vendor,
        rename: vendor
            || osm_s1
            || host == b"Nexus-S1"
            || host == config::sdkconfig::LWIP_LOCAL_HOSTNAME.as_bytes(),
        voltage,
    }
}

/// Takes over the settings of the vendor's or an earlier OSM firmware.
pub(super) fn take_over_settings(chips: c_int, default_mv: u16) {
    let host = config::cfg::hostname();
    let stored = config::get_u16(b"asicvoltage", 0);
    let t = take_over(host.to_bytes(), stored, default_mv);
    if t == TakeOver::default() {
        return;
    }
    if t.reset_vendor {
        for key in VENDOR_KEYS {
            config::remove(key);
        }
        log!(
            Warn,
            TAG,
            "settings of the vendor firmware found: pool, fan and protection values reset to the OSM defaults"
        );
    }
    if t.rename {
        config::set(b"hostname", Json::Str(host_name(chips).into()));
    }
    if let Some(mv) = t.voltage {
        log!(
            Warn,
            TAG,
            "stored voltage {stored} mV is not for this firmware, using {mv} mV per chip"
        );
        config::set(b"asicvoltage", Json::Num(Num::U(mv as u64)));
    }
    // written now, otherwise the takeover would run again on every start
    // until something else saves the settings
    config::nvs::request_flush();
}

#[cfg(test)]
mod tests {
    use super::*;

    fn t(host: &str, mv: u16) -> (bool, bool, Option<u16>) {
        let t = take_over(host.as_bytes(), mv, 1150);
        (t.reset_vendor, t.rename, t.voltage)
    }

    #[test]
    fn settings_taken_over() {
        // the vendor's: default and own voltages of both chips
        assert_eq!(t("nexus", 2350), (true, true, Some(1150)));
        assert_eq!(t("nexus", 2400), (true, true, Some(1200)));
        assert_eq!(t("nexus", 1225), (true, true, None));
        // earlier OSM firmwares
        assert_eq!(t("OSM-S1", 1175), (false, true, Some(1150)));
        assert_eq!(t("Nexus-S1", 1150), (false, true, None));
        // a new device: the image's default host name
        let def = config::sdkconfig::LWIP_LOCAL_HOSTNAME;
        assert_eq!(t(def, 0), (false, true, None));
        // the owner's name and voltage stay
        assert_eq!(t("Keller", 1200), (false, false, None));
        // and nothing above the limit per chip
        assert_eq!(t("Keller", 60000), (false, false, Some(1300)));
        // done once
        for h in ["Open-Nexus-S1", "Open-Nexus-S2"] {
            assert_eq!(t(h, 1150), (false, false, None));
        }
    }

    #[test]
    fn regulator_limits() {
        let (two, one) = (tps_config(2), tps_config(1));
        assert!(two.vout_max <= 2.0 * 1.3 && one.vout_max <= 1.3);
        // the board check's voltage is inside the limits
        for c in [&two, &one] {
            assert!((c.vout_min..=c.vout_max).contains(&NEXUS_PROBE_VOLTS));
        }
    }
}
