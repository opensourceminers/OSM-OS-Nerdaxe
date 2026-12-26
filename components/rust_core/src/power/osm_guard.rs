//! OSM: what the power task does beyond the upstream firmware on boards
//! that ask for it (`Profile::current_guard_a`, `temp_guard_margin_c`,
//! `tune_steps`), ported from the C++ firmware v1.1.3-osm:
//!
//! - Regulator shutdown: some regulators (the TPS546 of the Gaia) latch off
//!   at their over-current limit without reporting a fault: the core voltage
//!   drops to 0 V and the miner idles until a restart, which clears the
//!   latch. So it restarts with the same settings; only when the regulator
//!   shuts down three times within an hour, the board cannot run this
//!   frequency, and one step lower is saved.
//! - Temperature guard: above the overheat temperature the chip is switched
//!   off and stays off until a restart. Boards that run close to it step the
//!   frequency down shortly before instead.
//! - Auto-optimizer (setting `autoopt`, off by default): tries the next step
//!   of the board's measured frequency/voltage pairs when current and
//!   temperatures had headroom for 20 minutes, keeps it only if the hashrate
//!   really rose and the limits kept their distance, else goes back and
//!   leaves the step alone for some hours. Stepping down is left to the two
//!   guards, which follow the same steps while it is on.
//!
//! The state machine runs on [`Hooks`]; the tests below simulate boards.

use core::ffi::CStr;

use crate::board::profile::TuneStep;
use crate::log::log;
use crate::util::cutil::fixed;

const TAG: &CStr = c"power_management";

const SEC: u64 = 1_000_000;
const MIN: u64 = 60 * SEC;
const HOUR: u64 = 60 * MIN;

/// Samples are one power cycle (2 s) apart: 4 s of a collapsed core voltage
/// is a regulator that latched off.
const VR_OFF_SAMPLES: u32 = 2;
const VR_OFF_VOLTS: f32 = 0.1;
/// this shutdown within the window steps down
const VR_TRIPS_BEFORE_STEP: u32 = 3;
const VR_TRIP_WINDOW_US: i64 = HOUR as i64;
/// "OSMT"
pub const TRIP_MAGIC: u32 = 0x4F53_4D54;

/// 10 s above the limit before stepping down; then the chip needs a minute
/// or two to cool down.
const TEMP_GUARD_SAMPLES: u32 = 5;
const TEMP_GUARD_HOLDOFF_US: u64 = 120 * SEC;

/// the first minutes after a change are ignored
const SETTLE_US: u64 = 3 * MIN;
/// time at a setting before the next step is tried
const STABLE_US: u64 = 20 * MIN;
/// settling and 10 min of measuring on a new step
const PROBE_US: u64 = 13 * MIN;
/// share of the samples that need a hashrate reading
const MIN_FILL: f32 = 0.8;
/// headroom to the guards to try a step up
const UP_CURRENT_MARGIN_A: f32 = 1.5;
const UP_TEMP_MARGIN_C: f32 = 3.0;
const UP_VR_MAX_C: f32 = 85.0;
/// a new step must stay this far below them
const KEEP_CURRENT_MARGIN_A: f32 = 0.5;
const KEEP_TEMP_MARGIN_C: f32 = 1.0;
/// a failed probe: 6 h, doubled after each further one (12, 24, 48 h)
const BLOCK_FAILED_H: u64 = 6;
const BLOCK_FAILED_MAX_SHIFT: u8 = 3;
/// a guard stepped down from it, the regulator latched off on it
const BLOCK_GUARD_US: u64 = 2 * HOUR;
const BLOCK_TRIP_US: u64 = 24 * HOUR;
const MAX_STEPS: usize = 8;

/// The board as it is now.
#[derive(Clone, Copy, Debug, Default)]
pub struct BoardState {
    pub current_guard_a: f32,
    pub temp_guard_margin_c: f32,
    pub steps: &'static [TuneStep],
    pub frequencies: &'static [u32],
    pub mhz: u16,
    pub mv: u16,
    pub has_hash_counter: bool,
    /// chip overheat threshold (0: off)
    pub overheat_c: u16,
    /// powered, enumerated, not shut down, not paused, no board error
    pub running: bool,
}

