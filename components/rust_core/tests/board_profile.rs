//! Golden tests of the board profiles (rust_core::board::profile): every
//! field (strings and lists by content) for every board and detection,
//! against the outputs of the former board constructors
//! (tests/golden/board_profile.txt, recorded by the differential tests).

use std::ffi::CStr;

use rust_core::board::profile::{profile, BoardId, Detect, Profile};

mod golden;
use golden::Rec;

fn s(p: &CStr) -> String {
    p.to_str().unwrap().to_owned()
}

/// the fields as comparable text (pointers resolved)
fn fields(p: &Profile) -> Vec<(&'static str, String)> {
    vec![
        ("device_model", s(p.device_model)),
        ("display_name", s(p.display_name)),
        ("mining_agent", s(p.mining_agent)),
        ("version", p.version.to_string()),
        ("asic_model", s(p.asic_model)),
        ("asic_count", p.asic_count.to_string()),
        ("job_interval_ms", p.job_interval_ms.to_string()),
        ("frequencies", format!("{:?}", p.frequencies)),
        ("voltages", format!("{:?}", p.voltages)),
        ("default_frequency", p.default_frequency.to_string()),
        ("default_voltage_mv", p.default_voltage_mv.to_string()),
        ("abs_max_frequency", p.abs_max_frequency.to_string()),
        ("abs_min_voltage_mv", p.abs_min_voltage_mv.to_string()),
        ("abs_max_voltage_mv", p.abs_max_voltage_mv.to_string()),
        ("eco_frequency", p.eco_frequency.to_string()),
        ("eco_voltage_mv", p.eco_voltage_mv.to_string()),
        ("init_voltage_mv", p.init_voltage_mv.to_string()),
        ("num_phases", p.num_phases.to_string()),
        ("imax", p.imax.to_string()),
        ("ifault", p.ifault.to_bits().to_string()),
        ("fan_invert_polarity", p.fan_invert_polarity.to_string()),
        ("fan_perc", p.fan_perc.to_bits().to_string()),
        ("flip_screen", p.flip_screen.to_string()),
        ("num_temp_sensors", p.num_temp_sensors.to_string()),
        ("vr_max_temp", p.vr_max_temp.to_bits().to_string()),
        ("pid", format!("{:?}", p.pid)),
        ("fan_mode0", p.fan_mode0.to_string()),
        ("num_fans", p.num_fans.to_string()),
        ("fan_label0", s(p.fan_labels[0])),
        ("fan_label1", s(p.fan_labels[1])),
        ("max_pin", p.max_pin.to_bits().to_string()),
        ("min_pin", p.min_pin.to_bits().to_string()),
        ("max_vin", p.max_vin.to_bits().to_string()),
        ("min_vin", p.min_vin.to_bits().to_string()),
        ("min_current_a", p.min_current_a.to_bits().to_string()),
        ("max_current_a", p.max_current_a.to_bits().to_string()),
        ("max_difficulty", p.max_difficulty.to_string()),
        ("min_difficulty", p.min_difficulty.to_string()),
        (
            "min_difficulty_dual_pool",
            p.min_difficulty_dual_pool.to_string(),
        ),
        ("swarm_color", s(p.swarm_color)),
        ("default_theme", s(p.default_theme)),
        ("vr_frequency", p.vr_frequency.to_string()),
        ("has_hash_counter", p.has_hash_counter.to_string()),
        ("tps53667", p.tps53667.to_string()),
        ("current_guard_a", p.current_guard_a.to_bits().to_string()),
        (
            "temp_guard_margin_c",
            p.temp_guard_margin_c.to_bits().to_string(),
        ),
        ("tune_steps", format!("{:?}", p.tune_steps)),
    ]
}

#[test]
fn profiles_match_the_former_constructors() {
    let mut rec = Rec::new("board_profile", "profiles_match_the_former_constructors");
    for b in 0..15 {
        let id = BoardId::from_int(b).unwrap();
        for (tps67, six) in [(false, false), (true, false), (false, true), (true, true)] {
            let p = profile(
                id,
                &Detect {
                    tps53667: tps67,
                    six_phase: six,
                },
            );
            let mut out = format!("{id:?} tps53667={tps67} six_phase={six}");
            for (k, v) in fields(&p) {
                out += &format!("\n{k} {v}");
            }
            rec.add(out);
        }
    }
    rec.finish();
}

/// The board numbers of the C API (`board_profile()`): 11 is the Q1373,
/// 12 to 14 the OSM boards, outside none.
#[test]
fn board_numbers() {
    let p = profile(BoardId::from_int(11).unwrap(), &Detect::default());
    assert_eq!(s(p.device_model), "Q1373");
    for b in [-1, 15, 1000] {
        assert!(BoardId::from_int(b).is_none());
    }
}

/// OSM: what the flasher, the update page and the safety of the Nexus
/// depend on.
#[test]
fn osm_boards() {
    let p = |b| profile(BoardId::from_int(b).unwrap(), &Detect::default());
    let (gaia, pro, s2, s1) = (p(2), p(12), p(13), p(14));
    assert_eq!(s(pro.device_model), "NerdAxeGaiaPro");
    assert_eq!(s(pro.asic_model), "BM1373");
    assert_eq!((pro.default_frequency, pro.default_voltage_mv), (440, 1020));
    assert_eq!(
        (gaia.default_frequency, gaia.default_voltage_mv),
        (360, 940)
    );
    assert_eq!(gaia.guard_voltage_mv(340), 940);
    assert_eq!(pro.guard_voltage_mv(440), 1020);
    assert_eq!(p(3).guard_voltage_mv(440), 0);
    assert_eq!(
        (s(s2.device_model), s2.asic_count),
        ("Nexus S1-2".into(), 2)
    );
    assert_eq!(
        (s(s1.device_model), s1.asic_count),
        ("Nexus S1-1".into(), 1)
    );
    for n in [&s1, &s2] {
        // per chip, also for two chips in series
        assert_eq!((n.abs_min_voltage_mv, n.abs_max_voltage_mv), (900, 1300));
        assert!(n.voltages.iter().all(|v| (900..=1300).contains(v)));
        assert!(n.init_voltage_mv <= n.abs_max_voltage_mv);
        assert!(n.tune_steps.is_empty());
    }
    // every board: the factory settings can be picked in the web UI, dark
    for b in 0..15 {
        let p = p(b);
        assert!(
            p.frequencies.contains(&(p.default_frequency as u32)),
            "{:?}",
            p.device_model
        );
        assert!(p.voltages.contains(&(p.default_voltage_mv as u32)));
        assert_eq!(s(p.default_theme), "dark");
        for t in p.tune_steps {
            assert!(p.frequencies.contains(&(t.mhz as u32)));
            assert!(p.voltages.contains(&(t.mv as u32)));
        }
    }
}
