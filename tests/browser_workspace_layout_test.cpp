// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/browser/BrowserWorkspaceLayout.h"
#include "../src/browser/BrowserAddressPolicy.h"
#include "../engine/browser/BrowserRecoveryBudget.h"
#include <cassert>
using namespace armix::browser;
static int checkBrowserRecovery(){
    armix::browser::BrowserRecoveryBudget budget;
    budget.begin();
    if(budget.claim(25000,true))return 1; // failed startup is not restarted
    budget.observedFrame(25001);
    if(budget.claim(25002,false)||!budget.claim(25003,true))return 2; // visible only
    if(budget.claim(25004,true))return 3; // retiring process cannot queue twice
    budget.begin();
    if(budget.claim(50000,true))return 4; // replacement never became usable
    budget.observedFrame(50001);
    budget.observedFrame(70000); // animation does not move the stable timestamp
    if(budget.claim(110000,true)||!budget.claim(110001,true))return 5;
    budget.begin();
    budget.observedFrame(112000);
    if(budget.claim(112001,true))return 6; // consecutive crashes don't loop
    budget.reset(); // deliberate Close ends this user's session
    budget.begin();
    budget.observedFrame(115000);
    if(!budget.claim(115001,true))return 7;
    return 0;
}
int main(){
    if(const int result=checkBrowserRecovery())return result;
    static_assert(browserToolbarHeight==36&&browserToolbarControlHeight==28);
    assert(resolveAddress(" YOUTUBE ")==youtubeHome);
    assert(resolveAddress(youtubeWelcome)==youtubeWelcome);
    assert(std::string_view(youtubeWelcome).find("autoplay")==std::string_view::npos);
    static_assert(!browserWelcomePending("", "old-install"));
    static_assert(browserWelcomePending("new-install", ""));
    static_assert(browserWelcomePending("new-install", "old-install"));
    static_assert(!browserWelcomePending("new-install", "new-install"));
    assert(resolveAddress("youtube music")=="https://music.youtube.com/");
    assert(resolveAddress("Spotify.com")=="https://open.spotify.com/");
    assert(resolveAddress("apple music")=="https://music.apple.com/");
    assert(resolveAddress("soundcloud")=="https://soundcloud.com/");
    assert(resolveAddress("google")=="https://www.google.com/");
    assert(resolveAddress("https://www.youtube.com/watch?v=abc")=="https://www.youtube.com/watch?v=abc");
    assert(resolveAddress("HTTPS://example.com/Case?Q=ABC")=="https://example.com/Case?Q=ABC");
    assert(resolveAddress("HTTP://localhost:8080/")=="http://localhost:8080/");
    assert(resolveAddress("lagu cafés")=="https://www.google.com/search?q=lagu%20caf%C3%A9s");
    assert(resolveAddress("example.org:8080/path")=="https://example.org:8080/path");
    assert(resolveAddress("192.168.1.1")=="https://192.168.1.1");
    assert(resolveAddress("jazz live & bass")=="https://www.google.com/search?q=jazz%20live%20%26%20bass");
    assert(resolveAddress("3.14")=="https://www.google.com/search?q=3.14");
    assert(resolveAddress("javascript:alert(1)")=="https://www.google.com/search?q=javascript%3Aalert%281%29");
    assert(resolveAddress("file:///C:/test")=="https://www.google.com/search?q=file%3A%2F%2F%2FC%3A%2Ftest");
    assert(resolveAddress("  ").empty());
    assert(completeAddress("You")=="Youtube.com");
    assert(completeAddress("spot")=="spotify.com");
    assert(completeAddress("apple m")=="apple music");
    assert(completeAddress("youtube m")=="youtube music");
    assert(completeAddress("jazz live").empty());
    assert(completeAddress("https://").empty());
    for(int w=480;w<=3840;++w){
        const auto bar=browserToolbarGeometry(w);
        int right=0;
        const auto fit=[&](Bounds b){
            assert(b.x>=right&&b.y==4&&b.h==browserToolbarControlHeight&&b.w>0);
            assert(b.x+b.w<=w-6);right=b.x+b.w;
        };
        for(auto b:bar.navigation)fit(b);
        fit(bar.address);assert(bar.address.w>=100);
        fit(bar.shields);
        fit(bar.more);
        fit(bar.close);
        // Shield has one fixed toolbar hit target; placement actions still live in More.
        assert(bar.shields.w==30&&bar.address.w==w-257);
        assert(right==w-6);
        // Device-pixel projection of logical geometry at common Windows scale factors.
        // This proves rounding and non-overlap, not actual monitor DPI transitions.
        for(int pct:{100,125,150,175,200}){
            const auto px=[pct](int v){return (v*pct+50)/100;};
            int edge=0;
            const auto checkPixels=[&](Bounds q){
                assert(px(q.x)>=edge&&px(q.x+q.w)<=px(w));
                assert(px(q.y+q.h)-px(q.y)==px(4+browserToolbarControlHeight)-px(4));
                edge=px(q.x+q.w);
            };
            for(auto q:bar.navigation)checkPixels(q);
            checkPixels(bar.address);checkPixels(bar.shields);checkPixels(bar.more);checkPixels(bar.close);
        }
    }
    BrowserWorkspaceLayout s;
    assert((s.geometry(1920,936).mixer==Bounds{0,0,1920,936}));
    s.toggle();
    const auto right=s.geometry(1920,936);
    assert((right.browser==Bounds{964,0,956,936}));
    assert((right.mixer==Bounds{0,0,956,936}));
    const auto below=belowMixerRibbon(right,76);
    assert((below.browser==Bounds{964,76,956,860}));
    assert((below.splitter==Bounds{956,76,8,860}));
    assert(below.mixer==right.mixer);
    assert((nativePaneBelowRibbon(below.mixer,76)==Bounds{0,76,956,860}));
    assert(belowMixerRibbon(right,-5)==right);
    // DLMS owns the full-height mixer pane and dock with zero ribbon.
    // Restoring Mixer must use the same persisted split and full ribbon.
    assert(belowMixerRibbon(right,0)==right);
    assert(dockedBody(belowMixerRibbon(right,0)).y==0);
    assert(dockedBody(belowMixerRibbon(right,0)).h==right.browser.h);
    assert(belowMixerRibbon(right,76)==below);
    assert(dockedBody(belowMixerRibbon(right,1800))==Bounds{});
    const auto laptop=s.geometry(1059,800);
    assert(laptop.browser.w==526&&laptop.mixer.w==525);
    assert((dockedBody(belowMixerRibbon(laptop,76))==Bounds{525,76,534,724}));
    s.dock(DockSide::left);
    const auto left=s.geometry(1920,936);
    assert((left.browser==Bounds{0,0,956,936}));
    assert((left.mixer==Bounds{964,0,956,936}));
    assert((nativePaneBelowRibbon(left.mixer,76)==Bounds{964,76,956,860}));
    s.dock(DockSide::right);
    assert(s.ratioForDivider(1920,544)==7155);
    s.restoreRatio(s.ratioForDivider(1920,544));
    assert(s.geometry(1920,936).browser.w==1368);
    s.dock(DockSide::left);
    assert(s.geometry(1920,936).browser.w==1368);
    s.restoreRatio(s.ratioForDivider(1920,852));
    assert(s.geometry(1920,936).mixer.w==1060);
    const auto leftBelow=belowMixerRibbon(left,61); // 76 CSS px at 80% zoom
    assert((leftBelow.browser==Bounds{0,61,956,875}));
    assert((leftBelow.splitter==Bounds{956,61,8,875}));
    assert(leftBelow.mixer==left.mixer);
    assert((dockedBody(leftBelow)==Bounds{0,61,964,875}));
    const auto saved=s.browserRatio;
    s.undock();assert(s.geometry(1920,936).floating);
    assert(belowMixerRibbon(s.geometry(1920,936),76)==s.geometry(1920,936));
    assert(dockedBody(belowMixerRibbon(s.geometry(1920,936),76)).w==0);
    s.hide();assert(!s.geometry(1920,936).floating);
    assert(dockedBody(belowMixerRibbon(s.geometry(1920,936),76)).w==0);
    s.toggle();assert(s.geometry(1920,936).floating);
    s.dockBack();assert(s.side==DockSide::left&&s.browserRatio==saved);
    assert(s.geometry(700,936).floating&&s.browserRatio==saved);
    assert(!s.geometry(1920,936).floating);
    s.restoreRatio(-1);assert(s.browserRatio==s.defaultRatio);
    for(auto side:{DockSide::left,DockSide::right}){
        s.dock(side);
        for(int w=776;w<=3840;++w){
            for(int x:{-20,0,w/2,w,w+20}){
                s.restoreRatio(s.ratioForDivider(w,x));
                const auto g=s.geometry(w,600);
                assert(!g.floating&&g.browser.w>=480&&g.mixer.w>=288);
                assert(g.browser.w+g.mixer.w+g.splitter.w==w);
                assert(g.browser.h==600&&g.mixer.h==600);
                if(side==DockSide::left)assert(g.browser.x==0&&g.splitter.x==g.browser.w&&g.mixer.x==g.splitter.x+8);
                else assert(g.mixer.x==0&&g.splitter.x==g.mixer.w&&g.browser.x==g.splitter.x+8);
            }
        }
    }
}