/// The regulator's shutdowns, counted across the restart that clears them.
/// It is in RTC memory, which keeps its content over software resets, not
/// over a power loss (`osm_rtc.c`, the same layout there).
#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct TripLog {
    pub magic: u32,
    pub count: u32,
    /// this + the uptime = the time since the first shutdown of the window;
    /// the shutdown handler carries it over a restart
    pub elapsed_base_us: i64,
}

pub trait Hooks {
    fn board(&mut self) -> BoardState;
    fn now_us(&mut self) -> u64;
    /// the ASICs' hashrate by their counters (GH/s)
    fn hashrate(&mut self) -> f32;
    /// the core voltage of a frequency stepped down to (0: keep it)
    fn guard_voltage_mv(&mut self, mhz: u16) -> u16;
    /// Saves the setting and applies it with the next power cycle.
    fn save_setting(&mut self, mhz: u16, mv: u16);
    fn optimizer_on(&mut self) -> bool;
    /// The step the regulator latched off on, over the restart (0: none).
    fn tripped_mhz(&mut self) -> u16;
    fn set_tripped_mhz(&mut self, mhz: u16);
    fn trip_log(&mut self) -> TripLog;
    fn set_trip_log(&mut self, l: TripLog);
    /// "CURRENT PROTECTION" on the display
    fn set_current_fault(&mut self, status: u32);
    /// Restarts; `saved`: once the changed settings are in flash.
    fn restart(&mut self, saved: bool);
}

/// The readings of a power cycle.
#[derive(Clone, Copy, Debug, Default)]
pub struct Readings {
    pub vout: f32,
    pub iout: f32,
    pub chip_temp: f32,
    pub vr_temp: f32,
}

#[derive(Default)]
struct Optimizer {
    /// enabled and initialized in the last cycle
    active: bool,
    /// trying the next step
    probing: bool,
    probe_idx: usize,
    /// the setting before the probe
    prev: (u16, u16),
    /// to notice changes by the guards or the user
    last: (u16, u16),
    /// the current window; samples before `settle_until_us` are ignored
    start_us: u64,
    settle_until_us: u64,
    blocked_until_us: [u64; MAX_STEPS],
    /// failed probes per step since the last success
    fails: [u8; MAX_STEPS],
    samples: u32,
    hash_samples: u32,
    hash_sum: f64,
    /// mean hashrate before the probe
    baseline: f32,
    iout_max: f32,
    temp_max: f32,
    vr_max: f32,
}

impl Optimizer {
    fn restart_window(&mut self, now: u64, settle: bool) {
        self.start_us = now;
        self.settle_until_us = if settle { now + SETTLE_US } else { now };
        self.samples = 0;
        self.hash_samples = 0;
        self.hash_sum = 0.0;
        self.iout_max = 0.0;
        self.temp_max = 0.0;
        self.vr_max = 0.0;
    }

    fn block(&mut self, idx: Option<usize>, until: u64) {
        if let Some(b) = idx.and_then(|i| self.blocked_until_us.get_mut(i)) {
            *b = (*b).max(until);
        }
    }

    /// A failed probe; the hours the step is left alone.
    fn fail(&mut self, idx: Option<usize>, now: u64) -> u64 {
        let Some(f) = idx.and_then(|i| self.fails.get_mut(i)) else {
            return 0;
        };
        let hours = BLOCK_FAILED_H << (*f).min(BLOCK_FAILED_MAX_SHIFT);
        *f = f.saturating_add(1);
        self.block(idx, now + hours * HOUR);
        hours
    }

    fn mean(&self) -> f32 {
        (self.hash_sum / self.hash_samples.max(1) as f64) as f32
    }

    fn filled(&self) -> bool {
        self.hash_samples > 0 && self.hash_samples as f32 >= MIN_FILL * self.samples as f32
    }
}

/// The highest step at or below the frequency.
fn step_index(steps: &[TuneStep], mhz: u16) -> Option<usize> {
    steps.iter().take(MAX_STEPS).rposition(|s| s.mhz <= mhz)
}

