// SPDX-License-Identifier: AGPL-3.0-only
use adblock::{resources::{PermissionMask, Resource}, lists::{ParseOptions, RuleTypes}, Engine, FilterSet};
use std::{env, fs, io::Read, path::{Path, PathBuf}};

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
    let out = PathBuf::from(env::var_os("OUT_DIR").unwrap());
    fs::write(out.join("network.dat"), bytes).unwrap();
    compile_document_profile(&out);
}

fn bounded_file(path: &Path, limit: usize) -> Vec<u8> {
    println!("cargo:rerun-if-changed={}", path.display());
    let mut bytes = Vec::new();
    fs::File::open(path).expect("open pinned document profile input")
        .take((limit + 1) as u64).read_to_end(&mut bytes).expect("read document profile input");
    assert!(!bytes.is_empty() && bytes.len() <= limit, "document profile input outside size limit");
    bytes
}

// This is an opt-in build input for reviewed, preprocessed, pinned local assets.
// No runtime fetching, no implicit permission elevation and no change to network matching.
fn compile_document_profile(out: &Path) {
    println!("cargo:rerun-if-env-changed=ARMIX_BRAVE_DOCUMENT_PROFILE");
    let (rules, resources) = if let Some(manifest) = env::var_os("ARMIX_BRAVE_DOCUMENT_PROFILE") {
        let manifest = PathBuf::from(manifest);
        let root = manifest.parent().expect("profile directory");
        let manifest_data = bounded_file(&manifest, 64 * 1024);
        let manifest: serde_json::Value = serde_json::from_slice(&manifest_data).expect("document manifest JSON");
        assert_eq!(manifest["schema"].as_u64(), Some(1), "unsupported document profile");
        let relative = |filename: &serde_json::Value| {
            let name = filename.as_str().expect("profile input filename");
            assert!(!name.is_empty() && name.len() <= 120 && name != "." && name != ".."
                && name.bytes().all(|b| b.is_ascii_alphanumeric() || b"_-.".contains(&b)),
                "invalid profile input filename");
            root.join(name)
        };
        let resources = bounded_file(&relative(&manifest["resources"]), 8 * 1024 * 1024);
        let parsed: Vec<Resource> = serde_json::from_slice(&resources).expect("upstream resources schema");
        assert!(!parsed.is_empty() && parsed.len() <= 8192, "invalid upstream resource count");
        let lists = manifest["lists"].as_array().expect("missing component lists");
        assert!(!lists.is_empty() && lists.len() <= 32, "invalid component count");
        let mut seen = std::collections::HashSet::new();
        let mut total = 0;
        let mut set = FilterSet::new(false);
        for list in lists {
            let file = relative(&list["file"]);
            assert!(seen.insert(file.clone()), "duplicate document component");
            let mask = list["permission_mask"].as_u64().and_then(|n| u8::try_from(n).ok())
                .expect("each component must specify its reviewed permission mask");
            let rules = bounded_file(&file, 4 * 1024 * 1024);
            total += rules.len();
            assert!(total <= 16 * 1024 * 1024, "combined rules exceed limit");
            set.add_filter_list(String::from_utf8(rules).expect("UTF-8 rules"), ParseOptions {
                rule_types: RuleTypes::All, permissions: PermissionMask::from_bits(mask), ..Default::default()
            });
        }
        (Engine::new_with_filter_set(set).serialize(), resources)
    } else {
        (Vec::new(), Vec::new())
    };
    fs::write(out.join("document.dat"), rules).unwrap();
    fs::write(out.join("document-resources.json"), resources).unwrap();
}
