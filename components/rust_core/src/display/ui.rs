//! OSM: the pages of the display. They are painted in C++
//! (`main/displays/osm`: `osm_ui.h` is the interface, `tools/display_sim`
//! renders the same code on a computer); this module collects their values
//! from the Rust modules and makes the QR codes. The display driver
//! (`display/driver.rs`: panel, LVGL task, state machine, buttons) owns the
//! [`Ui`] under its LVGL lock and loads the pages it gets from here.

use core::ffi::{c_int, CStr};

use crate::display::lvgl::Lvgl;
use crate::idf::raw;
use crate::log::log;
use qrcodegen::{QrCode, QrCodeEcc, QrSegment, Version};

pub(crate) use raw::osm_data_t as Data;

/// Donations to Open Source Miners (BTCPay).
const DONATE_URL: &str = "https://btcpay.opensourceminers.de/apps/3Vo4BjAK9GYCqQPqDKHAkQ9xHPZq/pos";

const POINTS: usize = raw::OSM_CHART_POINTS as usize;

#[derive(Clone, Copy, PartialEq, Eq)]
#[repr(u32)]
pub(crate) enum Page {
    Start = raw::osm_page_t_OSM_PAGE_START,
    Connect = raw::osm_page_t_OSM_PAGE_CONNECT,
    Portal = raw::osm_page_t_OSM_PAGE_PORTAL,
    Home = raw::osm_page_t_OSM_PAGE_HOME,
    Focus = raw::osm_page_t_OSM_PAGE_FOCUS,
    Hunt = raw::osm_page_t_OSM_PAGE_HUNT,
    Clock = raw::osm_page_t_OSM_PAGE_CLOCK,
    Network = raw::osm_page_t_OSM_PAGE_NETWORK,
    Details = raw::osm_page_t_OSM_PAGE_DETAILS,
    Otp = raw::osm_page_t_OSM_PAGE_OTP,
    Log = raw::osm_page_t_OSM_PAGE_LOG,
    Off = raw::osm_page_t_OSM_PAGE_OFF,
}

/// How a page appears.
#[derive(Clone, Copy)]
pub(crate) enum Anim {
    None,
    Fade,
    Slide,
}

#[derive(Clone, Copy)]
pub(crate) enum Net {
    Wifi,
    Eth,
    Can,
}

/// The fault page for a `system::error`.
fn fault_page(e: c_int) -> raw::osm_fault_t {
    use crate::system::error;
    match e {
        error::TEMP_FAULT => raw::osm_fault_t_OSM_FAULT_CHIP_TEMP,
        error::VREG_TEMP_FAULT => raw::osm_fault_t_OSM_FAULT_VR_TEMP,
        error::PSU_FAULT => raw::osm_fault_t_OSM_FAULT_POWER_SUPPLY,
        error::IOUT_OC_FAULT => raw::osm_fault_t_OSM_FAULT_CURRENT,
        error::VOUT_FAULT => raw::osm_fault_t_OSM_FAULT_VOLTAGE,
        error::COINBASE_VERIFY_FAULT => raw::osm_fault_t_OSM_FAULT_POOL_CHECK,
        _ => raw::osm_fault_t_OSM_FAULT_OTHER,
    }
}

/// The pages; every method needs the LVGL lock ([`Lvgl`]).
pub(crate) struct Ui {
    net: Net,
}

impl Ui {
    /// Creates the screens; the driver loads the first page.
    pub(crate) fn new(l: &Lvgl) -> Ui {
        // SAFETY: a static description, never NULL
        let version = unsafe { (*raw::esp_app_get_description()).version.as_ptr() };
        // SAFETY: lock held (token); NUL-terminated strings, copied
        let ok =
            unsafe { raw::osm_ui_create(crate::board::api::info().display_name.as_ptr(), version) };
        if !ok {
            log!(Error, c"ui", "no memory for the display pages");
        }
        let mut ui = Ui { net: Net::Wifi };
        match encode_qr(DONATE_URL, 6) {
            Some(qr) => ui.set_qr(l, Page::Connect, &qr),
            None => log!(Error, c"ui", "no donation QR code"),
        }
        ui
    }

    /// Paints `page` and shows it (in the LVGL task).
    pub(crate) fn load(&mut self, _: &Lvgl, page: Page, anim: Anim) {
        let (kind, ms) = match anim {
            Anim::None => (raw::lv_scr_load_anim_t_LV_SCR_LOAD_ANIM_NONE, 0),
            Anim::Fade => (raw::lv_scr_load_anim_t_LV_SCR_LOAD_ANIM_FADE_ON, FADE_MS),
            Anim::Slide => (raw::lv_scr_load_anim_t_LV_SCR_LOAD_ANIM_MOVE_LEFT, SLIDE_MS),
        };
        // SAFETY: lock held (token); the screens are never deleted
        unsafe {
            let scr = raw::osm_ui_page(page as c_int);
            if !scr.is_null() && scr != raw::lv_disp_get_scr_act(core::ptr::null_mut()) {
                raw::lv_scr_load_anim(scr, kind, ms, 0, false);
            }
        }
    }