fn f1(x: f32) -> impl core::fmt::Display {
    fixed(x as f64, 1)
}
fn f2(x: f32) -> impl core::fmt::Display {
    fixed(x as f64, 2)
}

#[derive(Default)]
pub struct Guard {
    vr_off_samples: u32,
    temp_samples: u32,
    last_temp_step_us: Option<u64>,
    ao: Optimizer,
    status: String,
}

impl Guard {
    /// One line about the auto-optimizer for the API.
    pub fn status(&self) -> &str {
        if self.status.is_empty() {
            "off"
        } else {
            &self.status
        }
    }

    /// One power cycle.
    pub fn cycle(&mut self, h: &mut impl Hooks, r: &Readings) {
        self.regulator(h, r);
        self.temperature(h, r);
        self.optimize(h, r);
    }

    /// Saves the next lower step (with the optimizer on: of its steps, else
    /// of the board's frequencies, with a lower voltage if that belongs to
    /// it: a too high one would keep the current up and cost further steps).
    /// None if there is no lower one.
    fn lower(h: &mut impl Hooks) -> Option<(u16, u16)> {
        let b = h.board();
        let tuned = if h.optimizer_on() {
            b.steps.iter().rev().find(|s| s.mhz < b.mhz)
        } else {
            None
        };
        let (mhz, mv) = if let Some(s) = tuned {
            (s.mhz, s.mv)
        } else {
            // also below the lowest step
            let mhz = b
                .frequencies
                .iter()
                .map(|&f| f as u16)
                .filter(|&f| f < b.mhz)
                .max()?;
            let mv = h.guard_voltage_mv(mhz);
            (mhz, if mv > 0 { mv.min(b.mv) } else { b.mv })
        };
        h.save_setting(mhz, mv);
        Some((mhz, mv))
    }

    fn regulator(&mut self, h: &mut impl Hooks, r: &Readings) {
        let b = h.board();
        let off = b.current_guard_a > 0.0 && b.running && b.mv > 500 && r.vout < VR_OFF_VOLTS;
        if !off {
            self.vr_off_samples = 0;
            return;
        }
        self.vr_off_samples += 1;
        if self.vr_off_samples < VR_OFF_SAMPLES {
            return;
        }
        h.set_current_fault(b.mhz as u32);

        // the optimizer probes its steps: it must not retry this one
        let optimizer = h.optimizer_on() && !b.steps.is_empty();
        let now = h.now_us() as i64;
        let mut log = h.trip_log();
        if log.magic == TRIP_MAGIC
            && log.count > 0
            && log.elapsed_base_us.saturating_add(now) <= VR_TRIP_WINDOW_US
        {
            log.count += 1;
        } else {
            log = TripLog {
                magic: TRIP_MAGIC,
                count: 1,
                elapsed_base_us: -now,
            };
        }
        h.set_trip_log(log);
        let n = log.count;
        if !optimizer && n < VR_TRIPS_BEFORE_STEP {
            log!(
                Error,
                TAG,
                "regulator shut down at {} MHz / {} mV (vout {} V), shutdown {n} of {VR_TRIPS_BEFORE_STEP} within an hour: restarting with the same settings",
                b.mhz,
                b.mv,
                f2(r.vout)
            );
            h.restart(false);
            return;
        }
        let Some((mhz, mv)) = Self::lower(h) else {
            // stays off with the message on the display
            log!(
                Error,
                TAG,
                "regulator shut down at {} MHz (vout {} V), already at the lowest frequency",
                b.mhz,
                f2(r.vout)
            );
            return;
        };
        log!(
            Error,
            TAG,
            "regulator shut down at {} MHz / {} mV (vout {} V) {n} times within an hour: {mhz} MHz / {mv} mV saved, restarting",
            b.mhz,
            b.mv,
            f2(r.vout)
        );
        h.set_trip_log(TripLog { count: 0, ..log });
        if optimizer {
            h.set_tripped_mhz(b.mhz);
        }
        h.restart(true);
    }

