// SPDX-License-Identifier: AGPL-3.0-only
use adblock::{resources::{PermissionMask, Resource}, lists::{ParseOptions, RuleTypes}, Engine, FilterSet};
use std::{env, fs, path::{Path, PathBuf}, process::Command};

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

// Compile the bytes returned by the verifier, never reopen source files after verification.
fn read_verified_profile(manifest: &Path) -> serde_json::Value {
    let root = env::var_os("CARGO_MANIFEST_DIR").expect("crate directory");
    let verifier = PathBuf::from(root).join("verify_document_profile.py");
    let expected = env::var_os("ARMIX_BRAVE_DOCUMENT_PROFILE_SHA256").expect("reviewed manifest SHA-256");
    let python = env::var_os("ARMIX_BRAVE_PROFILE_PYTHON").unwrap_or_else(|| {
        if cfg!(windows) { "python".into() } else { "python3".into() }
    });
    let output = Command::new(python).arg(&verifier).arg(manifest).arg(expected)
        .output().expect("run document profile verifier");
    assert!(output.status.success(), "document profile rejected: {}", String::from_utf8_lossy(&output.stderr));
    let verified: serde_json::Value = serde_json::from_slice(&output.stdout).expect("verified profile");
    let root = manifest.parent().expect("profile directory");
    for file in verified["files"].as_array().expect("verified filenames") {
        println!("cargo:rerun-if-changed={}", root.join(file.as_str().unwrap()).display());
    }
    verified
}

fn compile_document_profile(out: &Path) {
    for name in ["ARMIX_BRAVE_DOCUMENT_PROFILE", "ARMIX_BRAVE_DOCUMENT_PROFILE_SHA256", "ARMIX_BRAVE_PROFILE_PYTHON"] {
        println!("cargo:rerun-if-env-changed={name}");
    }
    println!("cargo:rerun-if-changed=verify_document_profile.py");
    let (rules, resources) = if let Some(manifest) = env::var_os("ARMIX_BRAVE_DOCUMENT_PROFILE") {
        let manifest = PathBuf::from(manifest);
        println!("cargo:rerun-if-changed={}", manifest.display());
        let verified = read_verified_profile(&manifest);
        let resources = verified["resources"].as_str().expect("verified resource bytes").as_bytes().to_vec();
        let parsed: Vec<Resource> = serde_json::from_slice(&resources).expect("upstream resources schema");
        assert!(!parsed.is_empty() && parsed.len() <= 8192, "invalid upstream resource count");
        let mut set = FilterSet::new(false);
        for list in verified["lists"].as_array().expect("verified lists") {
            let mask = list["permission_mask"].as_u64().and_then(|n| u8::try_from(n).ok())
                .expect("verified permission mask");
            set.add_filter_list(list["text"].as_str().expect("verified rules").to_owned(), ParseOptions {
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
