// SPDX-License-Identifier: AGPL-3.0-only
#include "../../src/browser/BrowserShieldsPanel.h"
#include "../../src/browser/BrowserShieldsChrome.h"
#include <iostream>

using Panel=armix::native_mixer::BrowserShieldsPanel;
static juce::Button* control(Panel& p,const juce::String& title){
    for(auto* c:p.getChildren())
        if(auto* b=dynamic_cast<juce::Button*>(c);b&&b->getTitle()==title)return b;
    return nullptr;
}
static bool capture(Panel& p,const juce::File& dest){
    auto image=p.createComponentSnapshot(p.getLocalBounds(),true,1.0f);
    if(!image.isValid()||image.getWidth()!=Panel::panelWidth||image.getHeight()!=p.getHeight())return false;
    juce::FileOutputStream file(dest);
    juce::PNGImageFormat png;
    return file.openedOk()&&png.writeImageToStream(image,file);
}
int main(int argc,char** argv){
    juce::ScopedJuceInitialiser_GUI gui;
    if(argc!=2)return 2;
    auto out=juce::File(juce::String::fromUTF8(argv[1]));
    if(!out.createDirectory().wasOk())return 3;
    Panel::State s;
    s.host="www.radio-singapore.com";s.status="Filter global aktif";
    s.count="17 permintaan diblokir";s.counter="17";
    s.detail="Skrip halaman terdaftar; iklan video belum terverifikasi.";
    s.siteToken="1:https://www.radio-singapore.com/";
    s.siteLabel="Situs ini";s.siteButton="Kecualikan situs ini";
    s.siteHint="Pengecualian berlaku saat ArSonMiX dibuka ulang.";
    s.active=true;s.canToggle=true;s.canEditSite=true;s.canInspect=true;s.siteSupported=true;s.canToggleGlobal=true;s.globalActive=true;
    int toggles=0,inspections=0,edits=0,intent=-1;
    juce::String editToken;
    const auto read=[&]{return s;};
    const auto toggle=[&]{++toggles;return true;};
    const auto inspect=[&]{++inspections;};
    const auto site=[&](const juce::String& t,int i){++edits;editToken=t;intent=i;s.siteInherited=i==0;s.earlyPending=true;};
    Panel p(read,toggle,inspect,site);
    auto* master=control(p,"Ubah perlindungan iklan situs ini");
    auto* tracker=control(p,"Ubah filter iklan dan pelacak situs ini");
    auto* adv=control(p,"Pengaturan lanjutan");
    auto* help=control(p,"Lihat detail perlindungan");
    auto* probe=control(p,"Periksa filter pada halaman aktif");
    auto* exception=control(p,"Gunakan default global untuk situs ini (berlaku setelah refresh)");
    auto* global=control(p,"Pengaturan default global");
    auto* defaults=control(p,"Default Shields global");
    if(!master||!tracker||!adv||!help||!probe||!exception||!global||!defaults)return 4;
    if(!master->getToggleState()||!tracker->getToggleState()||!master->isEnabled()||
       p.getHeight()!=Panel::expandedHeight||probe->isVisible()||defaults->isVisible())return 5;
    if(master->getBounds()!=juce::Rectangle<int>(276,51,66,36)||tracker->getWidth()!=44||
       !capture(p,out.getChildFile("shields-active.png")))return 6;
    const auto activeRaster=p.createComponentSnapshot(p.getLocalBounds(),true,1.0f);
    // Graduated green track and bright white raised cap, sampled away from edges.
    const auto track=activeRaster.getPixelAt(291,69),cap=activeRaster.getPixelAt(323,69);
    if(track.getGreen()<190||track.getGreen()<track.getRed()+80||track.getGreen()<track.getBlue()+60||
       cap.getRed()<220||cap.getGreen()<220||cap.getBlue()<220)return 15;
    // Calling each real button callback exercises the same production handler.
    // Async engine ACK is deliberately not fabricated.
    master->onClick();
    if(edits!=1||intent!=1||toggles!=0||!master->getToggleState()||master->isEnabled())return 7;
    exception->onClick();
    if(edits!=2||intent!=0||editToken!=s.siteToken||!exception->getToggleState())return 8;
    help->onClick();
    if(!probe->isVisible()||p.getHeight()!=Panel::expandedHeight+72)return 9;
    probe->onClick();
    if(inspections!=1||!capture(p,out.getChildFile("shields-help.png")))return 10;
    help->onClick();adv->onClick();
    if(tracker->isVisible()||exception->isVisible()||p.getHeight()!=Panel::collapsedHeight||
       !capture(p,out.getChildFile("shields-collapsed.png")))return 11;
    global->onClick();
    if(!defaults->isVisible()||p.getHeight()!=Panel::collapsedHeight+76||
       !capture(p,out.getChildFile("shields-global.png")))return 12;
    s.earlyPending=false;s.active=false;s.status="Filter global mati";s.canInspect=false;
    Panel off(read,toggle,inspect,site);
    auto* offSwitch=control(off,"Ubah perlindungan iklan situs ini");
    if(!offSwitch||offSwitch->getToggleState()||!offSwitch->isEnabled()||
       !capture(off,out.getChildFile("shields-off.png")))return 13;
    s.canToggle=false;s.canToggleGlobal=false;s.status="Filter gagal aktif";s.canEditSite=false;s.siteHint="Aturan situs belum tersedia.";s.counter.clear();
    Panel unavailable(read,toggle,inspect,site);
    auto* failSwitch=control(unavailable,"Ubah perlindungan iklan situs ini");
    if(!failSwitch||failSwitch->isEnabled()||failSwitch->getToggleState()||
       !capture(unavailable,out.getChildFile("shields-unavailable.png")))return 14;
    // Explicit site-script control consumes actual runtime receipt; it must not optimistically flip.
    s.scriptAvailable=true;s.scriptBlocked=false;s.scriptUrl="https://www.radio-singapore.com/beam-fm";
    int scriptRequests=0;juce::String scriptTarget;bool requestedBlock=false;
    Panel scriptReady(read,toggle,inspect,site,[&](const juce::String& url,bool block){++scriptRequests;scriptTarget=url;requestedBlock=block;});
    auto* script=control(scriptReady,"Matikan JavaScript situs ini; pemblokir iklan terpisah");
    if(!script||!script->isVisible()||script->getToggleState()||!capture(scriptReady,out.getChildFile("shields-script-ready.png")))return 19;
    script->onClick();
    if(scriptRequests!=1||scriptTarget!=s.scriptUrl||!requestedBlock||script->getToggleState())return 20;
    s.scriptAvailable=false;
    s.blockedAvailable=true;s.counter="3";
    s.blockedUrls={"https://googleads.g.doubleclick.net/pagead/id","https://static.doubleclick.net/instream/ad_status.js","https://www.youtube.com/pagead/fixture"};
    Panel details(read,toggle,inspect,site);
    auto* list=control(details,"Lihat daftar permintaan situs yang diblokir");
    auto* listBack=control(details,"Kembali ke Shields");
    if(!list||!listBack||!list->isVisible()||listBack->isVisible())return 21;
    list->onClick();
    if(details.getHeight()!=204||!listBack->isVisible()||list->isVisible()||
       !capture(details,out.getChildFile("shields-blocked-detail.png")))return 22;
    listBack->onClick();
    if(details.getHeight()!=Panel::expandedHeight||!list->isVisible()||listBack->isVisible())return 23;
    s.blockedAvailable=false;s.blockedUrls.clear();
    // Native CallOutBox in the production LookAndFeel: actual icon and
    // pointer geometry, no mock screenshot. Use a deterministic toolbar host.
    struct ToolbarHost final:juce::Component {
        std::unique_ptr<juce::Drawable> crest=armix::native_mixer::BrowserShieldsChrome::createIcon(true);
        void paint(juce::Graphics& g)override{
            g.fillAll(juce::Colour(0xff161b1d));
            g.setColour(juce::Colour(0xff2c3032));g.fillRect(0,0,420,36);
            g.setColour(juce::Colour(0xff11191c));g.fillRoundedRectangle(10.f,5.f,332.f,26.f,4.f);
            g.setColour(juce::Colour(0xff292d2f));g.fillRoundedRectangle(374.f,3.f,32.f,29.f,5.f);
            if(crest)crest->drawWithin(g,{378,5,24,24},juce::RectanglePlacement::centred,1.f);
        }
    } host;
    host.setSize(420,680);
    s.active=true;s.canToggle=true;s.canEditSite=true;s.status="Filter global aktif";s.counter="17";
    s.siteHint="Pengecualian berlaku saat ArSonMiX dibuka ulang.";
    Panel anchored(read,toggle,inspect,site);
    armix::native_mixer::BrowserShieldsChrome chrome;
    const juce::Rectangle<int> anchor(374,3,32,29);
    juce::CallOutBox callout(anchored,anchor,&host);
    callout.setLookAndFeel(&chrome);callout.setArrowSize(chrome.arrowSize);
    callout.updatePosition(anchor,host.getLocalBounds());
    callout.setVisible(true);
    if(!host.crest||!callout.getBounds().intersects(anchor.expanded(12)))return 16;
    const auto anchoredImage=host.createComponentSnapshot(host.getLocalBounds(),true,1.0f);
    juce::FileOutputStream anchoredFile(out.getChildFile("shields-anchored.png"));
    juce::PNGImageFormat png;
    if(!anchoredImage.isValid()||!anchoredFile.openedOk()||!png.writeImageToStream(anchoredImage,anchoredFile))return 17;
    // Check a vertical band at the real CallOutBox left edge, clear of the
    // crest, text and counter. This proves the perimeter is actually rendered.
    int cyanPixels=0;
    const auto bounds=callout.getBounds().getIntersection(host.getLocalBounds());
    for(int y=bounds.getY()+90;y<juce::jmin(bounds.getBottom()-25,bounds.getY()+320);++y)
        for(int x=bounds.getX();x<juce::jmin(bounds.getRight(),bounds.getX()+23);++x){
            const auto pixel=anchoredImage.getPixelAt(x,y);
            if(pixel.getBlue()>110&&pixel.getGreen()>pixel.getRed()+32)++cyanPixels;
        }
    if(cyanPixels<75)return 18;
    callout.setLookAndFeel(nullptr);
    std::cout<<"SHIELDS_NATIVE_LAYOUT_RECEIPT_PASS states=7 acknowledged=1 siteToken=1 anchor=1\n";
    return 0;
}