    /// The chip temperature at which the guard steps down; None: no guard.
    fn temp_limit(b: &BoardState) -> Option<f32> {
        (b.temp_guard_margin_c > 0.0 && b.overheat_c > 0)
            .then_some(b.overheat_c as f32 - b.temp_guard_margin_c)
    }

    fn temperature(&mut self, h: &mut impl Hooks, r: &Readings) {
        let b = h.board();
        let limit = match Self::temp_limit(&b) {
            Some(l) if b.running && r.chip_temp > l => l,
            _ => {
                self.temp_samples = 0;
                return;
            }
        };
        self.temp_samples += 1;
        if self.temp_samples < TEMP_GUARD_SAMPLES {
            return;
        }
        let now = h.now_us();
        if self
            .last_temp_step_us
            .is_some_and(|t| now.saturating_sub(t) < TEMP_GUARD_HOLDOFF_US)
        {
            return;
        }
        self.last_temp_step_us = Some(now);
        self.temp_samples = 0;
        match Self::lower(h) {
            Some((mhz, mv)) => log!(
                Warn,
                TAG,
                "temp guard: chip {} C above {} C, {} MHz / {} mV -> {mhz} MHz / {mv} mV (saved)",
                f1(r.chip_temp),
                f1(limit),
                b.mhz,
                b.mv
            ),
            None => log!(
                Warn,
                TAG,
                "temp guard: chip {} C above {} C, already at the lowest frequency {} MHz",
                f1(r.chip_temp),
                f1(limit),
                b.mhz
            ),
        }
    }