    fn set_qr(&mut self, _: &Lvgl, page: Page, qr: &QrCode) {
        let n = qr.size();
        let mut modules = Vec::with_capacity((n * n) as usize);
        for y in 0..n {
            modules.extend((0..n).map(|x| qr.get_module(x, y) as u8));
        }
        // SAFETY: lock held (token); n * n bytes, copied
        unsafe { raw::osm_ui_set_qr(page as c_int, modules.as_ptr(), n) };
    }

    /// The code of the OTP page; false without one.
    pub(crate) fn set_otp_qr(&mut self, l: &Lvgl, qr: Option<&QrCode>) -> bool {
        let Some(qr) = qr else {
            log!(Error, c"ui", "No QR to draw");
            return false;
        };
        self.set_qr(l, Page::Otp, qr);
        true
    }

    /// The access point's name and the code to join it (it is open).
    pub(crate) fn set_ssid(&mut self, l: &Lvgl, ssid: &CStr) {
        // SAFETY: lock held (token); a NUL-terminated string, copied
        unsafe { raw::osm_ui_set_ssid(ssid.as_ptr()) };
        let join = format!("WIFI:T:nopass;S:{};;", ssid.to_string_lossy());
        if let Some(qr) = encode_qr(&join, 5) {
            self.set_qr(l, Page::Portal, &qr);
        }
    }

    pub(crate) fn set_status(&mut self, _: &Lvgl, text: &CStr) {
        // SAFETY: as set_ssid()
        unsafe { raw::osm_ui_set_status(text.as_ptr()) };
    }

    pub(crate) fn set_ip(&mut self, _: &Lvgl, ip: &CStr) {
        // SAFETY: as set_ssid()
        unsafe { raw::osm_ui_set_ip(ip.as_ptr()) };
    }

    pub(crate) fn set_net(&mut self, _: &Lvgl, net: Net) {
        self.net = net;
    }

    pub(crate) fn log(&mut self, _: &Lvgl, msg: &CStr) {
        // SAFETY: as set_ssid()
        unsafe { raw::osm_ui_log(msg.as_ptr()) };
    }

    pub(crate) fn update(&mut self, _: &Lvgl, d: &mut Data) {
        d.net = match self.net {
            Net::Wifi => raw::osm_net_t_OSM_NET_WIFI,
            Net::Eth => raw::osm_net_t_OSM_NET_ETH,
            Net::Can => raw::osm_net_t_OSM_NET_CAN,
        } as u8;
        // SAFETY: lock held (token); a live struct, copied
        unsafe { raw::osm_ui_update(d) };
    }

    /// Shows that the pool accepted a share.
    pub(crate) fn share(&mut self, _: &Lvgl) {
        // SAFETY: lock held (token)
        unsafe { raw::osm_ui_share() };
    }

    pub(crate) fn show_fault(&mut self, _: &Lvgl, e: c_int, code: u32) {
        use crate::system::error;
        let temp = match e {
            error::TEMP_FAULT => crate::power::mgmt::get(3),
            error::VREG_TEMP_FAULT => crate::power::mgmt::get(4),
            _ => 0.0,
        };
        // SAFETY: lock held (token); plain values
        unsafe { raw::osm_ui_fault(fault_page(e) as c_int, temp as c_int, code) };
    }

    pub(crate) fn show_paused(&mut self, _: &Lvgl) {
        // SAFETY: lock held (token); plain values
        unsafe { raw::osm_ui_fault(raw::osm_fault_t_OSM_FAULT_PAUSED as c_int, 0, 0) };
    }

    pub(crate) fn hide_fault(&mut self, _: &Lvgl) {
        // SAFETY: lock held (token)
        unsafe { raw::osm_ui_fault_hide() };
    }

    pub(crate) fn show_found_block(&mut self, _: &Lvgl) {
        let height = crate::config::get_u64(crate::pool::manager::LAST_BLOCK_HEIGHT, 0);
        // SAFETY: lock held (token); plain values
        unsafe { raw::osm_ui_block_found(height as u32) };
    }

    pub(crate) fn hide_found_block(&mut self, _: &Lvgl) {
        // SAFETY: lock held (token)
        unsafe { raw::osm_ui_block_found_hide() };
    }

    /// A box above everything: a text and a bar (0..1). In the LVGL task.
    pub(crate) fn show_box(&mut self, _: &Lvgl, text: &CStr, fraction: f32) {
        // SAFETY: lock held (token); a NUL-terminated string, copied
        unsafe { raw::osm_ui_box(text.as_ptr(), fraction) };
    }

