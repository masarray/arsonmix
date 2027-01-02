import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { runInNewContext } from 'node:vm';

const code = readFileSync(new URL('../site/downloads.js', import.meta.url), 'utf8');
const tag = n => 'v0.5.0-alpha.' + n;
const asset = (t, suffix, bytes=4200000) => {
  const name = 'ArSonMix-' + t + '-' + suffix;
  return { name, size:bytes, state:'uploaded', digest:'sha256:'+'a'.repeat(64),
    browser_download_url:'https://github.com/masarray/arsonmix/releases/download/'+t+'/'+name };
};
const sidecar = (t,name) => ({
  name, size:200, state:'uploaded', digest:'sha256:'+'b'.repeat(64),
  browser_download_url:'https://github.com/masarray/arsonmix/releases/download/'+t+'/'+name
});
const release = (n, files=['Windows-x64-Setup.exe']) => {
  const t=tag(n);
  return { tag_name:t, target_commitish:'f'.repeat(40), prerelease:true,
    published_at:'2026-11-08T02:00:00Z', draft:false,
    assets:[sidecar(t,'SHA256SUMS.txt'),sidecar(t,'INSTALLER_PROVENANCE.json'),
      ...(files.includes('Linux-x86_64.tar.gz')?[sidecar(t,'LINUX_PROVENANCE.json')]:[]),
      ...(files.includes('macOS-universal.dmg')?[sidecar(t,'MACOS_PROVENANCE.json')]:[]),
      ...files.map(f=>asset(t,f))] };
};
function local(n, suffix='Windows-x64-Setup.exe') {
  const a=asset(tag(n),suffix);
  return {tag:tag(n),name:a.name,size:a.size,sha256:'a'.repeat(64),
    url:a.browser_download_url,prerelease:true,publishedAt:'2026-11-08T02:00:00Z'};
}
function node() {
  const attr={};
  return {textContent:'',href:undefined,attr,setAttribute(n,v){attr[n]=v;},
    removeAttribute(n){delete attr[n];if(n==='href')delete this.href;}};
}
function card(platform) {
  const nodes={};
  for(const id of ['[data-release-link]','[data-release-state]','[data-link-label]',
                   '[data-release-note]','[data-release-new]','[data-release-date]'])nodes[id]=node();
  return {dataset:{platform},classList:{add(){},remove(){}},
    querySelector(sel){if(!nodes[sel])throw Error('bad selector '+sel);return nodes[sel];},
    nodes};
}
async function render(staticCatalog, releases, failLive=false, failStatic=false, seed=null, lang='en', count=null, windowsHold=false, windowsMinRelease=undefined) {
  const cards=['windows','linux','macos'].map(card),summary=node(),hero=node(),calls=[];
  const stats={hidden:true, querySelector:()=>statValue}, statValue=node();
  if (seed) {
    const c = cards[0], value = seed;
    Object.assign(c.dataset, {
      releaseTag:value.tag, releaseName:value.name, releaseSize:String(value.size),
      releaseSha256:value.sha256, releasePrerelease:String(value.prerelease),
      releasePublishedAt:value.publishedAt
    });
    c.nodes['[data-release-link]'].href = value.url;
  }
  hero.href='#download';
  const fetch=async url=>{
    calls.push(url);
    if(url==='./release-catalog.json'||url==='../release-catalog.json'){
      if(failStatic)throw Error('Static catalog unavailable');
      return {ok:true,json:async()=>({schemaVersion:1, appDownloads:count,
        platforms:{windows:staticCatalog,linux:null,macos:null}})};
    }
    if(!url.startsWith('https://api.github.com/repos/masarray/arsonmix/releases?per_page=40'))
      throw Error('Unexpected fetch '+url);
    if(failLive)throw Error('Rate limit/offline');
    return {ok:true,json:async()=>releases};
  };
  runInNewContext(code,{document:{
    documentElement:{lang},
    body:{dataset:{windowsSecurityHold:String(windowsHold),windowsMinRelease}},
    querySelectorAll:()=>cards,
    getElementById:id=>id==='release-summary' ? summary : id==='hero-download' ? hero : id==='download-stat' ? stats : null
  },navigator:{platform:'Win32'},fetch,URL});
  await new Promise(resolve=>setImmediate(resolve));
  return {cards,summary,hero,calls,stats,statValue};
}
test('current Windows installer ZIP replaces stale Pages version without redeploy',async()=>{
  const result=await render(local(4),[release(5,['Windows-x64-Setup.exe','Windows-x64-Setup.zip'])]);
  assert.match(result.cards[0].nodes['[data-release-link]'].href,/alpha\.5-Windows-x64-Setup\.zip$/);
  assert.equal(result.cards[0].nodes['[data-link-label]'].textContent,'Download installer ZIP');
  assert.match(result.summary.textContent,/Ready to download/);
  assert.equal(result.hero.href,'#download');
  assert.equal(result.calls.length,2);
});
test('GitHub API outage retains an existing verified installer',async()=>{
  const result=await render(local(4),[],true);
  assert.match(result.cards[0].nodes['[data-release-link]'].href,/alpha\.4-Windows-x64-Setup\.exe$/);
});
test('older or malicious asset never displaces newer valid download',async()=>{
  const forged=release(6,['Windows-x64-Setup.zip']);
  forged.assets.find(a=>a.name.endsWith('Setup.zip')).browser_download_url='https://attacker.invalid/file.zip';
  const result=await render(local(5,'Windows-x64-Setup.zip'),[release(3),forged]);
  assert.match(result.cards[0].nodes['[data-release-link]'].href,/alpha\.5-Windows-x64-Setup\.zip$/);
});
test('valid public release recovers when static Pages catalog is unavailable',async()=>{
  const result=await render(null,[release(5,['Windows-x64-Setup.zip'])],false,true);
  assert.match(result.cards[0].nodes['[data-release-link]'].href,/alpha\.5-Windows-x64-Setup\.zip$/);
});
test('no fake Linux/macOS link from a Windows-only release',async()=>{
  const result=await render(null,[release(5)],false,true);
  assert.equal(result.cards[1].nodes['[data-release-link]'].href,undefined);
  assert.equal(result.cards[2].nodes['[data-release-link]'].href,undefined);
  assert.equal(result.cards[1].nodes['[data-release-link]'].attr['aria-disabled'],'true');
});