    fn optimize(&mut self, h: &mut impl Hooks, r: &Readings) {
        let b = h.board();
        let now = h.now_us();
        let (mhz, mv) = (b.mhz, b.mv);
        if b.steps.is_empty() || !b.has_hash_counter || !h.optimizer_on() {
            if self.ao.active {
                log!(
                    Info,
                    TAG,
                    "auto-optimize: off, staying at {mhz} MHz / {mv} mV"
                );
            }
            self.ao.active = false;
            let s = if b.steps.is_empty() {
                "unsupported"
            } else {
                "off"
            };
            self.set_status(s.into());
            return;
        }
        if !b.running {
            self.set_status("paused".into());
            if self.ao.active {
                self.ao.restart_window(now, true);
            }
            return;
        }

        // just switched on or booted
        if !self.ao.active {
            self.ao = Optimizer {
                active: true,
                last: (mhz, mv),
                ..Default::default()
            };
            let tripped = h.tripped_mhz();
            if tripped != 0 {
                let idx = b.steps.iter().position(|s| s.mhz == tripped);
                self.ao.block(idx, now + BLOCK_TRIP_US);
                h.set_tripped_mhz(0);
                log!(
                    Warn,
                    TAG,
                    "auto-optimize: regulator latched off at {tripped} MHz before the restart, not trying it for 24 h"
                );
            }
            log!(Info, TAG, "auto-optimize: on at {mhz} MHz / {mv} mV");
            self.ao.restart_window(now, true);
            return;
        }

        // changed by a guard or by hand
        if (mhz, mv) != self.ao.last {
            let from = self.ao.last.0;
            if mhz < from {
                let left = step_index(b.steps, from);
                let hours = if self.ao.probing {
                    self.ao.fail(left, now)
                } else {
                    self.ao.block(left, now + BLOCK_GUARD_US);
                    BLOCK_GUARD_US / HOUR
                };
                log!(
                    Warn,
                    TAG,
                    "auto-optimize: stepped down from {from} MHz, not trying it for {hours} h"
                );
            } else {
                log!(
                    Info,
                    TAG,
                    "auto-optimize: setting changed to {mhz} MHz / {mv} mV"
                );
            }
            self.ao.probing = false;
            self.ao.last = (mhz, mv);
            self.ao.restart_window(now, true);
            return;
        }

        let ao = &mut self.ao;
        if now >= ao.settle_until_us {
            ao.samples += 1;
            let ghs = h.hashrate();
            if ghs > 0.0 {
                ao.hash_samples += 1;
                ao.hash_sum += ghs as f64;
            }
            ao.iout_max = ao.iout_max.max(r.iout);
            ao.temp_max = ao.temp_max.max(r.chip_temp);
            ao.vr_max = ao.vr_max.max(r.vr_temp);
        }
        let guard_c = Self::temp_limit(&b).unwrap_or(b.overheat_c as f32 - 2.0);
        let current_ok =
            |iout: f32, margin: f32| b.current_guard_a <= 0.0 || iout <= b.current_guard_a - margin;
        let elapsed = now.saturating_sub(ao.start_us);
        let minutes = elapsed / MIN;

        if ao.probing {
            if elapsed >= PROBE_US {
                self.finish_probe(h, &b, guard_c, now);
                return;
            }
            self.set_status(format!(
                "trying {mhz}/{mv} ({minutes} of {} min)",
                PROBE_US / MIN
            ));
            return;
        }

        let next = step_index(b.steps, mhz).map_or(0, |i| i + 1);
        if next >= b.steps.len().min(MAX_STEPS) {
            if elapsed >= STABLE_US {
                ao.restart_window(now, false);
            }
            self.set_status(format!("{mhz}/{mv}: highest step"));
            return;
        }
        if elapsed < STABLE_US {
            self.set_status(format!(
                "{mhz}/{mv}: watching ({minutes} of {} min)",
                STABLE_US / MIN
            ));
            return;
        }
        let blocked = now < ao.blocked_until_us[next];
        let room = ao.filled()
            && current_ok(ao.iout_max, UP_CURRENT_MARGIN_A)
            && ao.temp_max <= guard_c - UP_TEMP_MARGIN_C
            && ao.vr_max <= UP_VR_MAX_C;
        if blocked || !room {
            log!(
                Info,
                TAG,
                "auto-optimize: staying at {mhz} MHz / {mv} mV ({}; iout max {} A, chip max {} C, vr max {} C)",
                if blocked {
                    "next step on hold"
                } else if ao.filled() {
                    "no headroom"
                } else {
                    "no hashrate"
                },
                f2(ao.iout_max),
                f1(ao.temp_max),
                f1(ao.vr_max)
            );
            ao.restart_window(now, false);
            return;
        }
        ao.baseline = ao.mean();
        ao.prev = (mhz, mv);
        ao.probe_idx = next;
        ao.probing = true;
        let s = b.steps[next];
        log!(
            Info,
            TAG,
            "auto-optimize: trying {} MHz / {} mV (now {} GH/s, iout max {} A, chip max {} C)",
            s.mhz,
            s.mv,
            fixed(ao.baseline as f64, 0),
            f2(ao.iout_max),
            f1(ao.temp_max)
        );
        ao.last = (s.mhz, s.mv);
        ao.restart_window(now, true);
        h.save_setting(s.mhz, s.mv);
    }

    /// The probe's time is over: keep the step or go back.
    fn finish_probe(&mut self, h: &mut impl Hooks, b: &BoardState, guard_c: f32, now: u64) {
        let ao = &mut self.ao;
        if !ao.filled() {
            // no reliable hashrate (pool outage?): measure again
            ao.restart_window(now, false);
            return;
        }
        let mean = ao.mean();
        // half of the gain expected from the frequency
        let gain = b.mhz as f32 / ao.prev.0.max(1) as f32 - 1.0;
        let need = ao.baseline * (1.0 + 0.5 * gain);
        let current_ok =
            b.current_guard_a <= 0.0 || ao.iout_max <= b.current_guard_a - KEEP_CURRENT_MARGIN_A;
        let ok = mean >= need && current_ok && ao.temp_max <= guard_c - KEEP_TEMP_MARGIN_C;
        let (mhz, mv) = (b.mhz, b.mv);
        if ok {
            ao.fails[ao.probe_idx] = 0;
            log!(
                Info,
                TAG,
                "auto-optimize: keeping {mhz} MHz / {mv} mV: {} GH/s (before {}), iout max {} A, chip max {} C",
                fixed(mean as f64, 0),
                fixed(ao.baseline as f64, 0),
                f2(ao.iout_max),
                f1(ao.temp_max)
            );
        } else {
            let hours = ao.fail(Some(ao.probe_idx), now);
            log!(
                Warn,
                TAG,
                "auto-optimize: back to {} MHz / {} mV: {} GH/s (needed {}), iout max {} A, chip max {} C - not trying {mhz} MHz for {hours} h",
                ao.prev.0,
                ao.prev.1,
                fixed(mean as f64, 0),
                fixed(need as f64, 0),
                f2(ao.iout_max),
                f1(ao.temp_max)
            );
            ao.last = ao.prev;
            h.save_setting(ao.prev.0, ao.prev.1);
        }
        ao.probing = false;
        ao.restart_window(now, true);
    }

