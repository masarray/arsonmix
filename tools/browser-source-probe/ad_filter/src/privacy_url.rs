// SPDX-License-Identifier: AGPL-3.0-only
//! Explicit typed-navigation-only adapter for actual Brave Standard removeparam.
use super::STANDARD;
use adblock::{request::Request, Engine};
use std::{panic::{catch_unwind, AssertUnwindSafe}, slice, str};
const MAX_URL: usize = 4096;
fn marketing(k:&str)->bool {
    matches!(k,"utm_source"|"utm_medium"|"utm_campaign"|"utm_term"|"utm_content"|"utm_id"|"utm_source_platform"|"utm_creative_format"|"utm_marketing_tactic"|"fbclid"|"gclid"|"dclid"|"msclkid"|"ttclid"|"twclid"|"yclid"|"igshid"|"mc_cid"|"mc_eid")
}
fn known_navigation_key(k:&str)->bool {
    marketing(k)||matches!(k,"v"|"list"|"t"|"start"|"index"|"start_radio"|"q"|"query"|"search"|"search_query")
}
fn split_url(url:&str)->(&str,Option<&str>,Option<&str>){
    let (head,fragment)=url.split_once('#').map_or((url,None),|(a,b)|(a,Some(b)));
    let (prefix,query)=head.split_once('?').map_or((head,None),|(a,b)|(a,Some(b)));
    (prefix,query,fragment)
}
fn safe_input(url:&str)->bool {
    if !(1..=MAX_URL).contains(&url.len())||!url.is_ascii()||url.bytes().any(|b|b<=32||b==127){return false;}
    let (prefix,Some(query),fragment)=split_url(url) else{return false;};
    if fragment.is_some_and(|f|f.contains('=')||f.contains('&')||f.contains('?')){return false;}
    let Some(rest)=prefix.strip_prefix("https://").or_else(||prefix.strip_prefix("http://"))else{return false;};
    let (authority,path)=rest.split_once('/').unwrap_or((rest,""));
    if authority.is_empty()||prefix.contains('%')||prefix.contains('\\')||!authority.bytes().all(|b|b.is_ascii_alphanumeric()||matches!(b,b'.'|b'-'|b':')) {return false;}
    let host=authority.split(':').next().unwrap_or("").to_ascii_lowercase();
    if host.is_empty()||host=="googlevideo.com"||host.ends_with(".googlevideo.com"){return false;}
    let blocked_segment=|x:&str| matches!(x,"oauth"|"oauth2"|"auth"|"authenticate"|"authorization"|"authorize"|"login"|"logout"|"signin"|"sign-in"|"callback"|"token"|"sso"|"account"|"accounts"|"session"|"checkout"|"payment"|"download"|"media"|"stream"|"cdn"|"videoplayback");
    if host.split('.').any(blocked_segment){return false;}
    let path=path.to_ascii_lowercase();
    if path.split('/').any(blocked_segment)||path.rsplit('.').next().is_some_and(|x|matches!(x,"m3u8"|"mpd"|"m4s"|"mp4"|"mp3"|"aac"|"opus"|"ogg"|"wav"|"webm"|"m4a"|"ts"|"zip"|"exe"|"dmg")){return false;}
    // Unknown/auth/signing keys cause exact original URL to be preserved.
    let mut has_marketing=false;
    for pair in query.split('&'){
        let Some((key,_))=pair.split_once('=')else{return false;};
        if !known_navigation_key(key)||pair.contains(';'){return false;}
        has_marketing|=marketing(key);
    }
    has_marketing
}
fn exact_reduction(original:&str,rewritten:&str)->bool {
    if rewritten.len()>=original.len(){return false;}
    let (a,Some(before),af)=split_url(original)else{return false;};
    let (b,after,bf)=split_url(rewritten);
    if a!=b||af!=bf||after.is_some_and(|q|q.is_empty()||q.split('&').any(str::is_empty)){return false;}
    let kept:Vec<&str>=after.map(|q|q.split('&').collect()).unwrap_or_default();
    let mut cursor=0;
    let mut removed=false;
    for pair in before.split('&'){
        if kept.get(cursor).is_some_and(|p|*p==pair){cursor+=1;continue;}
        let Some((key,value))=pair.split_once('=')else{return false;};
        if !marketing(key)||value.is_empty(){return false;}
        removed=true;
    }
    removed&&cursor==kept.len()
}
fn standard_explicit_navigation(default:&Engine,additional:&Engine,url:&str)->Option<String>{
    if !safe_input(url){return None;}
    let request=Request::new(url,url,"document","GET").ok()?;
    if request.hostname.is_empty()||request.source_hostname_hashes.is_none()||request.is_third_party{return None;}
    let primary=default.check_network_request_subset(&request,false,true);
    if primary.important||primary.exception.is_some()||primary.redirect.is_some(){return None;}
    let result=additional.check_network_request_subset(&request,false,true);
    if result.should_block()||result.exception.is_some()||result.redirect.is_some(){return None;}
    let rewritten=result.rewritten_url?;
    exact_reduction(url,&rewritten).then_some(rewritten)
}
/// Returns actual rewritten URL bytes, or 0 (preserve the original).
#[no_mangle]
pub unsafe extern "C" fn armix_ad_filter_standard_clean_navigation(enabled:i32,url:*const u8,len:usize,out:*mut u8,capacity:usize)->usize {
    if enabled!=1||url.is_null()||out.is_null()||!(1..=MAX_URL).contains(&len)||!(1..=MAX_URL).contains(&capacity){return 0;}
    let Some((default,additional))=STANDARD.get()else{return 0;};
    catch_unwind(AssertUnwindSafe(||{
        let Ok(original)=str::from_utf8(slice::from_raw_parts(url,len))else{return 0;};
        let Some(rewritten)=standard_explicit_navigation(default,additional,original)else{return 0;};
        if rewritten.len()>capacity{return 0;}
        std::ptr::copy_nonoverlapping(rewritten.as_ptr(),out,rewritten.len());rewritten.len()
    })).unwrap_or(0)
}
#[cfg(test)] mod tests {
    use super::*;
    #[test] fn only_additional_rule_can_clean(){
        let no=Engine::new_with_list_text("");
        let selected=Engine::new_with_list_text("||fixture.example^$document,removeparam=utm_source\n||fixture.example^$document,removeparam=fbclid");
        let url="https://fixture.example/watch?v=ABC&fbclid=123&utm_source=x&list=RD#chapter";
        assert_eq!(standard_explicit_navigation(&no,&selected,url).as_deref(),Some("https://fixture.example/watch?v=ABC&list=RD#chapter"));
        assert_eq!(standard_explicit_navigation(&selected,&no,url),None);
        assert_eq!(standard_explicit_navigation(&no,&selected,"https://different.example/?utm_source=x"),None);
        assert_eq!(standard_explicit_navigation(&no,&selected,"https://fixture.example/?utm_source=x").as_deref(),Some("https://fixture.example/"));
    }
    #[test] fn no_cleanup_of_signed_login_or_unsafe_rewrite(){
        let no=Engine::new_with_list_text("");
        let selected=Engine::new_with_list_text("*$document,removeparam=utm_source\n*$document,removeparam=v");
        for url in ["https://fixture.example/watch?v=A&utm_source=x",
                    "https://fixture.example/watch?v=A&signature=abcd&utm_source=x",
                    "https://fixture.example/callback?utm_source=x",
                    "https://accounts.fixture.example/?utm_source=x",
                    "https://media.fixture.example/?utm_source=x",
                    "https://fixture.example/movie.m3u8?utm_source=x",
                    "https://r1.googlevideo.com/videoplayback?utm_source=x",
                    "https://person:pass@fixture.example/?utm_source=x",
                    "https://fixture.example/?utm_source=x#access_token=abc",
                    "https://fixture.example/#frag?utm_source=x",
                    "https://fixture.example/?utm_source=x&unknown=1",
                    "https://fixture.example/?utm_source=x&%73ig=x"]{
            assert_eq!(standard_explicit_navigation(&no,&selected,url),None,"{url}");
        }
        let a="https://fixture.example/?v=A&utm_source=x&list=RD#section";
        for invalid in ["https://evil.example/?v=A&list=RD#section","https://fixture.example/?list=RD&v=A#section","https://fixture.example/?v=A&list=RD#new","https://fixture.example/?v=A&list=XX#section"]{assert!(!exact_reduction(a,invalid));}
    }
    #[test] fn exception_and_block_win_over_cleanup(){
        let no=Engine::new_with_list_text("");
        let selected=Engine::new_with_list_text("||fixture.example^$document,removeparam=utm_source");
        let except=Engine::new_with_list_text("@@||fixture.example^$document");
        let block=Engine::new_with_list_text("||fixture.example^$document\n||fixture.example^$document,removeparam=utm_source");
        let u="https://fixture.example/?utm_source=x";
        assert_eq!(standard_explicit_navigation(&except,&selected,u),None);
        assert_eq!(standard_explicit_navigation(&no,&block,u),None);
        let mut output=[0x5a;32];
        assert_eq!(unsafe{armix_ad_filter_standard_clean_navigation(0,u.as_ptr(),u.len(),output.as_mut_ptr(),output.len())},0);
        assert_eq!(output,[0x5a;32]);
    }
}
