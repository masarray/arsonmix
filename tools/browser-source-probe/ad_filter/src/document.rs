// SPDX-License-Identifier: AGPL-3.0-only
use adblock::{request::Request, resources::Resource, Engine};
use std::{panic::{catch_unwind, AssertUnwindSafe}, slice, str, sync::OnceLock, thread};

const DATA: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/document.dat"));
const RESOURCES: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/document-resources.json"));
const DEFAULT: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/standard-default.dat"));
const ADDITIONAL: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/standard-additional.dat"));
static STANDARD: OnceLock<(Engine, Engine)> = OnceLock::new();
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
                if !DEFAULT.is_empty() && !ADDITIONAL.is_empty() {
                    let mut default = Engine::default();
                    let mut additional = Engine::default();
                    default.deserialize(DEFAULT).ok()?;
                    additional.deserialize(ADDITIONAL).ok()?;
                    default.use_resources(resources.clone());
                    additional.use_resources(resources.clone());
                    let _ = STANDARD.set((default, additional));
                }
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

// Brave Standard (default first-party-blocking feature disabled) keeps
// exceptions from the default engine even when ignoring its first-party hits.
fn standard_block(default: &Engine, additional: &Engine, request: &Request) -> bool {
    let primary = default.check_network_request_subset(request, false, true);
    if request.is_third_party && primary.important {
        return primary.redirect.is_none();
    }
    let primary_match = request.is_third_party && primary.filter.is_some();
    let secondary = additional.check_network_request_subset(request, primary_match, true);
    if secondary.redirect.is_some() || (request.is_third_party && primary.redirect.is_some()) {
        return false; // the current adapter does not implement replacements
    }
    secondary.important || ((primary_match || secondary.filter.is_some())
        && primary.exception.is_none() && secondary.exception.is_none())
}

#[no_mangle]
pub extern "C" fn armix_ad_filter_standard_ready() -> i32 {
    i32::from(STANDARD.get().is_some())
}

// Runtime state reports actual classified engine readiness, never a fallback.
#[no_mangle]
pub extern "C" fn armix_ad_filter_standard_state() -> i32 {
    if DATA.is_empty() || DEFAULT.is_empty() || ADDITIONAL.is_empty() { return -1; }
    if STANDARD.get().is_some() { return 1; }
    if ENGINE.get().is_some() { return -1; }
    0
}

// Resource numbers 1/2 retain shipped ABI; 3 stays excluded (media).
fn standard_subresource_match(default: &Engine, additional: &Engine, url: &str, source: &str, kind: i32) -> bool {
    let resource = match kind {
        1 => "script", 2 => "image", 4 => "stylesheet", 5 => "font",
        6 => "xhr", 7 => "ping", _ => return false,
    };
    let web = |u: &str| u.starts_with("https://") || u.starts_with("http://");
    if !web(url) || !web(source) { return false; }
    Request::new(url, source, resource, "GET").is_ok_and(|req|
        req.source_hostname_hashes.is_some() &&
        (kind <= 2 || req.is_third_party) &&
        standard_block(default, additional, &req))
}