    fn set_status(&mut self, s: String) {
        if s != self.status {
            self.status = s;
        }
    }
}

/// The log after a reset: it only counts across the restarts of this
/// firmware (`cold`: power on, brown-out or an unknown reset).
pub fn trip_log_at_boot(l: TripLog, cold: bool) -> TripLog {
    if cold || l.magic != TRIP_MAGIC {
        return TripLog {
            magic: TRIP_MAGIC,
            ..Default::default()
        };
    }
    if l.count > 0 {
        log!(
            Warn,
            TAG,
            "regulator shut down {} time(s) in the last {} min",
            l.count,
            l.elapsed_base_us / MIN as i64
        );
    }
    l
}

#[cfg(test)]
mod tests {
    use super::*;
    use core::ffi::c_int;

    use crate::board::profile::{profile, BoardId, Detect, Profile};

    /// A Gaia: hashrate, current and temperature follow the setting.
    struct Sim {
        p: Profile,
        mhz: u16,
        mv: u16,
        now: u64,
        optimizer: bool,
        running: bool,
        tripped: u16,
        log: TripLog,
        fault: Option<u32>,
        restarts: Vec<bool>,
        /// the highest frequency that still brings more hashrate
        good_mhz: u16,
        /// the regulator latches off above it
        trip_mhz: u16,
        /// chip temperature at 360 MHz, 0.15 C per MHz
        base_temp: f32,
        amps_360: f32,
        pool_down: bool,
        saves: Vec<(u16, u16)>,
    }

    impl Sim {
        fn new(id: BoardId) -> Sim {
            let p = profile(id, &Detect::default());
            Sim {
                mhz: p.default_frequency as u16,
                mv: p.default_voltage_mv as u16,
                p,
                now: 5 * SEC,
                optimizer: false,
                running: true,
                tripped: 0,
                log: TripLog::default(),
                fault: None,
                restarts: vec![],
                good_mhz: 1000,
                trip_mhz: 1000,
                base_temp: 55.0,
                amps_360: 24.0,
                pool_down: false,
                saves: vec![],
            }
        }

        fn readings(&self) -> Readings {
            let over = self.mhz as f32 - 360.0;
            let latched = self.mhz > self.trip_mhz;
            Readings {
                vout: if latched {
                    0.0
                } else {
                    self.mv as f32 / 1000.0
                },
                iout: self.amps_360 + over * 0.07,
                chip_temp: self.base_temp + over * 0.15,
                vr_temp: 70.0,
            }
        }

        fn run(&mut self, g: &mut Guard, secs: u64) {
            for _ in 0..secs / 2 {
                self.now += 2 * SEC;
                let r = self.readings();
                g.cycle(self, &r);
            }
        }

        /// The restart: a new guard, the time starts again.
        fn reboot(&mut self) -> Guard {
            self.log.elapsed_base_us += self.now as i64;
            self.log = trip_log_at_boot(self.log, false);
            self.now = 10 * SEC;
            self.fault = None;
            Guard::default()
        }
    }