test('hero never auto-downloads a platform even when Windows is detected', async()=>{
  const result=await render(null,[],false,true);
  assert.equal(result.hero.href,'#download');
  assert.match(result.summary.textContent,/Downloads are being prepared/);
});

test('three actual OS artifacts expose separate download buttons without automatic platform redirect',async()=>{
  const result=await render(local(5,'Windows-x64-Setup.zip'),[
    release(5,['Windows-x64-Setup.zip','Linux-x86_64.tar.gz','macOS-universal.dmg'])
  ]);
  const links=result.cards.map(c=>c.nodes['[data-release-link]'].href);
  assert.match(links[0],/Windows-x64-Setup\.zip$/);
  assert.match(links[1],/Linux-x86_64\.tar\.gz$/);
  assert.match(links[2],/macOS-universal\.dmg$/);
  assert.notEqual(links[0],links[1]);
  assert.notEqual(links[1],links[2]);
  assert.equal(result.hero.href,'#download');
  assert.match(result.summary.textContent,/Windows v0\.5\.0-alpha\.5 · Linux v0\.5\.0-alpha\.5 · macOS v0\.5\.0-alpha\.5/);
});

test('older platform builds show their own version instead of claiming Windows parity', async()=>{
  const result=await render(local(9),[release(9),release(5,['Linux-x86_64.tar.gz','macOS-universal.dmg'])]);
  assert.match(result.summary.textContent,/Windows v0\.5\.0-alpha\.9/);
  assert.match(result.summary.textContent,/Linux v0\.5\.0-alpha\.5/);
  assert.match(result.summary.textContent,/macOS v0\.5\.0-alpha\.5/);
});