    pub(crate) fn hide_box(&mut self, _: &Lvgl) {
        // SAFETY: lock held (token); NULL hides the box
        unsafe { raw::osm_ui_box(core::ptr::null(), 0.0) };
    }

    /// False while the screen is dark: no animations.
    pub(crate) fn run(&mut self, _: &Lvgl, on: bool) {
        // SAFETY: lock held (token)
        unsafe { raw::osm_ui_run(on) };
    }
}

pub(crate) const FADE_MS: u32 = 400;
pub(crate) const SLIDE_MS: u32 = 350;

/// `text` as a QR code of at most `max_version` (the best error correction
/// that fits the smallest one).
fn encode_qr(text: &str, max_version: u8) -> Option<QrCode> {
    QrCode::encode_segments_advanced(
        &QrSegment::make_segments(text),
        QrCodeEcc::Low,
        Version::MIN,
        Version::new(max_version),
        None,
        true,
    )
    .ok()
}

/// The local time (the zone is set in `clock.rs`); None before it is set.
fn local_time() -> Option<raw::tm> {
    if !crate::clock::is_time_synced() {
        return None;
    }
    let now = crate::clock::now() as raw::time_t;
    let mut tm = raw::tm::default();
    // SAFETY: live locals
    unsafe { raw::localtime_r(&now, &mut tm) };
    Some(tm)
}

/// All values of the pages; `pool` the pool shown in dual pool mode (0/1).
/// Without the LVGL lock.
pub(crate) fn collect(pool: c_int) -> Box<Data> {
    use crate::power::mgmt;
    let mut d = Box::<Data>::default();

    let b = crate::board::api::info();
    d.hashrate = crate::system::current_hashrate();
    let cores = crate::board::get().map_or(0, |b| b.small_core_count());
    d.hashrate_expected = b.asic_frequency as f32 * cores as f32 * b.asic_count as f32 / 1000.0;
    d.chart = [-1.0; POINTS];
    d.hashrate_1h = crate::mining::history::last_hour(&mut d.chart);

    d.power = mgmt::get(0);
    d.vin = mgmt::get(1) / 1000.0;
    d.iin = mgmt::get(2) / 1000.0;
    d.chip_temp = mgmt::get(3);
    d.vr_temp = mgmt::get(4);
    d.chip_temp_limit = match mgmt::fan_get(0, 3) {
        0 => 90,
        t => t as i32,
    };
    d.fan_rpm = mgmt::fan_get(0, 0) as i32;
    d.fan_percent = mgmt::fan_get(0, 1) as i32;
    d.fan2_rpm = if b.num_fans > 1 {
        mgmt::fan_get(1, 0) as i32
    } else {
        -1
    };
    d.vcore_mv = (crate::board::api::board_power_value(3) * 1000.0) as i32;
    d.frequency = b.asic_frequency;
    let up = crate::util::cutil::now_us() - crate::system::start_us();
    d.uptime = (up / 1_000_000).max(0) as u32;
    d.rssi = crate::net::network::wifi_rssi();

    use crate::services::apis_fetcher as api;
    let v = api::values();
    // a CAN slave gets its jobs from the master and has no pool
    if let Some(m) = crate::pool::manager::get() {
        let s = m.summary();
        d.show_pool = true;
        d.pool_connected = m.is_connected(0) || m.is_connected(1);
        d.best_diff = s.total_best;
        d.session_diff = s.best_session;
        d.network_diff = s.network_difficulty;
        d.shares = s.accepted;
        d.blocks_found = s.total_found_blocks;
        let shown = m.display_pool(pool);
        if m.is_dual() {
            d.pool_number = shown + 1;
        }
        d.ping_ms = (m.info().pools[(shown & 1) as usize].ping_rtt + 0.5) as i32;
        let host = m.pool_host(shown);
        // the last byte stays 0
        let n = d.pool_host.len() - 1;
        for (to, from) in d.pool_host[..n].iter_mut().zip(host.as_bytes()) {
            *to = *from as _;
        }
    }
    if d.network_diff <= 0.0 {
        d.network_diff = v.net_difficulty as f64 * 1e12;
    }

    if let Some(t) = local_time() {
        d.year = t.tm_year + 1900;
        d.month = t.tm_mon + 1;
        d.day = t.tm_mday;
        d.weekday = t.tm_wday;
        d.hour = t.tm_hour;
        d.minute = t.tm_min;
        d.second = t.tm_sec;
    }

    d.btc_price = v.price_usd as _;
    d.block_height = v.block_height as _;
    d.net_hash = v.net_hash as _;
    d.blocks_to_halving = api::blocks_to_halving(v.block_height);
    d.halving_percent = api::halving_percent(v.block_height);
    d.fee_low = v.hour_fee as _;
    d.fee_medium = v.half_hour_fee as _;
    d.fee_high = v.fastest_fee as _;
    d
}