    impl Hooks for Sim {
        fn board(&mut self) -> BoardState {
            BoardState {
                current_guard_a: self.p.current_guard_a,
                temp_guard_margin_c: self.p.temp_guard_margin_c,
                steps: self.p.tune_steps,
                frequencies: self.p.frequencies,
                mhz: self.mhz,
                mv: self.mv,
                has_hash_counter: true,
                overheat_c: 70,
                running: self.running && self.fault.is_none(),
            }
        }
        fn now_us(&mut self) -> u64 {
            self.now
        }
        fn hashrate(&mut self) -> f32 {
            if self.pool_down {
                0.0
            } else {
                self.mhz.min(self.good_mhz) as f32 * 6.9
            }
        }
        fn guard_voltage_mv(&mut self, mhz: u16) -> u16 {
            self.p.guard_voltage_mv(mhz as c_int) as u16
        }
        fn save_setting(&mut self, mhz: u16, mv: u16) {
            self.saves.push((mhz, mv));
            (self.mhz, self.mv) = (mhz, mv);
        }
        fn optimizer_on(&mut self) -> bool {
            self.optimizer
        }
        fn tripped_mhz(&mut self) -> u16 {
            self.tripped
        }
        fn set_tripped_mhz(&mut self, mhz: u16) {
            self.tripped = mhz;
        }
        fn trip_log(&mut self) -> TripLog {
            self.log
        }
        fn set_trip_log(&mut self, l: TripLog) {
            self.log = l;
        }
        fn set_current_fault(&mut self, status: u32) {
            self.fault = Some(status);
        }
        fn restart(&mut self, saved: bool) {
            self.restarts.push(saved);
        }
    }

    #[test]
    fn regulator_shutdowns_restart_and_then_step_down() {
        let mut s = Sim::new(BoardId::NerdAxeGaiaPro);
        s.trip_mhz = 430;
        let mut g = Guard::default();
        // one sample is no shutdown
        s.run(&mut g, 2);
        assert!(s.restarts.is_empty());
        s.run(&mut g, 2);
        assert_eq!((s.fault, s.restarts.as_slice()), (Some(440), &[false][..]));
        assert!(s.saves.is_empty());
        g = s.reboot();
        s.run(&mut g, 4);
        assert_eq!(s.restarts, [false, false]);
        g = s.reboot();
        s.run(&mut g, 4);
        // the third within the hour: 420 MHz with its voltage
        assert_eq!(s.restarts, [false, false, true]);
        assert_eq!(s.saves, [(420, 1000)]);
        g = s.reboot();
        s.run(&mut g, 60);
        assert_eq!((s.log.count, s.restarts.len()), (0, 3));
    }

    #[test]
    fn shutdowns_hours_apart_keep_the_frequency() {
        let mut s = Sim::new(BoardId::NerdAxeGaiaPro);
        for _ in 0..6 {
            let mut g = s.reboot();
            s.trip_mhz = 1000;
            s.run(&mut g, 2 * 3600);
            s.trip_mhz = 430;
            s.run(&mut g, 4);
            assert_eq!(s.log.count, 1);
        }
        assert!(s.saves.is_empty() && s.restarts.iter().all(|saved| !saved));
    }

    #[test]
    fn a_cold_start_forgets_the_shutdowns() {
        let l = TripLog {
            magic: TRIP_MAGIC,
            count: 2,
            elapsed_base_us: 5,
        };
        assert_eq!(trip_log_at_boot(l, false), l);
        assert_eq!(trip_log_at_boot(l, true).count, 0);
        // random RTC memory after power on
        assert_eq!(trip_log_at_boot(TripLog { magic: 1, ..l }, false).count, 0);
    }

    #[test]
    fn off_on_purpose_is_no_shutdown() {
        let mut s = Sim::new(BoardId::NerdAxeGaia);
        s.trip_mhz = 0;
        s.running = false;
        s.run(&mut Guard::default(), 600);
        assert!(s.restarts.is_empty() && s.fault.is_none());
        // boards without the guard are left alone
        let mut s = Sim::new(BoardId::NerdQAxePlus2);
        s.trip_mhz = 0;
        s.base_temp = 90.0;
        s.run(&mut Guard::default(), 600);
        assert!(s.restarts.is_empty() && s.saves.is_empty());
    }

    #[test]
    fn at_the_lowest_frequency_it_stays_off() {
        let mut s = Sim::new(BoardId::NerdAxeGaia);
        s.mhz = 300;
        s.trip_mhz = 0;
        for _ in 0..3 {
            let mut g = s.reboot();
            s.run(&mut g, 10);
        }
        // two restarts, then the message stays
        assert_eq!((s.restarts.len(), s.fault), (2, Some(300)));
    }