// Latest public Windows release must win even if same-origin Pages has cached a
// previous version. Different OS releases remain on their own verified versions.
test('alpha.23 Windows Setup ZIP supersedes older static and live releases',async()=>{
  const newer=release(23,['Windows-x64-Setup.exe','Windows-x64-Setup.zip']);
  const obsolete=release(22,['Windows-x64-Setup.zip']);
  const draft=release(24,['Windows-x64-Setup.zip']);draft.draft=true;
  const linux=release(5,['Linux-x86_64.tar.gz','macOS-universal.dmg']);
  const result=await render(local(22,'Windows-x64-Setup.zip'),[obsolete,newer,draft,linux]);
  const windows=result.cards[0].nodes;
  assert.match(windows['[data-release-link]'].href,/v0\.5\.0-alpha\.23\/ArSonMix-v0\.5\.0-alpha\.23-Windows-x64-Setup\.zip$/);
  assert.equal(windows['[data-link-label]'].textContent,'Download installer ZIP');
  assert.match(windows['[data-release-note]'].textContent,/alpha\.23/);
  assert.match(result.summary.textContent,/Windows v0\.5\.0-alpha\.23/);
  assert.match(result.summary.textContent,/Linux v0\.5\.0-alpha\.5/);
  assert.match(result.summary.textContent,/macOS v0\.5\.0-alpha\.5/);
  assert.equal(result.hero.href,'#download');
});

test('verified build-time HTML link survives both Pages catalog and GitHub API outages',async()=>{
  const seeded = local(26,'Windows-x64-Setup.zip');
  const result = await render(null,[],true,true,seeded);
  const win = result.cards[0].nodes;
  assert.equal(win['[data-release-link]'].href,seeded.url);
  assert.equal(win['[data-link-label]'].textContent,'Download installer ZIP');
  assert.match(result.summary.textContent,/Windows v0\.5\.0-alpha\.26/);
  assert.equal(result.hero.href,'#download');
});

test('older static catalog cannot downgrade server-rendered verified alpha',async()=>{
  const seeded = local(26,'Windows-x64-Setup.zip');
  const result = await render(local(25,'Windows-x64-Setup.zip'),[],true,false,seeded);
  assert.equal(result.cards[0].nodes['[data-release-link]'].href,seeded.url);
});

test('untrusted HTML seed is ignored rather than becoming a live download',async()=>{
  const seeded = {...local(26,'Windows-x64-Setup.zip'),
    url:'https://attacker.invalid/not-a-release.zip'};
  const result = await render(null,[],true,true,seeded);
  assert.equal(result.cards[0].nodes['[data-release-link]'].href,undefined);
  assert.equal(result.cards[0].nodes['[data-release-link]'].attr['aria-disabled'],'true');
});


test('verified public Beta replaces cached Alpha and is labeled Beta', async()=>{
  const old = tag(34), beta = 'v0.5.0-beta.1';
  const candidate = release(34,['Windows-x64-Setup.zip']);
  candidate.tag_name = beta;
  candidate.assets = candidate.assets.map(a=>({...a,
    name:a.name.replaceAll(old,beta),
    browser_download_url:a.browser_download_url.replaceAll(old,beta)
  }));
  const result = await render(local(34,'Windows-x64-Setup.zip'),[candidate]);
  const nodes = result.cards[0].nodes;
  assert.match(nodes['[data-release-link]'].href,/beta\.1-Windows-x64-Setup\.zip$/);
  assert.match(nodes['[data-release-note]'].textContent,/Public beta/);
  assert.doesNotMatch(nodes['[data-release-note]'].textContent,/Alpha preview/);
});

