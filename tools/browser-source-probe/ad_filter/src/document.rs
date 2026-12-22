// SPDX-License-Identifier: AGPL-3.0-only
use adblock::{request::Request, resources::Resource, Engine};
use std::{panic::{catch_unwind, AssertUnwindSafe}, slice, str, sync::OnceLock, thread};

#[path = "privacy_url.rs"] mod privacy_url;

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
#[repr(C)]
#[derive(Clone, Copy)]
pub struct ArmixStubPayload { data:*const u8,size:usize,mime:i32 }
enum StandardDecision { Allow, Cancel, Replace(ArmixStubPayload) }
fn approved_stub(kind:i32,redirect:&str)->Option<ArmixStubPayload>{
    // Reviewed byte-exact Brave/uBlock f0ffc21 resources; no executable
    // arbitrary redirect payloads or media substitutions.
    let (mime,encoded)=match(kind,redirect){
        (1,"data:application/javascript;base64,KGZ1bmN0aW9uKCkgewogICAgJ3VzZSBzdHJpY3QnOwp9KSgpOwo=")=>(1,"KGZ1bmN0aW9uKCkgewogICAgJ3VzZSBzdHJpY3QnOwp9KSgpOwo="),
        (4,"data:text/css;base64,LyogKi8K")=>(2,"LyogKi8K"),
        (2,"data:image/gif;base64,R0lGODlhAQABAIAAAP///////yH5BAEKAAEALAAAAAABAAEAAAICTAEAOw==")=>(3,"R0lGODlhAQABAIAAAP///////yH5BAEKAAEALAAAAAABAAEAAAICTAEAOw=="),
        (2,"data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAIAAAACCAYAAABytg0kAAAAC0lEQVQI12NgQAcAABIAAe+JVKQAAAAASUVORK5CYII=")=>(4,"iVBORw0KGgoAAAANSUhEUgAAAAIAAAACCAYAAABytg0kAAAAC0lEQVQI12NgQAcAABIAAe+JVKQAAAAASUVORK5CYII="),
        (2,"data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAMAAAACCAYAAACddGYaAAAAC0lEQVQI12NgwAUAABoAASRETuUAAAAASUVORK5CYII=")=>(4,"iVBORw0KGgoAAAANSUhEUgAAAAMAAAACCAYAAACddGYaAAAAC0lEQVQI12NgwAUAABoAASRETuUAAAAASUVORK5CYII="),
        (2,"data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAACAAAAAgCAYAAABzenr0AAAAGklEQVRYw+3BAQEAAACCIP+vbkhAAQAAAO8GECAAAZf3V9cAAAAASUVORK5CYII=")=>(4,"iVBORw0KGgoAAAANSUhEUgAAACAAAAAgCAYAAABzenr0AAAAGklEQVRYw+3BAQEAAACCIP+vbkhAAQAAAO8GECAAAZf3V9cAAAAASUVORK5CYII="),
        _=>return None,
    };
    Some(ArmixStubPayload{data:encoded.as_ptr(),size:encoded.len(),mime})
}
fn blocked_decision(redirect:Option<&str>,kind:i32)->StandardDecision{
    match redirect{None=>StandardDecision::Cancel,Some(url)=>approved_stub(kind,url).map_or(StandardDecision::Allow,StandardDecision::Replace)}
}
fn standard_decision(default:&Engine,additional:&Engine,request:&Request,kind:i32,force_first_party:bool)->StandardDecision{
    let primary=default.check_network_request_subset(request,false,true);
    // Upstream Brave AdBlockEngineWrapper plus force_aggressive for YouTube.
    let primary_applies=force_first_party||request.is_third_party;
    if primary_applies && primary.important {return blocked_decision(primary.redirect.as_deref(),kind);}
    let primary_match=primary_applies && primary.filter.is_some();
    let secondary=additional.check_network_request_subset(request,primary_match,true);
    let blocked=secondary.important||((primary_match||secondary.filter.is_some())&&primary.exception.is_none()&&secondary.exception.is_none());
    if !blocked{return StandardDecision::Allow;}
    let primary_redirect=if primary_applies{primary.redirect.as_deref()}else{None};
    blocked_decision(secondary.redirect.as_deref().or(primary_redirect),kind)
}
#[cfg(test)]
fn standard_block(default:&Engine,additional:&Engine,request:&Request)->bool {
    matches!(standard_decision(default,additional,request,0,false),StandardDecision::Cancel)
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

// Resource mapping follows the pinned Brave AdBlockEngine for HTTP(S) resources
// that CEF exposes to this handler. Main-frame navigation remains separate.
fn youtube_initiator(source:&str)->bool {
    let Ok(origin)=Request::new(source,source,"document","GET") else{return false;};
    let host=origin.hostname.trim_end_matches('.');
    host=="youtube.com"||host.ends_with(".youtube.com")
}
fn standard_request_decision(default:&Engine,additional:&Engine,url:&str,source:&str,method:&str,kind:i32)->StandardDecision {
    let resource=match kind{1=>"script",2=>"image",3=>"media",4=>"stylesheet",5=>"font",6=>"xhr",7=>"ping",8=>"sub_frame",9=>"object",10=>"other",_=>return StandardDecision::Allow};
    let web=|u:&str|u.starts_with("https://")||u.starts_with("http://");
    if !web(url)||!web(source)||method.is_empty()||method.len()>16||!method.bytes().all(|b|b.is_ascii_uppercase()){return StandardDecision::Allow;}
    let Ok(req)=Request::new(url,source,resource,method) else{return StandardDecision::Allow;};
    if req.source_hostname_hashes.is_none(){return StandardDecision::Allow;}
    // Brave's actual network delegate explicitly forces aggressive blocking
    // for requests initiated by youtube.com, even under Standard Shields.
    let decision=standard_decision(default,additional,&req,kind,youtube_initiator(source));
    // Do not substitute a local static GET resource for a non-idempotent request.
    if method!="GET"&&matches!(decision,StandardDecision::Replace(_)){StandardDecision::Allow}else{decision}
}
fn standard_subresource_decision(default:&Engine,additional:&Engine,url:&str,source:&str,kind:i32)->StandardDecision {
    standard_request_decision(default,additional,url,source,"GET",kind)
}
fn standard_subresource_match(default:&Engine,additional:&Engine,url:&str,source:&str,kind:i32)->bool {
    matches!(standard_subresource_decision(default,additional,url,source,kind),StandardDecision::Cancel)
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

/// Verdict 2 owns reviewed static bytes only; legacy broker still uses match().
#[no_mangle]
pub unsafe extern "C" fn armix_ad_filter_standard_decide(url:*const u8,n:usize,source:*const u8,m:usize,kind:i32,out:*mut ArmixStubPayload)->i32 {
    let Some((default,additional))=STANDARD.get() else{return -1;};
    if url.is_null()||source.is_null()||!(1..=4096).contains(&n)||!(1..=4096).contains(&m){return 0;}
    catch_unwind(AssertUnwindSafe(||{
        let (Ok(url),Ok(source))=(str::from_utf8(slice::from_raw_parts(url,n)),str::from_utf8(slice::from_raw_parts(source,m))) else{return 0;};
        match standard_subresource_decision(default,additional,url,source,kind){
            StandardDecision::Allow=>0,StandardDecision::Cancel=>1,
            StandardDecision::Replace(payload) if !out.is_null()=>{out.write(payload);2},
            StandardDecision::Replace(_)=>0,
        }
    })).unwrap_or(0)
}


/// Real method and browser-provided initiating origin; no frame URL fallback.
#[no_mangle]
pub unsafe extern "C" fn armix_ad_filter_standard_decide_request(url:*const u8,n:usize,source:*const u8,m:usize,method:*const u8,k:usize,kind:i32,out:*mut ArmixStubPayload)->i32{
    let Some((default,additional))=STANDARD.get() else{return -1;};
    if url.is_null()||source.is_null()||method.is_null()||!(1..=4096).contains(&n)||!(1..=4096).contains(&m)||!(1..=16).contains(&k){return 0;}
    catch_unwind(AssertUnwindSafe(||{
        let (Ok(url),Ok(source),Ok(method))=(str::from_utf8(slice::from_raw_parts(url,n)),str::from_utf8(slice::from_raw_parts(source,m)),str::from_utf8(slice::from_raw_parts(method,k))) else{return 0;};
        match standard_request_decision(default,additional,url,source,method,kind){
            StandardDecision::Allow=>0,
            StandardDecision::Cancel=>1,
            StandardDecision::Replace(payload) if !out.is_null()=>{out.write(payload);2},
            StandardDecision::Replace(_)=>0,
        }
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

// Renderer process: immutable authenticated bundled profile, loaded once on the
// first eligible main-world document. No browser IPC, no network or audio work.
static EARLY_ENGINE: OnceLock<Option<Engine>> = OnceLock::new();
fn early_engine() -> Option<&'static Engine> {
    EARLY_ENGINE.get_or_init(|| {
        if DATA.is_empty() || RESOURCES.is_empty() {return None;}
        catch_unwind(AssertUnwindSafe(|| {
            let mut e=Engine::default();e.deserialize(DATA).ok()?;
            let resources:Vec<Resource>=serde_json::from_slice(RESOURCES).ok()?;
            if resources.len()>8192{return None;}
            e.use_resources(resources);
            Some(e)
        })).ok().flatten()
    }).as_ref()
}
fn early_scriptlets(engine:&Engine,url:&str)->Option<String>{
    if url.len()>4096||url.bytes().any(|b|b<=32||b==127)||
        !(url.starts_with("https://")||url.starts_with("http://"))||
        !Request::new(url,url,"document","GET").is_ok_and(|r|!r.hostname.is_empty()){return None;}
    // adblock-rust resolves the original list's permission masks, host
    // exceptions and resource dependencies; no handwritten YouTube payload.
    let js=engine.url_cosmetic_resources(url).injected_script;
    (js.len()<=MAX_PAYLOAD).then_some(js)
}
/// Renderer-only; caller owns eligibility and immutable browser launch policy.
/// Positive: exact UTF-8 script length. 0: no scriptlet. -1: unavailable/invalid.
#[no_mangle]
pub unsafe extern "C" fn armix_ad_filter_early_scriptlets(url:*const u8,n:usize,out:*mut u8,cap:usize)->i32{
    if url.is_null()||out.is_null()||!(1..=4096).contains(&n)||cap>MAX_PAYLOAD||cap==0{return -1;}
    catch_unwind(AssertUnwindSafe(||{
        let Ok(url)=str::from_utf8(slice::from_raw_parts(url,n)) else{return -1;};
        let Some(engine)=early_engine() else{return -1;};
        let Some(js)=early_scriptlets(engine,url) else{return -1;};
        if js.len()>cap{return -1;}
        slice::from_raw_parts_mut(out,cap)[..js.len()].copy_from_slice(js.as_bytes());
        js.len() as i32
    })).unwrap_or(-1)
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

fn generic_select(engine:&Engine,json:&[u8])->Option<Vec<u8>>{
    let data:serde_json::Value=serde_json::from_slice(json).ok()?;
    fn read<'a>(data:&'a serde_json::Value,key:&str,limit:usize,size:usize)->Option<Vec<&'a str>>{
        let items=data.get(key)?.as_array()?;
        if items.len()>limit{return None;}
        items.iter().map(|item|{let s=item.as_str()?;(!s.is_empty()&&s.len()<=size).then_some(s)}).collect()
    }
    let classes=read(&data,"classes",32,128)?;
    let ids=read(&data,"ids",32,128)?;
    if classes.iter().chain(ids.iter()).any(|s|s.chars().any(|c|c.is_control()||c.is_whitespace())){return None;}
    let exceptions=read(&data,"exceptions",2048,1024)?.into_iter().map(str::to_owned).collect::<std::collections::HashSet<_>>();
    let mut rules=engine.hidden_class_id_selectors(classes,ids,&exceptions);
    rules.retain(|s|!s.is_empty()&&s.len()<=1024);rules.sort_unstable();rules.dedup();rules.truncate(128);
    let payload=serde_json::to_vec(&rules).ok()?;
    (payload.len()<=MAX_PAYLOAD).then_some(payload)
}
/// Browser UI thread only. Caller owns exact URL/nonce and generichide admission.
#[no_mangle]
pub unsafe extern "C" fn armix_ad_filter_generic(enabled:i32,input:*const u8,len:usize,out:*mut u8,cap:usize)->usize{
    if enabled!=1||input.is_null()||out.is_null()||!(1..=65536).contains(&len)||cap==0{return 0;}
    let Some(Some(engine))=ENGINE.get()else{return 0;};
    catch_unwind(AssertUnwindSafe(||{
        let Some(payload)=generic_select(engine,slice::from_raw_parts(input,len))else{return 0;};
        if payload.len()>cap{return 0;}
        std::ptr::copy_nonoverlapping(payload.as_ptr(),out,payload.len());payload.len()
    })).unwrap_or(0)
}

#[cfg(test)]
mod tests {
    use super::*;
    use adblock::{lists::ParseOptions, resources::{MimeType, PermissionMask, ResourceType}, FilterSet};

    #[test]
    fn signed_standard_profile_has_upstream_youtube_scriptlets_when_required(){
        if std::env::var("ARMIX_BRAVE_EXPECT_STANDARD").ok().as_deref()==Some("1"){
            let engine=early_engine().expect("authenticated renderer profile");
            let js=early_scriptlets(engine,"https://www.youtube.com/").expect("valid YouTube resources");
            assert!(!js.is_empty(),"actual upstream YouTube scriptlet payload missing");
            println!("VERIFIED_UPSTREAM_YOUTUBE_SCRIPTLET_BYTES {}",js.len());
        }
    }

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
    fn standard_resource_classes_preserve_default_exemption_and_additional_explicit_hits() {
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
        assert!(matched("explicit-1p", 6, "https://ads.example.org/watch"));
        assert!(matched("explicit-1p", 6, "https://sub.ads.example.org/watch"));
        assert!(!matched("ad-data", 6, ""));
        assert!(!matched("ad-data", 6, "about:blank"));
        assert!(standard_subresource_match(&default, &additional,
            "https://media.example.org/content.m4s", source, 3));
        assert!(!standard_subresource_match(&default, &additional,"https://media.example.org/legitimate.m4s",source,3));
        assert!(!standard_subresource_match(&default, &additional,
            "https://media.example.org/content.m4s", source, 6));
        for kind in [0, 3, 8, -1, i32::MAX] { assert!(!matched("ad-data", kind, source)); }
    }

    #[test]
    fn pinned_brave_youtube_aggressive_policy_uses_initiator_and_real_resource_method() {
        let default = Engine::new_with_list_text("||youtube.com/first-party-ad$xmlhttprequest\n||youtube.com/first-party-ad.mp4$media\n||example.org/first-party-ad$xmlhttprequest\n@@||youtube.com/exception$xmlhttprequest\n||youtube.com/exception$xmlhttprequest\n");
        let additional = Engine::new_with_list_text("||example.org/additional-ad$xmlhttprequest\n");
        let blocked=|url,source,method,kind| matches!(standard_request_decision(&default,&additional,url,source,method,kind),StandardDecision::Cancel);
        assert!(blocked("https://www.youtube.com/first-party-ad","https://www.youtube.com","POST",6));
        assert!(blocked("https://m.youtube.com/first-party-ad.mp4","https://music.youtube.com","GET",3));
        assert!(!blocked("https://www.youtube.com/music.mp4","https://www.youtube.com","GET",3));
        assert!(!blocked("https://www.youtube.com/exception","https://www.youtube.com","GET",6));
        assert!(!blocked("https://example.org/first-party-ad","https://www.example.org","GET",6));
        assert!(blocked("https://example.org/additional-ad","https://www.example.org","GET",6));
        assert!(!youtube_initiator("https://youtube.com.evil.example/"));
        assert!(!youtube_initiator("https://evil.example/?youtube.com"));
        assert!(!youtube_initiator("https://notyoutube.com"));
        assert!(youtube_initiator("https://music.youtube.com"));
        assert!(!blocked("https://www.youtube.com/first-party-ad","", "POST",6));
    }

    #[test]
    fn reviewed_redirects_require_actual_block_permissions_and_matching_destination(){
        let js="KGZ1bmN0aW9uKCkgewogICAgJ3VzZSBzdHJpY3QnOwp9KSgpOwo=";
        let css="LyogKi8K";
        let gif="R0lGODlhAQABAIAAAP///////yH5BAEKAAEALAAAAAABAAEAAAICTAEAOw==";
        let png="iVBORw0KGgoAAAANSUhEUgAAAAIAAAACCAYAAABytg0kAAAAC0lEQVQI12NgQAcAABIAAe+JVKQAAAAASUVORK5CYII=";
        let make=|name:&str,mime:MimeType,content:&str,permission:u8|Resource{name:name.into(),aliases:vec![],kind:ResourceType::Mime(mime),content:content.into(),dependencies:vec![],permission:PermissionMask::from_bits(permission)};
        let resources=vec![make("noop.js",MimeType::ApplicationJavascript,js,0),make("noop.css",MimeType::TextCss,css,0),make("one.gif",MimeType::ImageGif,gif,0),make("two.png",MimeType::ImagePng,png,0),make("spoof.js",MimeType::ApplicationJavascript,"YWxlcnQoMSk7",0),make("denied.js",MimeType::ApplicationJavascript,js,1)];
        let mut a=Engine::new_with_list_text("||ads.example.org/ok.js$script,redirect=noop.js\n||ads.example.org/ok.css$stylesheet,redirect=noop.css\n||ads.example.org/ok.gif$image,redirect=one.gif\n||ads.example.org/ok.png$image,redirect=two.png\n||ads.example.org/except.js$script,redirect=noop.js\n@@||ads.example.org/except.js$script\n||ads.example.org/overwrite.js$script,redirect=noop.js\n||ads.example.org/rule-only.js$script,redirect-rule=noop.js\n||ads.example.org/spoof.js$script,redirect=spoof.js\n||ads.example.org/wrong.js$script,redirect=noop.css\n||ads.example.org/denied.js$script,redirect=denied.js\n||ads.example.org/cancel.js$script\n||ads.example.org/primary-important.js$script,important\n||ads.example.org/primary-important.js$script,redirect-rule=noop.js\n");
        let mut b=Engine::new_with_list_text("||ads.example.org/except.js$script,redirect=noop.js\n||ads.example.org/overwrite.js$script,redirect=spoof.js\n@@||ads.example.org/primary-important.js$script\n");
        a.use_resources(resources.clone());b.use_resources(resources);
        let match_site=|path:&str,kind,site:&str|standard_subresource_decision(&a,&b,&format!("https://ads.example.org/{path}"),site,kind);
        let site="https://outside.net/watch";
        for (path,kind,mime,expected) in [("ok.js",1,1,js),("ok.css",4,2,css),("ok.gif",2,3,gif),("ok.png",2,4,png),("primary-important.js",1,1,js)] {
            let StandardDecision::Replace(p)=match_site(path,kind,site) else{panic!("missing replacement {path}")};
            assert_eq!(p.mime,mime);assert_eq!(unsafe{slice::from_raw_parts(p.data,p.size)},expected.as_bytes());
        }
        for path in ["except.js","overwrite.js","rule-only.js","spoof.js","wrong.js"]{
            assert!(matches!(match_site(path,1,site),StandardDecision::Allow),"{path} must pass");
        }
        assert!(!matches!(match_site("denied.js",1,site),StandardDecision::Replace(_)));
        assert!(matches!(match_site("cancel.js",1,site),StandardDecision::Cancel));
        assert!(matches!(match_site("ok.js",1,"https://ads.example.org/watch"),StandardDecision::Allow));
        assert!(matches!(match_site("ok.js",3,site),StandardDecision::Allow));
        assert!(matches!(match_site("ok.js",6,site),StandardDecision::Allow));
        assert!(approved_stub(1,"https://untrusted.example/script.js").is_none());
        assert!(approved_stub(1,"data:application/javascript;base64,YWxlcnQoMSk7").is_none());
        assert!(approved_stub(1,"data:text/css;base64,LyogKi8K").is_none());
    }

    #[test]
    fn generic_tokens_respect_complete_exceptions_and_bounded_input(){
        let e=Engine::new_with_list_text("##.ad-unit\n###ad-banner\ntrusted.example#@#.ad-unit\ntrusted.example##.panel:has-text(Sponsored)\n@@||skip.example^$generichide\n");
        let resources=e.url_cosmetic_resources("https://trusted.example/");
        let data=serde_json::json!({"classes":["ad-unit"],"ids":["ad-banner"],"exceptions":resources.exceptions});
        let got:Vec<String>=serde_json::from_slice(&generic_select(&e,&serde_json::to_vec(&data).unwrap()).unwrap()).unwrap();
        assert_eq!(got,vec!["#ad-banner".to_owned()]);
        let data=serde_json::json!({"classes":["ad-unit"],"ids":["ad-banner"],"exceptions":[]});
        let got:Vec<String>=serde_json::from_slice(&generic_select(&e,&serde_json::to_vec(&data).unwrap()).unwrap()).unwrap();
        assert_eq!(got,vec!["#ad-banner".to_owned(),".ad-unit".to_owned()]);
        assert!(!resources.procedural_actions.is_empty());
        assert!(e.url_cosmetic_resources("https://skip.example/").generichide);
        let bad=serde_json::json!({"classes":vec!["ad-unit";33],"ids":[],"exceptions":[]});
        assert!(generic_select(&e,&serde_json::to_vec(&bad).unwrap()).is_none());
        let input=serde_json::to_vec(&data).unwrap();
        let mut out=[52u8;128];
        assert_eq!(unsafe{armix_ad_filter_generic(0,input.as_ptr(),input.len(),out.as_mut_ptr(),out.len())},0);
        assert_eq!(out,[52u8;128]);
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
        assert!(early_scriptlets(&engine,"https://trusted.example/watch").unwrap().contains("TRUSTED_MARK"));
        assert!(early_scriptlets(&engine,"https://foreign.example/watch").unwrap().is_empty());
        assert!(early_scriptlets(&engine,"file:///local.html").is_none());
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
        if std::env::var("ARMIX_BLOCKED_LOG_FIXTURE").as_deref()==Ok("1") {
            let source=b"http://127.0.0.1:18764/document-smoke.html?second";
            let url=b"http://127.0.0.1:18764/shields-blocked-beacon.png?fixture=private";
            assert_eq!(unsafe{armix_ad_filter_standard_match(url.as_ptr(),url.len(),source.as_ptr(),source.len(),2)},1,
                "explicit first-party fixture request must really be cancelled");
        }
    }

    #[test]
    fn off_never_writes_to_caller() {
        let mut output = [42; 128];
        let url = b"https://trusted.example/";
        assert_eq!(unsafe { armix_ad_filter_document(0, url.as_ptr(), url.len(), output.as_mut_ptr(), output.len()) }, 0);
        assert_eq!(output, [42; 128]);
    }
}