    #[test]
    fn a_hot_chip_steps_down_slowly() {
        let mut s = Sim::new(BoardId::NerdAxeGaia);
        // 68.5 C at 360 MHz: above 70 - 2
        s.base_temp = 68.5;
        let mut g = Guard::default();
        s.run(&mut g, 8);
        assert!(s.saves.is_empty());
        s.run(&mut g, 60);
        // 350 MHz: 67 C, enough
        assert_eq!(s.saves, [(350, 940)]);
        // still too hot after two minutes: the next one
        s.base_temp = 71.5;
        s.run(&mut g, 100);
        assert_eq!(s.mhz, 340);
    }

    #[test]
    fn the_optimizer_climbs_while_it_pays() {
        let mut s = Sim::new(BoardId::NerdAxeGaia);
        s.optimizer = true;
        s.good_mhz = 380;
        let mut g = Guard::default();
        s.run(&mut g, 10 * 60);
        assert!(g.status().starts_with("360/940: watching ("));
        s.run(&mut g, 12 * 60);
        assert_eq!(s.saves, [(380, 940)]);
        assert!(g.status().starts_with("trying 380/940 ("), "{}", g.status());
        s.run(&mut g, 60 * 60);
        // 400 MHz brought nothing: back, and on hold for 6 h
        assert_eq!(s.saves, [(380, 940), (400, 960), (380, 940)]);
        s.run(&mut g, 5 * 3600);
        assert_eq!(s.saves.len(), 3);
        s.run(&mut g, 2 * 3600);
        assert_eq!(s.saves[3..], [(400, 960), (380, 940)]);
        // then 12 h
        s.run(&mut g, 10 * 3600);
        assert_eq!(s.saves.len(), 5);
        s.run(&mut g, 3 * 3600);
        assert_eq!(s.saves[5..], [(400, 960), (380, 940)]);
        // switched off: stays
        s.optimizer = false;
        s.run(&mut g, 10);
        assert_eq!((g.status(), s.mhz), ("off", 380));
    }

    #[test]
    fn the_optimizer_respects_current_heat_and_a_missing_pool() {
        for limit in 0..3 {
            let mut s = Sim::new(BoardId::NerdAxeGaia);
            s.optimizer = true;
            match limit {
                0 => s.amps_360 = 29.6,
                1 => s.base_temp = 65.5,
                _ => s.pool_down = true,
            }
            s.run(&mut Guard::default(), 4 * 3600);
            assert!(s.saves.is_empty(), "{limit}: {:?}", s.saves);
        }
    }

    #[test]
    fn a_step_that_trips_is_left_for_a_day() {
        let mut s = Sim::new(BoardId::NerdAxeGaia);
        s.optimizer = true;
        s.trip_mhz = 370;
        let mut g = Guard::default();
        s.run(&mut g, 22 * 60);
        // tried 380, latched off: down at once, no retry
        assert_eq!(s.saves, [(380, 940), (360, 940)]);
        assert_eq!((s.restarts.as_slice(), s.tripped), (&[true][..], 380));
        g = s.reboot();
        s.run(&mut g, 23 * 3600);
        assert_eq!((s.tripped, s.saves.len()), (0, 2));
        s.run(&mut g, 2 * 3600);
        assert!(s.saves.len() > 2);
    }

    #[test]
    fn a_pause_starts_the_window_again() {
        let mut s = Sim::new(BoardId::NerdAxeGaia);
        s.optimizer = true;
        let mut g = Guard::default();
        s.run(&mut g, 19 * 60);
        s.running = false;
        s.run(&mut g, 60);
        assert_eq!(g.status(), "paused");
        s.running = true;
        s.run(&mut g, 19 * 60);
        assert!(s.saves.is_empty());
    }

    #[test]
    fn unsupported_boards_say_so() {
        let mut s = Sim::new(BoardId::NexusS1);
        s.optimizer = true;
        let mut g = Guard::default();
        s.run(&mut g, 4);
        assert_eq!(g.status(), "unsupported");
    }
}