test('fresh verified version gets a localized badge and keeps the free download status', async()=>{
  const bundle = {...local(5),publishedAt:new Date(Date.now()-60000).toISOString()};
  for(const [lang,label,free] of [['en','NEW VERSION','FREE DOWNLOAD'],['id','VERSI BARU','UNDUH GRATIS']]){
    const {cards}=await render(bundle,[],true,false,null,lang);
    const nodes=cards[0].nodes;
    assert.equal(nodes['[data-release-new]'].textContent,label);
    assert.equal(nodes['[data-release-new]'].hidden,false);
    assert.equal(nodes['[data-release-state]'].textContent,free);
    assert.equal(cards[1].nodes['[data-release-new]'].hidden,true);
  }
});
test('past, future and invalid publish times never show a new-version badge', async()=>{
  for(const time of [Date.now()-15*86400000,Date.now()+86400000,NaN]){
    const bundle={...local(5),publishedAt:Number.isFinite(time)?new Date(time).toISOString():'invalid'};
    const {cards}=await render(bundle,[],true);
    assert.equal(cards[0].nodes['[data-release-new]'].hidden,true);
    assert.equal(cards[0].nodes['[data-release-new]'].textContent,'');
  }
});

test('live app downloads reuse the existing fetch and are localized',async()=>{
  const pub=release(5,['Windows-x64-Setup.exe','Windows-x64-Portable.zip','Windows-x64-BrowserRuntime.zip']);
  for (const a of pub.assets) a.download_count=9999;
  pub.assets.find(a=>a.name.endsWith('Setup.exe')).download_count=1234;
  pub.assets.find(a=>a.name.endsWith('Portable.zip')).download_count=11;
  const result=await render(null,[pub,pub],false,false,null,'id',1000);
  assert.equal(result.statValue.textContent,'1.245');
  assert.equal(result.stats.hidden,false);
  assert.equal(result.calls.length,2);
});
test('partial or unavailable live data preserve the complete published count',async()=>{
  const history=Array.from({length:40},(_,i)=>release(i+1));
  for(const input of [[history,false],[[],true]]) {
    const result=await render(local(4),...input,false,null,'en',17200);
    assert.equal(result.statValue.textContent,'17,200');
  }
  const unknown=await render(null,[],true,true);
  assert.equal(unknown.stats.hidden,true);
});

test('security hold prevents static, cached and live Windows download fallback',async()=>{
  const result=await render(local(4),[release(5,['Windows-x64-Setup.exe','Linux-x86_64.tar.gz'])],false,false,local(3),'en',null,true);
  const nodes=result.cards[0].nodes;
  assert.equal(nodes['[data-release-link]'].href,undefined);
  assert.equal(nodes['[data-release-state]'].textContent,'SECURITY HOLD');
  assert.equal(nodes['[data-link-label]'].textContent,'Download paused');
  assert.doesNotMatch(result.summary.textContent,/Windows v/);
  assert.match(result.cards[1].nodes['[data-release-link]'].href,/Linux-x86_64.tar.gz$/);
});


test('Beta16 security floor rejects stale cached/live older Windows and wrong Beta16 digest', async()=>{
 const minimum='v0.5.0-beta.16';
 const old=local(4), result=await render(old,[release(5)],false,false,old,'en',null,false,minimum);
 assert.equal(result.cards[0].nodes['[data-release-link]'].href,undefined);
 const candidate=asset(minimum,'Windows-x64-Setup.exe');
 const asLocal={tag:minimum,name:candidate.name,size:candidate.size,sha256:'a'.repeat(64),url:candidate.browser_download_url,prerelease:true,publishedAt:'2026-12-23T08:20:00Z'};
 const wrong=await render(asLocal,[],true,false,null,'en',null,false,minimum);
 assert.equal(wrong.cards[0].nodes['[data-release-link]'].href,undefined);
 const exact={...asLocal,sha256:'1cb305762221574ac5d38d6b351a3e8d64de97988695251b34423393d364dec5'};
 const correct=await render(exact,[release(5)],false,false,null,'en',null,false,minimum);
 assert.equal(correct.cards[0].nodes['[data-release-link]'].href,candidate.browser_download_url);
});