/// 1 cancel, 0 allow, -1 no Standard snapshot. Pointers readable for stated lengths.
#[no_mangle]
pub unsafe extern "C" fn armix_ad_filter_standard_match(
    url: *const u8, n: usize, source: *const u8, m: usize, kind: i32,
) -> i32 {
    let Some((default, additional)) = STANDARD.get() else { return -1; };
    if url.is_null() || source.is_null() || !(1..=4096).contains(&n) || !(1..=4096).contains(&m) {
        return 0;
    }
    catch_unwind(AssertUnwindSafe(|| {
        let (Ok(url), Ok(source)) = (str::from_utf8(slice::from_raw_parts(url, n)),
                                    str::from_utf8(slice::from_raw_parts(source, m))) else { return 0; };
        i32::from(standard_subresource_match(default, additional, url, source, kind))
    })).unwrap_or(0)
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
    fn standard_network_drops_default_first_party_hits_not_exceptions() {
        let default = Engine::new_with_list_text(
            "||cdn.example.org/banner.js\n@@||cdn.example.org/allow.js\n||cdn.example.org/force.js$important\n");
        let additional = Engine::new_with_list_text(
            "||cdn.example.org/extra.js\n||cdn.example.org/allow.js\n@@||cdn.example.org/banner.js$domain=friend.net\n@@||cdn.example.org/force.js");
        let block = |path: &str, source: &str| {
            let request = Request::new(&format!("https://cdn.example.org/{path}"), source, "script", "GET").unwrap();
            standard_block(&default, &additional, &request)
        };
        assert!(!block("banner.js", "https://example.org/"));
        assert!(block("banner.js", "https://outside.net/"));
        assert!(!block("banner.js", "https://friend.net/"));
        assert!(block("extra.js", "https://example.org/"));
        assert!(!block("allow.js", "https://example.org/"));
        assert!(!block("allow.js", "https://outside.net/"));
        assert!(!block("force.js", "https://example.org/"));
        assert!(block("force.js", "https://outside.net/"));
    }

    #[test]
    fn standard_extra_classes_are_third_party_get_only_and_preserve_exceptions() {
        let mut default = Engine::new_with_list_text(
            "||ads.example.org/ads.css$stylesheet\n||ads.example.org/ad.woff2$font\n||ads.example.org/ad-data$xmlhttprequest\n||ads.example.org/beacon$ping\n@@||ads.example.org/allowed-data$xmlhttprequest\n||media.example.org/content.m4s$media\n||ads.example.org/redirect-data$xmlhttprequest,redirect=armix-noop.js\n");
        default.use_resources([Resource { name: "armix-noop.js".into(), aliases: vec![], kind: ResourceType::Mime(MimeType::ApplicationJavascript), content: "Lyogbm9vcCAqLw==".into(), dependencies: vec![], permission: PermissionMask::from_bits(0) }]);
        let additional = Engine::new_with_list_text(
            "||ads.example.org/allowed-data$xmlhttprequest\n||ads.example.org/explicit-1p$xmlhttprequest\n");
        let source = "https://music.example.net/watch";
        let redirect_req=Request::new("https://ads.example.org/redirect-data",source,"xhr","GET").unwrap();
        assert!(default.check_network_request(&redirect_req).redirect.is_some());
        let matched = |path: &str, kind, site| standard_subresource_match(
            &default, &additional, &format!("https://ads.example.org/{path}"), site, kind);
        assert!(matched("ads.css", 4, source));
        assert!(matched("ad.woff2", 5, source));
        assert!(matched("ad-data", 6, source));
        assert!(matched("beacon", 7, source));
        assert!(!matched("ad-data", 1, source));
        assert!(!matched("allowed-data", 6, source));
        assert!(!matched("redirect-data",6,source));
        assert!(!matched("unmatched",6,source));
        assert!(!matched("explicit-1p", 6, "https://ads.example.org/watch"));
        assert!(!matched("explicit-1p", 6, "https://sub.ads.example.org/watch"));
        assert!(!matched("ad-data", 6, ""));
        assert!(!matched("ad-data", 6, "about:blank"));
        assert!(!standard_subresource_match(&default, &additional,
            "https://media.example.org/content.m4s", source, 3));
        assert!(!standard_subresource_match(&default, &additional,
            "https://media.example.org/content.m4s", source, 6));
        for kind in [0, 3, 8, -1, i32::MAX] { assert!(!matched("ad-data", kind, source)); }
    }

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
        let require_standard = std::env::var("ARMIX_BRAVE_EXPECT_STANDARD").as_deref() == Ok("1");
        if DATA.is_empty() {
            assert!(!require_standard, "official Standard profile was not compiled");
            return;
        }
        begin();
        for _ in 0..400 {
            if ENGINE.get().is_some() { break; }
            thread::sleep(std::time::Duration::from_millis(5));
        }
        assert!(matches!(ENGINE.get(), Some(Some(_))));
        if require_standard {
            // Do not confuse document CSS readiness or a fallback EasyList
            // engine with having both classified Brave network engines.
            assert_eq!(armix_ad_filter_standard_ready(), 1);
            let source = b"https://www.youtube.com/";
            let url = b"https://www.youtube.com/s/player/fixture/base.js";
            let verdict = |kind| unsafe {
                armix_ad_filter_standard_match(url.as_ptr(), url.len(),
                    source.as_ptr(), source.len(), kind)
            };
            assert!((0..=1).contains(&verdict(1)), "Standard adapter did not own the request");
            assert_eq!(verdict(3), 0, "Standard subset must not cancel media");
        }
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
