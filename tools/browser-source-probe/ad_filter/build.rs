// SPDX-License-Identifier: AGPL-3.0-only
use adblock::{lists::{ParseOptions, RuleTypes}, Engine, FilterSet};
use std::{env, fs, path::PathBuf};

fn main() {
    println!("cargo:rerun-if-env-changed=ARMIX_AD_FILTER_RULES");
    let bytes = if let Some(path) = env::var_os("ARMIX_AD_FILTER_RULES") {
        let path = PathBuf::from(path);
        println!("cargo:rerun-if-changed={}", path.display());
        let rules = fs::read_to_string(path).expect("read pinned EasyList snapshot");
        assert!((1_000..=4_000_000).contains(&rules.len()), "invalid rule list size");
        let mut set = FilterSet::new(false);
        set.add_filter_list(rules, ParseOptions {
            rule_types: RuleTypes::NetworkOnly, ..Default::default()
        });
        Engine::new_with_filter_set(set).serialize()
    } else {
        Vec::new() // fixture-only build; no advertised product capability
    };
    fs::write(PathBuf::from(env::var_os("OUT_DIR").unwrap()).join("network.dat"), bytes).unwrap();
}