test('Beta14 native preview cards retain compatibility and notarization notes after live refresh', async()=>{
  const old=tag(34),beta='v0.5.0-beta.14';
  const candidate=release(34,['Linux-x86_64.tar.gz','macOS-universal.dmg']);
  candidate.tag_name=beta;
  candidate.assets=candidate.assets.map(a=>({...a,name:a.name.replaceAll(old,beta),browser_download_url:a.browser_download_url.replaceAll(old,beta)}));
  for(const [lang,linux,mac] of [['en','Ubuntu 24.04','Not notarized'],['id','Ubuntu 24.04','Belum dinotarisi Apple']]){
    const result=await render(null,[candidate],false,true,null,lang);
    assert.ok(result.cards[1].nodes['[data-release-note]'].textContent.includes(linux));
    assert.ok(result.cards[2].nodes['[data-release-note]'].textContent.includes(mac));
  }
});

test('Beta16 native preview cards retain compatibility and notarization notes after live refresh', async()=>{
  const old=tag(34),beta='v0.5.0-beta.16';
  const candidate=release(34,['Linux-x86_64.tar.gz','macOS-universal.dmg']);
  candidate.tag_name=beta;
  candidate.assets=candidate.assets.map(a=>({...a,name:a.name.replaceAll(old,beta),browser_download_url:a.browser_download_url.replaceAll(old,beta)}));
  for(const [lang,linux,mac] of [['en','Ubuntu 24.04','Not notarized'],['id','Ubuntu 24.04','Belum dinotarisi Apple']]){
    const result=await render(null,[candidate],false,true,null,lang);
    assert.ok(result.cards[1].nodes['[data-release-note]'].textContent.includes(linux));
    assert.ok(result.cards[2].nodes['[data-release-note]'].textContent.includes(mac));
  }
});


test('Beta17 native-only live refresh accepts exact-source OS receipts and keeps Windows separate', async()=>{
  const old=tag(34),beta='v0.5.0-beta.17';
  const candidate=release(34,['Linux-x86_64.tar.gz','macOS-universal.dmg']);
  candidate.tag_name=beta;
  candidate.target_commitish='4105366b03eb4f3070d473c81cc837e4d79c35d4';
  candidate.prerelease=true;
  candidate.assets=candidate.assets.map(a=>({...a,name:a.name.replaceAll(old,beta),browser_download_url:a.browser_download_url.replaceAll(old,beta)}));
  const sidecar=candidate.assets.find(a=>a.name==='SHA256SUMS.txt');
  assert.ok(sidecar);
  candidate.assets=candidate.assets.filter(a=>a!==sidecar);
  for(const name of ['SHA256SUMS-Linux.txt','SHA256SUMS-macOS.txt','RELEASE_TRUST-linux.json','RELEASE_TRUST-macos.json'])
    candidate.assets.push({...sidecar,name,browser_download_url:'https://github.com/masarray/arsonmix/releases/download/'+beta+'/'+name});
  const result=await render(null,[candidate],false,true,null,'en');
  assert.ok(result.cards[1].nodes['[data-release-note]'].textContent.includes('Ubuntu 24.04'));
  assert.ok(result.cards[2].nodes['[data-release-note]'].textContent.includes('Not notarized'));
  assert.equal(result.cards[0].nodes['[data-release-link]'].href,undefined);
  candidate.assets=candidate.assets.filter(a=>a.name!=='RELEASE_TRUST-macos.json');
  const partial=await render(null,[candidate],false,true,null,'en');
  assert.equal(partial.cards[2].nodes['[data-release-link]'].href,undefined);
});

