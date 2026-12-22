// SPDX-License-Identifier: AGPL-3.0-only
mod document;
mod phishing;
use adblock::{request::Request, Engine};
use std::{panic::{catch_unwind, AssertUnwindSafe}, slice, str, sync::{Once, OnceLock, atomic::{AtomicI32, Ordering}}, thread};

static DATA: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/network.dat"));
static ENGINE: OnceLock<Engine> = OnceLock::new();
static START: Once = Once::new();
static FAILED: AtomicI32 = AtomicI32::new(0);

#[no_mangle]
pub extern "C" fn armix_ad_filter_begin() {
    document::begin();
    START.call_once(|| {
        if DATA.is_empty() || thread::Builder::new().name("browser-ad-filter".into()).spawn(|| {
            let ready = catch_unwind(|| {
                let mut engine = Engine::default();
                if engine.deserialize(DATA).is_err() { return false; }
                ENGINE.set(engine).is_ok()
            }).unwrap_or(false);
            if !ready { FAILED.store(1, Ordering::Release); }
        }).is_err() { FAILED.store(1, Ordering::Release); }
    });
}

#[no_mangle]
pub extern "C" fn armix_ad_filter_state() -> i32 {
    if DATA.is_empty() || FAILED.load(Ordering::Acquire) != 0 { -1 } else if ENGINE.get().is_some() { 1 } else { 0 }
}

fn should_block(engine: &Engine, url: &str, source: &str, kind: i32) -> bool {
    let resource = match kind { 1 => "script", 2 => "image", _ => return false };
    let web = |url: &str| url.starts_with("https://") || url.starts_with("http://");
    if !web(url) || !web(source) { return false; }
    Request::new(url, source, resource, "GET").is_ok_and(|request| {
        request.is_third_party && request.source_hostname_hashes.is_some() && engine.check_network_request(&request).should_block()
    })
}

/// URL pointers must be readable for their stated length for this call.
#[no_mangle]
pub unsafe extern "C" fn armix_ad_filter_match(
    url: *const u8, n: usize, source: *const u8, m: usize, kind: i32,
) -> i32 {
    if FAILED.load(Ordering::Acquire) != 0 { return 0; }
    let Some(engine) = ENGINE.get() else { return 0 };
    if url.is_null() || source.is_null() || !(1..=4096).contains(&n) || !(1..=4096).contains(&m) { return 0; }
    // If a dependency panics, discard all future verdicts from this engine.
    catch_unwind(AssertUnwindSafe(|| {
        let (Ok(url), Ok(source)) = (str::from_utf8(slice::from_raw_parts(url, n)), str::from_utf8(slice::from_raw_parts(source, m))) else {
            return 0;
        };
        i32::from(should_block(engine, url, source, kind))
    })).unwrap_or_else(|_| { FAILED.store(1, Ordering::Release); 0 })
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn blocks_only_eligible_third_party_ads_and_respects_exceptions() {
        let engine = Engine::new_with_list_text(
            "||ads.example.net^\n@@||ads.example.net/allow.js$script\n"
        );
        let ad = "https://ads.example.net/ad.js";
        let page = "https://example.org/live";
        assert!(should_block(&engine, ad, page, 1));
        assert!(should_block(&engine, ad, page, 2));
        assert!(!should_block(&engine, "https://ads.example.net/allow.js", page, 1));
        assert!(!should_block(&engine, ad, "https://main.example.net/", 1));
        for kind in [0, 3, 4, -1] { assert!(!should_block(&engine, ad, page, kind)); }
        assert!(!should_block(&engine, ad, "about:blank", 1));
        assert!(!should_block(&engine, "https://media.example.org/video.m4s", page, 1));
    }
    #[test]
    fn compiled_rules_load_off_thread() {
        armix_ad_filter_begin();
        if DATA.is_empty() { assert_eq!(armix_ad_filter_state(), -1); return; }
        for _ in 0..400 {
            if armix_ad_filter_state() != 0 { break; }
            thread::sleep(std::time::Duration::from_millis(5));
        }
        assert_eq!(armix_ad_filter_state(), 1);
        let match_for = |u: &[u8], s: &[u8], kind| unsafe {
            armix_ad_filter_match(u.as_ptr(), u.len(), s.as_ptr(), s.len(), kind)
        };
        let url = b"https://pagead2.googlesyndication.com/pagead/js/adsbygoogle.js";
        assert_eq!(match_for(url, b"https://example.org/", 1), 1);
        assert_eq!(match_for(url, b"https://example.org/", 0), 0);
        assert_eq!(match_for(url, b"", 1), 0);
        assert_eq!(match_for(url, &[b'a'; 4097], 1), 0);
    }
}
