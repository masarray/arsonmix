// SPDX-License-Identifier: AGPL-3.0-only
// Independent exact-domain reputation only: not Google's URL Safe Browsing or Brave's full phishing subsystem.
use std::{slice, time::{SystemTime, UNIX_EPOCH}};

static HOSTS: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/phishing-domains.dat"));
static OFFSETS: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/phishing-offsets.dat"));
const SNAPSHOT_EPOCH: u64 = 1797938280; // pinned feed header UTC
const MAX_AGE: u64 = 7 * 24 * 60 * 60;

fn current_time() -> Option<u64> {
    SystemTime::now().duration_since(UNIX_EPOCH).ok().map(|d| d.as_secs())
}

fn fresh(now:u64)->bool {
    now.saturating_add(24*60*60) >= SNAPSHOT_EPOCH && now < SNAPSHOT_EPOCH + MAX_AGE
}
fn match_exact(data: &[u8], offsets: &[u8], host: &[u8]) -> bool {
    if host.is_empty() || host.len() > 254 || !host.is_ascii() || offsets.len()<8 || offsets.len()%4!=0 {return false;}
    let host = host.strip_suffix(b".").unwrap_or(host);
    if host.len()>253 {return false;}
    let count = offsets.len()/4-1;
    let offset = |i:usize| -> usize { u32::from_le_bytes(offsets[i*4..i*4+4].try_into().unwrap()) as usize };
    let (mut lo,mut hi)=(0,count);
    while lo<hi {
        let mid=lo+(hi-lo)/2;
        let (a,b)=(offset(mid),offset(mid+1));
        if b<=a || b>data.len() || data[b-1]!=b'\n' { return false; }
        let key=&data[a..b-1];
        match key.iter().copied().cmp(host.iter().map(|x|x.to_ascii_lowercase())) {
            std::cmp::Ordering::Less => lo=mid+1,
            std::cmp::Ordering::Greater => hi=mid,
            std::cmp::Ordering::Equal => return true,
        }
    }
    false
}
#[no_mangle]
pub extern "C" fn armix_phishing_domains_ready() -> i32 {
    (!HOSTS.is_empty() && OFFSETS.len()>=8 && current_time().is_some_and(fresh)) as i32
}
#[no_mangle]
pub unsafe extern "C" fn armix_phishing_domain_match(host:*const u8, len:usize)->i32 {
    if host.is_null() || len==0 || len>254 || armix_phishing_domains_ready()!=1 {return 0;}
    match_exact(HOSTS,OFFSETS,slice::from_raw_parts(host,len)) as i32
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test] fn exact_only_and_freshness(){
        let data=b"bad.example\nphish.test\n";
        let offsets=[0u32,12,23].into_iter().flat_map(u32::to_le_bytes).collect::<Vec<_>>();
        assert!(match_exact(data,&offsets,b"BAD.EXAMPLE."));
        assert!(match_exact(data,&offsets,b"phish.test"));
        for host in [b"a.bad.example".as_slice(),b"notbad.example",b"bad.example.evil",b"bad.example..",b""] {
            assert!(!match_exact(data,&offsets,host));
        }
        assert!(!match_exact(data,&offsets[..4],b"bad.example"));
        assert!(fresh(SNAPSHOT_EPOCH));assert!(!fresh(SNAPSHOT_EPOCH+MAX_AGE));assert!(!fresh(0));
    }
}