test('Beta18 synchronized live refresh requires exact Windows and platform receipts', async()=>{
  const old=tag(34),beta='v0.5.0-beta.18';
  const candidate=release(34,['Windows-x64-Setup.exe','Linux-x86_64.tar.gz','macOS-universal.dmg']);
  candidate.tag_name=beta;
  candidate.target_commitish='e69d917573330e4532c0375e8d79beec0e539538';
  candidate.prerelease=true;
  candidate.assets=candidate.assets.map(a=>({...a,name:a.name.replaceAll(old,beta),browser_download_url:a.browser_download_url.replaceAll(old,beta)}));
  const windows=candidate.assets.find(a=>a.name==='ArSonMix-'+beta+'-Windows-x64-Setup.exe');
  windows.digest='sha256:f616d9eba73d0399a98cad716a883a21af2569e32c6787fe96afa8e28675e62f';
  const sidecar=candidate.assets.find(a=>a.name==='SHA256SUMS.txt');
  for(const name of ['SHA256SUMS-Linux.txt','SHA256SUMS-macOS.txt','RELEASE_TRUST-linux.json','RELEASE_TRUST-macos.json','CORRESPONDING_SOURCE.json','NATIVE_INSTALLER_MIGRATION.json','RELEASE_CUSTODY.json'])
    candidate.assets.push({...sidecar,name,browser_download_url:'https://github.com/masarray/arsonmix/releases/download/'+beta+'/'+name});
  const result=await render(null,[candidate],false,true,null,'en');
  assert.ok(result.cards[0].nodes['[data-release-link]'].href.includes(beta));
  assert.ok(result.cards[1].nodes['[data-release-note]'].textContent.includes('Ubuntu 24.04'));
  assert.ok(result.cards[2].nodes['[data-release-note]'].textContent.includes('Not notarized'));
  candidate.assets=candidate.assets.filter(a=>a.name!=='RELEASE_TRUST-macos.json');
  const partial=await render(null,[candidate],false,true,null,'en');
  assert.equal(partial.cards[2].nodes['[data-release-link]'].href,undefined);
  windows.digest='sha256:'+'f'.repeat(64);
  const corrupt=await render(null,[candidate],false,true,null,'en');
  assert.equal(corrupt.cards[0].nodes['[data-release-link]'].href,undefined);
  assert.equal(corrupt.cards[1].nodes['[data-release-link]'].href,undefined);
});

test('Beta19 synchronized live refresh requires exact Windows and platform receipts', async()=>{
  const old=tag(34),beta='v0.5.0-beta.19';
  const candidate=release(34,['Windows-x64-Setup.exe','Linux-x86_64.tar.gz','macOS-universal.dmg']);
  candidate.tag_name=beta;
  candidate.target_commitish='f84d8953051905c51b3686507a317512fe02f84f';
  candidate.prerelease=true;
  candidate.assets=candidate.assets.map(a=>({...a,name:a.name.replaceAll(old,beta),browser_download_url:a.browser_download_url.replaceAll(old,beta)}));
  const windows=candidate.assets.find(a=>a.name==='ArSonMix-'+beta+'-Windows-x64-Setup.exe');
  windows.digest='sha256:db43f944e24be6a0285aded4bcb2ea5fe15806eb853f484aaf314c96931770bc';
  const sidecar=candidate.assets.find(a=>a.name==='SHA256SUMS.txt');
  for(const name of ['SHA256SUMS-Linux.txt','SHA256SUMS-macOS.txt','RELEASE_TRUST-linux.json','RELEASE_TRUST-macos.json','CORRESPONDING_SOURCE.json','NATIVE_INSTALLER_MIGRATION.json','RELEASE_CUSTODY.json'])
    candidate.assets.push({...sidecar,name,browser_download_url:'https://github.com/masarray/arsonmix/releases/download/'+beta+'/'+name});
  const result=await render(null,[candidate],false,true,null,'en');
  assert.ok(result.cards[0].nodes['[data-release-link]'].href.includes(beta));
  assert.ok(result.cards[1].nodes['[data-release-note]'].textContent.includes('Ubuntu 24.04'));
  assert.ok(result.cards[2].nodes['[data-release-note]'].textContent.includes('Not notarized'));
  candidate.assets=candidate.assets.filter(a=>a.name!=='RELEASE_TRUST-macos.json');
  const partial=await render(null,[candidate],false,true,null,'en');
  assert.equal(partial.cards[2].nodes['[data-release-link]'].href,undefined);
  windows.digest='sha256:'+'f'.repeat(64);
  const corrupt=await render(null,[candidate],false,true,null,'en');
  assert.equal(corrupt.cards[0].nodes['[data-release-link]'].href,undefined);
  assert.equal(corrupt.cards[1].nodes['[data-release-link]'].href,undefined);
});


