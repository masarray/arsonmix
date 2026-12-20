// SPDX-License-Identifier: AGPL-3.0-only
use adblock::{resources::Resource, Engine};
use std::{panic::{catch_unwind, AssertUnwindSafe}, slice, str, sync::OnceLock, thread};

const DATA: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/document.dat"));
const RESOURCES: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/document-resources.json"));
const MAX_PAYLOAD: usize = 256 * 1024;
static ENGINE: OnceLock<Option<Engine>> = OnceLock::new();
static START: std::sync::Once = std::sync::Once::new();

pub(crate) fn begin() {
    if DATA.is_empty() { return; }
    START.call_once(|| {
        if thread::Builder::new().name("browser-document-filter".into()).spawn(|| {
            let mut engine = Engine::default();
            let loaded = catch_unwind(AssertUnwindSafe(|| {
                engine.deserialize(DATA).ok()?;
                let resources: Vec<Resource> = serde_json::from_slice(RESOURCES).ok()?;
                engine.use_resources(resources);
                Some(())
            })).ok().flatten().is_some();
            let _ = ENGINE.set(loaded.then_some(engine));
        }).is_err() {
            let _ = ENGINE.set(None);
        }
    });
}

#[no_mangle]
pub extern "C" fn armix_ad_filter_document_ready() -> i32 {
    i32::from(matches!(ENGINE.get(), Some(Some(_))))
}

fn select(engine: &Engine, url: &str) -> Option<Vec<u8>> {
    let (scheme, rest) = url.split_once("://")?;
    if !(scheme == "https" || scheme == "http") || rest.is_empty()
        || url.bytes().any(|byte| byte <= 32 || byte == 127)
        || !adblock::request::Request::new(url, url, "document", "GET").is_ok_and(|request| !request.hostname.is_empty()) {
        return None;
    }
    let r = engine.url_cosmetic_resources(url);
    let sorted = |set: std::collections::HashSet<String>| {
        let mut values: Vec<_> = set.into_iter().collect();
        values.sort_unstable();
        values
    };
    // No generic-selector query or procedural interpreter is performed here.
    let payload = serde_json::to_vec(&serde_json::json!({
        "hide_selectors": sorted(r.hide_selectors),
        "procedural_actions": sorted(r.procedural_actions),
        "exceptions": sorted(r.exceptions),
        "scriptlets": r.injected_script,
        "generichide": r.generichide,
    })).ok()?;
    (payload.len() <= MAX_PAYLOAD).then_some(payload)
}

/// Browser-control-only. No content is generated for a disabled profile.
/// Returns byte count, or 0 if disabled, unavailable, invalid or insufficient capacity.
/// The input and output buffers must be valid and disjoint for their stated lengths.
/// The result is UTF-8 JSON, not a NUL-terminated string.
#[no_mangle]
pub unsafe extern "C" fn armix_ad_filter_document(
    enabled: i32, url: *const u8, len: usize, out: *mut u8, cap: usize,
) -> usize {
    if enabled != 1 || url.is_null() || out.is_null() || !(1..=4096).contains(&len) || cap == 0 {
        return 0;
    }
    let Some(Some(engine)) = ENGINE.get() else { return 0; };
    catch_unwind(AssertUnwindSafe(|| {
        let Ok(url) = str::from_utf8(slice::from_raw_parts(url, len)) else { return 0; };
        let Some(data) = select(engine, url) else { return 0; };
        if data.len() > cap { return 0; }
        std::ptr::copy_nonoverlapping(data.as_ptr(), out, data.len());
        data.len()
    })).unwrap_or(0)
}

#[cfg(test)]
mod tests {
    use super::*;
    use adblock::{lists::ParseOptions, resources::{MimeType, PermissionMask, ResourceType}, FilterSet};

    #[test]
    fn upstream_filters_remain_host_scoped_and_require_list_permissions() {
        let mut rules = FilterSet::new(false);
        rules.add_filter_list("trusted.example##.sponsor\ntrusted.example##+js(armix-test)\n".to_owned(),
            ParseOptions { permissions: PermissionMask::from_bits(1), ..Default::default() });
        rules.add_filter_list("foreign.example##+js(armix-test)\nforeign.example##.own\n".to_owned(),
            ParseOptions::default());
        let mut engine = Engine::new_with_filter_set(rules);
        engine.use_resources([Resource {
            name: "armix-test.js".into(), aliases: vec![],
            kind: ResourceType::Mime(MimeType::ApplicationJavascript),
            content: "ZnVuY3Rpb24gZml4dHVyZSgpIHsgLyogVFJVU1RFRF9NQVJLICovIH0=".into(),
            dependencies: vec![], permission: PermissionMask::from_bits(1),
        }]);
        let get = |host| serde_json::from_slice::<serde_json::Value>(&select(&engine, host).unwrap()).unwrap();
        let trusted = get("https://trusted.example/watch");
        assert_eq!(trusted["hide_selectors"][0], ".sponsor");
        assert!(trusted["scriptlets"].as_str().unwrap().contains("TRUSTED_MARK"));
        let foreign = get("https://foreign.example/watch");
        assert_eq!(foreign["hide_selectors"][0], ".own");
        assert!(foreign["scriptlets"].as_str().unwrap().is_empty());
        assert!(select(&engine, "file:///local.html").is_none());
        assert!(select(&engine, "https://").is_none());
    }

    #[test]
    fn compiled_profile_is_loaded_and_returned_through_the_boundary() {
        if DATA.is_empty() { return; }
        begin();
        for _ in 0..400 {
            if ENGINE.get().is_some() { break; }
            thread::sleep(std::time::Duration::from_millis(5));
        }
        assert!(matches!(ENGINE.get(), Some(Some(_))));
        // Only assert the synthetic expected domain for the CI fixture profile.
        if std::env::var("ARMIX_BRAVE_DOCUMENT_FIXTURE").as_deref() != Ok("1") { return; }
        let url = b"https://profile-fixture.example/";
        let mut output = [0; 4096];
        let call = |out: &mut [u8]| unsafe {
            armix_ad_filter_document(1, url.as_ptr(), url.len(), out.as_mut_ptr(), out.len())
        };
        assert_eq!(call(&mut output[..1]), 0);
        let n = call(&mut output);
        assert!(n > 0);
        let payload: serde_json::Value = serde_json::from_slice(&output[..n]).unwrap();
        assert_eq!(payload["hide_selectors"][0], ".test-sponsor");
    }

    #[test]
    fn off_never_writes_to_caller() {
        let mut output = [42; 128];
        let url = b"https://trusted.example/";
        assert_eq!(unsafe { armix_ad_filter_document(0, url.as_ptr(), url.len(), output.as_mut_ptr(), output.len()) }, 0);
        assert_eq!(output, [42; 128]);
    }
}