test('appended native package has its own release date, static and localized live times agree', async()=>{
  const r=release(5,['Windows-x64-Setup.exe','Linux-x86_64.tar.gz','macOS-universal.dmg']);
  const mac=r.assets.find(a=>a.name.endsWith('.dmg'));
  Object.assign(mac,{created_at:'2026-11-08T18:00:01Z',updated_at:'2026-11-08T18:02:01Z'});
  for(const [lang,winDate,macDate] of [
    ['en','Released 8 Nov 2026 · 02:00 UTC','Released 8 Nov 2026 · 18:02 UTC'],
    ['id','Rilis 8 Nov 2026 · 09:00 WIB','Rilis 9 Nov 2026 · 01:02 WIB']
  ]){
    const {cards}=await render(local(5),[r],false,false,null,lang);
    assert.equal(cards[0].nodes['[data-release-date]'].textContent,winDate);
    assert.equal(cards[2].nodes['[data-release-date]'].textContent,macDate);
    assert.equal(cards[2].nodes['[data-release-date]'].attr.datetime,mac.updated_at);
    assert.equal(cards[2].nodes['[data-release-date]'].hidden,false);
  }
  const {cards}=await render(local(5),[],true,false,null,'id');
  assert.equal(cards[0].nodes['[data-release-date]'].textContent,'Rilis 8 Nov 2026 · 09:00 WIB');
  assert.equal(cards[1].nodes['[data-release-date]'].hidden,true);
});


test('Beta20 synchronized live refresh requires exact Windows and platform receipts', async()=>{
  const old=tag(34),beta='v0.5.0-beta.20';
  const candidate=release(34,['Windows-x64-Setup.exe','Linux-x86_64.tar.gz','macOS-universal.dmg']);
  candidate.tag_name=beta;
  candidate.target_commitish='e097954190fc27fc5e437200efc12c635c8e9d0a';
  candidate.prerelease=true;
  candidate.assets=candidate.assets.map(a=>({...a,name:a.name.replaceAll(old,beta),browser_download_url:a.browser_download_url.replaceAll(old,beta)}));
  const windows=candidate.assets.find(a=>a.name==='ArSonMix-'+beta+'-Windows-x64-Setup.exe');
  windows.digest='sha256:9170df7bf2026ad09a697aaa7b73db5cd0eb7d5b1aea46001e76f97de1f937d0';
  const sidecar=candidate.assets.find(a=>a.name==='SHA256SUMS.txt');
  for(const name of ['SHA256SUMS-Linux.txt','SHA256SUMS-macOS.txt','RELEASE_TRUST-linux.json','RELEASE_TRUST-macos.json','CORRESPONDING_SOURCE.json','NATIVE_INSTALLER_MIGRATION.json','RELEASE_CUSTODY.json'])
    candidate.assets.push({...sidecar,name,browser_download_url:'https://github.com/masarray/arsonmix/releases/download/'+beta+'/'+name});
  const result=await render(null,[candidate],false,true,null,'en');
  assert.ok(result.cards[0].nodes['[data-release-link]'].href.includes(beta));
  assert.ok(result.cards[1].nodes['[data-release-note]'].textContent.includes('Ubuntu 24.04'));
  assert.ok(result.cards[2].nodes['[data-release-note]'].textContent.includes('Not notarized'));
  candidate.assets=candidate.assets.filter(a=>a.name!=='RELEASE_TRUST-macos.json');
  const partial=await render(null,[candidate],false,true,null,'en');
  assert.equal(partial.cards[2].nodes['[data-release-link]'].href,undefined);
  windows.digest='sha256:'+'f'.repeat(64);
  const corrupt=await render(null,[candidate],false,true,null,'en');
  assert.equal(corrupt.cards[0].nodes['[data-release-link]'].href,undefined);
  assert.equal(corrupt.cards[1].nodes['[data-release-link]'].href,undefined);
});
