// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <utility>

namespace armix::native_mixer {
// Native modeless Shields panel: the BrowserRuntime receipt owns every
// active state. The site JavaScript policy is independent of the ad filter.
// Phishing uses independent, bounded local-domain reputation; fingerprinting needs native Blink integration.
class BrowserShieldsPanel final : public juce::Component, private juce::Timer {
public:
    static constexpr int panelWidth=354, expandedHeight=527, collapsedHeight=283;
    struct State {
        juce::String host, status, count, detail, button, siteToken, siteLabel, siteButton, siteHint, counter, scriptUrl;
        juce::StringArray blockedUrls;
        bool blockedAvailable=false,blockedIncomplete=false;
        bool canToggle=false, active=false, canInspect=false, canEditSite=false, siteSupported=false,siteInherited=true,globalActive=false,canToggleGlobal=false, scriptAvailable=false, scriptBlocked=false, scriptPending=false,
             cookieAvailable=false,cookieBlocked=false,cookiePending=false,cookieLocked=false,
             phishingAvailable=false,phishingEnabled=false,phishingPending=false,earlyPending=false;
        bool operator==(const State&)const=default;
    };
private:
    static constexpr int counterY=96, hintY=164, contentTop=187;
    static constexpr juce::uint32 body=0xff292d2f,tile=0xff353a3c,line=0xff42494b,
        ink=0xffe1e6e7,muted=0xffa4afb1,dim=0xff7d898c,activeGreen=0xff29f960,off=0xff495254,lcd=0xff11191c,readback=0xffa3ebf5;
    // Lucide icons (ISC; source snapshot b13ca521ef61ef05e1ec08b9535d45e082168c6d).
    static constexpr const char* globeSvg=R"SVG(<svg   xmlns="http://www.w3.org/2000/svg"   width="24"   height="24"   viewBox="0 0 24 24"   fill="none"   stroke="#E9E9EE"   stroke-width="2"   stroke-linecap="round"   stroke-linejoin="round" >   <circle cx="12" cy="12" r="10" />   <path d="M12 2a14.5 14.5 0 0 0 0 20 14.5 14.5 0 0 0 0-20" />   <path d="M2 12h20" /> </svg> )SVG";
    static constexpr const char* circle_question_markSvg=R"SVG(<svg   xmlns="http://www.w3.org/2000/svg"   width="24"   height="24"   viewBox="0 0 24 24"   fill="none"   stroke="#E9E9EE"   stroke-width="2"   stroke-linecap="round"   stroke-linejoin="round" >   <circle cx="12" cy="12" r="10" />   <path d="M9 9.5a3 2.5 0 0 1 6 0c0 2-2 2-3 3.5" />   <path d="M12 17h.01" /> </svg> )SVG";
    static constexpr const char* share_2Svg=R"SVG(<svg   xmlns="http://www.w3.org/2000/svg"   width="24"   height="24"   viewBox="0 0 24 24"   fill="none"   stroke="#E9E9EE"   stroke-width="2"   stroke-linecap="round"   stroke-linejoin="round" >   <circle cx="18" cy="5" r="3" />   <circle cx="6" cy="12" r="3" />   <circle cx="18" cy="19" r="3" />   <line x1="8.59" x2="15.42" y1="13.51" y2="17.49" />   <line x1="15.41" x2="8.59" y1="6.51" y2="10.49" /> </svg> )SVG";
    static constexpr const char* chevron_upSvg=R"SVG(<svg   xmlns="http://www.w3.org/2000/svg"   width="24"   height="24"   viewBox="0 0 24 24"   fill="none"   stroke="#E9E9EE"   stroke-width="2"   stroke-linecap="round"   stroke-linejoin="round" >   <path d="m18 15-6-6-6 6" /> </svg> )SVG";
    static constexpr const char* chevron_downSvg=R"SVG(<svg   xmlns="http://www.w3.org/2000/svg"   width="24"   height="24"   viewBox="0 0 24 24"   fill="none"   stroke="#E9E9EE"   stroke-width="2"   stroke-linecap="round"   stroke-linejoin="round" >   <path d="m6 9 6 6 6-6" /> </svg> )SVG";
    static constexpr const char* chevron_rightSvg=R"SVG(<svg   xmlns="http://www.w3.org/2000/svg"   width="24"   height="24"   viewBox="0 0 24 24"   fill="none"   stroke="#E9E9EE"   stroke-width="2"   stroke-linecap="round"   stroke-linejoin="round" >   <path d="m9 18 6-6-6-6" /> </svg> )SVG";
    static juce::Colour c(juce::uint32 value){return juce::Colour(value);}
    static juce::Font font(float size,bool bold=false){
        return juce::FontOptions("Segoe UI",size,bold?juce::Font::bold:juce::Font::plain);
    }
    static void paintText(juce::Graphics& g,const juce::String& value,juce::Rectangle<int> r,float size,
                     juce::uint32 colour=ink,bool bold=false,juce::Justification align=juce::Justification::centredLeft,int lines=1){
        g.setColour(c(colour));g.setFont(font(size,bold));
        g.drawFittedText(value,r,align,lines,.82f);
    }
    static std::unique_ptr<juce::Drawable> icon(const char* svg){
        if(auto xml=juce::XmlDocument::parse(juce::String::fromUTF8(svg)))return juce::Drawable::createFromSVG(*xml);
        return {};
    }
    static void drawIcon(juce::Graphics& g,const std::unique_ptr<juce::Drawable>& asset,juce::Rectangle<float> r,float alpha=1.f){
        if(asset)asset->drawWithin(g,r,juce::RectanglePlacement::centred,alpha);
    }
    static void drawSwitch(juce::Graphics& g,juce::Rectangle<float> r,bool value,bool enabled){
        const float rad=r.getHeight()*.5f;
        const auto alpha=enabled?1.f:.48f;
        // Subtle moulded track, no blur/filter or raster dependency.
        juce::ColourGradient track(c(value?0xff12bd4e:0xff536064).withAlpha(alpha),
            r.getCentreX(),r.getY(),c(value?activeGreen:0xff849093).withAlpha(alpha),
            r.getCentreX(),r.getBottom(),false);
        g.setGradientFill(track);g.fillRoundedRectangle(r,rad);
        const float gap=2.f,diameter=r.getHeight()-2.f*gap;
        const float x=value?r.getRight()-gap-diameter:r.getX()+gap;
        auto knob=juce::Rectangle<float>(x,r.getY()+gap,diameter,diameter);
        // Two fixed contact shadows sit BELOW the sculpted white cap.
        g.setColour(juce::Colours::black.withAlpha(enabled?.15f:.07f));
        g.fillEllipse(knob.translated(0,1.5f).expanded(.35f));
        g.setColour(juce::Colours::black.withAlpha(enabled?.27f:.10f));
        g.fillEllipse(knob.translated(0,1.f));
        g.setColour(juce::Colours::white.withAlpha(enabled?.98f:.40f));
        g.fillEllipse(knob);
        auto face=knob.reduced(.8f);
        juce::ColourGradient cap(c(0xffe4ebeb).withAlpha(enabled?1.f:.46f),
            face.getX(),face.getY(),juce::Colours::white.withAlpha(enabled?1.f:.46f),
            face.getRight(),face.getBottom(),false);
        g.setGradientFill(cap);g.fillEllipse(face);
    }
    class Control final:public juce::Button {
    public:
        enum Kind{master,toggle,help,copy,advanced,global,inspect,counter,back};
        Control(Kind kind,juce::String title):juce::Button(title),kind_(kind){
            setTitle(title);setWantsKeyboardFocus(true);setMouseCursor(juce::MouseCursor::PointingHandCursor);
            if(kind==help)glyph_=icon(circle_question_markSvg);
            if(kind==counter||kind==back)glyph_=icon(chevron_rightSvg);
            if(kind==copy)glyph_=icon(share_2Svg);
            if(kind==advanced){glyph_=icon(chevron_upSvg);alt_=icon(chevron_downSvg);}
            if(kind==global){glyph_=icon(globeSvg);alt_=icon(chevron_rightSvg);}
        }
        void paintButton(juce::Graphics& g,bool over,bool down)override{
            auto r=getLocalBounds().toFloat();
            if(kind_==master||kind_==toggle){
                // Same moulded style; the global switch is one visual size larger.
                drawSwitch(g,kind_==master?r.withSizeKeepingCentre(56.f,28.f):r.reduced(1.f),getToggleState(),isEnabled());
                return;
            }
            if(kind_==counter){
                if(over&&isEnabled()){g.setColour(juce::Colours::white.withAlpha(.06f));g.fillRoundedRectangle(r,7.f);}
                drawIcon(g,glyph_,{r.getRight()-19,r.getCentreY()-7,14,14},isEnabled()?1.f:0.f);return;
            }
            if(kind_==back){
                if(over){g.setColour(c(tile));g.fillRoundedRectangle(r,6.f);}
                g.setColour(c(ink));juce::Path arrow;arrow.startNewSubPath(20.f,9.f);arrow.lineTo(12.f,17.f);arrow.lineTo(20.f,25.f);g.strokePath(arrow,juce::PathStrokeType(2.f));return;
            }
            auto background=c(tile);
            if(over&&isEnabled())background=background.brighter(down?.13f:.06f);
            g.setColour(background);
            if(kind_==advanced||kind_==global)g.fillRect(r);
            else g.fillRoundedRectangle(r,7.f);
            if(kind_==help||kind_==copy)drawIcon(g,glyph_,r.withSizeKeepingCentre(24,24));
            if(kind_==advanced){
                paintText(g,"Pengaturan lanjutan",getLocalBounds().reduced(16,0).withTrimmedRight(28),15,ink,true);
                auto ring=juce::Rectangle<float>(r.getRight()-40,10,22,22);
                g.setColour(c(off));g.fillEllipse(ring);
                drawIcon(g,getToggleState()?glyph_:alt_,ring.reduced(3));
            }
            if(kind_==global){
                drawIcon(g,glyph_,{16,7,20,20});
                paintText(g,"Ubah default Shields global",{46,0,getWidth()-86,getHeight()},13,ink);
                drawIcon(g,alt_,{float(getWidth()-40),8,18,18});
            }
            if(kind_==inspect)paintText(g,"Periksa halaman",getLocalBounds(),12,ink,false,juce::Justification::centred);
        }
    private: Kind kind_;std::unique_ptr<juce::Drawable> glyph_,alt_;
    };
public:
    BrowserShieldsPanel(std::function<State()> read, std::function<bool()> toggle,
                        std::function<void()> inspect={},
                        std::function<void(const juce::String&,int)> editSite={},
                        std::function<void(const juce::String&,bool)> editScript={},
                        std::function<void(bool)> editCookie={},std::function<void(bool)> editPhishing={})
        :read_(std::move(read)),toggle_(std::move(toggle)),inspect_(std::move(inspect)),editSite_(std::move(editSite)),editScript_(std::move(editScript)),editCookie_(std::move(editCookie)),editPhishing_(std::move(editPhishing)){
        setTitle("Perlindungan Browser");
        setDescription("Perlindungan iklan dan pelacak per situs; default global terpisah.");
        setOpaque(false);
        const auto flip=[this]{
            if(!read_||!read_().canToggleGlobal)return;
            if(toggle_&&toggle_())holdUntil_=juce::Time::getMillisecondCounter()+500u;
            timerCallback();
        };
        defaultsButton_.onClick=flip;
        const auto siteFlip=[this]{
            if(!state_.canToggle||!editSite_||shownSiteToken_.isEmpty())return;
            editSite_(shownSiteToken_,state_.active?1:2);timerCallback();
        };
        toggleButton_.onClick=siteFlip;trackerButton_.onClick=siteFlip;
        helpButton_.onClick=[this]{helpExpanded_=!helpExpanded_;relayout();};
        blockedButton_.onClick=[this]{if(state_.blockedAvailable){showBlocked_=true;relayout();}};
        backButton_.onClick=[this]{showBlocked_=false;relayout();};
        addChildComponent(blockedButton_);addChildComponent(backButton_);
        copyButton_.onClick=[this]{
            if(!read_)return;
            auto s=read_();
            juce::SystemClipboard::copyTextToClipboard(s.host+"\n"+s.status+"\n"+s.count+"\n"+s.detail);
            copyUntil_=juce::Time::getMillisecondCounter()+1600u;repaint(16,hintY,322,19);
        };
        advancedButton_.setToggleState(true,juce::dontSendNotification);
        advancedButton_.onClick=[this]{
            advancedExpanded_=!advancedExpanded_;
            advancedButton_.setToggleState(advancedExpanded_,juce::dontSendNotification);relayout();
        };
        globalButton_.onClick=[this]{globalExpanded_=!globalExpanded_;relayout();};
        inspectButton_.onClick=[this]{if(inspect_&&read_&&read_().canInspect)inspect_();};
        siteButton_.onClick=[this]{if(editSite_&&shownSiteToken_.isNotEmpty()&&!state_.siteInherited)editSite_(shownSiteToken_,0);timerCallback();};
        for(auto* control:{&toggleButton_,&helpButton_,&copyButton_,&advancedButton_,&globalButton_})addAndMakeVisible(*control);
        scriptButton_.onClick=[this]{if(editScript_&&state_.scriptAvailable)editScript_(state_.scriptUrl,!state_.scriptBlocked);timerCallback();};
        cookieButton_.onClick=[this]{if(editCookie_&&state_.cookieAvailable)editCookie_(!state_.cookieBlocked);timerCallback();};
        phishingButton_.onClick=[this]{if(editPhishing_&&state_.phishingAvailable)editPhishing_(!state_.phishingEnabled);timerCallback();};
        for(auto* control:{&trackerButton_,&siteButton_,&scriptButton_,&inspectButton_,&defaultsButton_,&cookieButton_,&phishingButton_})addChildComponent(control);
        relayout();timerCallback();startTimerHz(4);
    }
    ~BrowserShieldsPanel() override {stopTimer();}
    void visibilityChanged()override{
        if(isShowing())timerCallback();
    }
    void paint(juce::Graphics& g)override{
        const auto box=getLocalBounds();
        g.setColour(c(body));g.fillRoundedRectangle(box.toFloat(),12.f);
        if(showBlocked_){paintBlocked(g);return;}
        drawIcon(g,hostIcon_,{27,20,22,22});
        paintText(g,state_.host,{54,16,277,28},19,ink,true,juce::Justification::centredLeft);
        const auto status=state_.earlyPending?juce::String("Shields menunggu refresh"):state_.status;
        paintText(g,status,{16,52,258,34},15,ink,true,juce::Justification::centredLeft);
        g.setColour(c(lcd));g.fillRoundedRectangle(16.f,float(counterY),188.f,64.f,7.f);
        paintText(g,state_.counter.isNotEmpty()?state_.counter:juce::String::fromUTF8("\xe2\x80\x94"),{24,counterY,70,64},30,readback,false,juce::Justification::centred);
        paintText(g,state_.blockedAvailable?"Diblokir\ndi situs ini":"Diblokir\nsesi Browser",{94,counterY,90,64},12,ink,false,juce::Justification::centredLeft,2);
        paintText(g,copyUntil_?"Ringkasan disalin.":state_.earlyPending?"Klik refresh untuk menerapkan semua Shields.":"Jika situs bermasalah, coba nonaktifkan Shields.",
             {16,hintY,322,19},11,muted,false,juce::Justification::centred);
        int y=contentTop;
        if(helpExpanded_){
            g.setColour(c(tile));g.fillRoundedRectangle(16.f,float(y),322.f,66.f,7.f);
            paintText(g,state_.detail,{25,y+3,state_.canInspect?206:302,60},12,ink,false,juce::Justification::centredLeft,3);
            y+=72;
        }
        y+=42;
        if(advancedExpanded_){
            paintText(g,state_.host.toUpperCase(),{16,y,322,26},11,muted);
            y+=26;
            drawRow(g,y,"Blokir iklan & pelacak di situs ini");y+=38;
            g.setColour(c(line));g.fillRect(16,y,322,1);
            paintText(g,"Blokir domain phishing",{16,y+1,242,20},13,state_.phishingAvailable?ink:muted);
            paintText(g,state_.phishingPending?"Memeriksa daftar...":state_.phishingAvailable?
                "Daftar lokal global; bukan Safe Browsing.":"Daftar tidak tersedia atau kedaluwarsa.",{16,y+20,270,15},10,dim);
            if(!state_.phishingAvailable)drawSwitch(g,{294,float(y+8),44,22},false,false);
            y+=38;
            g.setColour(c(line));g.fillRect(16,y,322,1);
            // Script blocking is an explicit restrictive policy, not ad protection.
            // On known media sites, make the likely breakage/recovery obvious without changing user preferences.
            const auto host=state_.host.toLowerCase();
            const bool streaming=host=="youtube.com"||host.endsWith(".youtube.com")||host=="youtu.be"||
                host=="spotify.com"||host.endsWith(".spotify.com")||host=="music.apple.com";
            paintText(g,"Matikan JavaScript (mode ketat)",{16,y+1,242,20},13,state_.scriptAvailable?ink:muted);
            const auto scriptHint=state_.scriptPending?juce::String("Memeriksa aturan situs..."):!state_.scriptAvailable?
                juce::String("Belum tersedia"):streaming?(state_.scriptBlocked?
                juce::String("Video offline? Matikan, lalu refresh."):juce::String("Biarkan OFF untuk pemutar media.")):
                juce::String("ON dapat merusak fungsi halaman.");
            paintText(g,scriptHint,{16,y+20,270,15},10,streaming&&state_.scriptBlocked?0xffffbe70:dim);
            if(!state_.scriptAvailable)drawSwitch(g,{294,float(y+8),44,22},false,false);
            y+=38;
            drawRow(g,y,"Blokir fingerprinting",true);y+=38;
            drawRow(g,y,"Gunakan default global",false,42);
            if(!state_.canEditSite)drawSwitch(g,{294,float(y+10),44,22},state_.siteInherited,false);
            y+=42;
            paintText(g,state_.siteHint.isNotEmpty()?state_.siteHint:"Perlindungan per situs belum tersedia.",
                 {16,y,322,24},10,muted,false,juce::Justification::centredLeft,2);y+=24;
        }
        paintText(g,"PENGATURAN GLOBAL",{16,y,322,20},11,muted);
        y+=54;
        if(globalExpanded_){
            drawRow(g,y,"Default Shields global",false,38);y+=38;
            g.setColour(c(line));g.fillRect(16,y,322,1);
            paintText(g,"Blokir cookie pihak ketiga",{16,y+1,242,20},13,state_.cookieAvailable?ink:muted);
            paintText(g,state_.cookiePending?"Memeriksa pengaturan...":state_.cookieLocked?"Diatur oleh kebijakan browser.":
                state_.cookieAvailable?"Global; login atau video bisa terganggu.":"Belum tersedia",{16,y+20,270,15},10,dim);
            if(!state_.cookieAvailable)drawSwitch(g,{294,float(y+8),44,22},state_.cookieBlocked,false);
        }
    }
    void resized()override{
        if(showBlocked_){backButton_.setBounds(12,15,34,34);return;}
        blockedButton_.setBounds(16,counterY,188,64);
        toggleButton_.setBounds(276,51,66,36);helpButton_.setBounds(208,counterY,62,64);copyButton_.setBounds(274,counterY,64,64);
        int y=contentTop;if(helpExpanded_){inspectButton_.setBounds(242,y+19,86,28);y+=72;}
        advancedButton_.setBounds(0,y,354,42);y+=42;
        if(advancedExpanded_){
            y+=26;trackerButton_.setBounds(294,y+8,44,22);phishingButton_.setBounds(294,y+8+38,44,22);scriptButton_.setBounds(294,y+8+38*2,44,22);y+=38*4;
            siteButton_.setBounds(294,y+10,44,22);y+=42+24;
        }
        y+=20;globalButton_.setBounds(0,y,354,34);y+=34;
        if(globalExpanded_){defaultsButton_.setBounds(294,y+8,44,22);cookieButton_.setBounds(294,y+46,44,22);}
    }
private:
    void paintBlocked(juce::Graphics& g){
        paintText(g,"Iklan dan pelacak ("+state_.counter+")",{54,12,286,26},17,ink,true);
        paintText(g,state_.host,{54,38,286,20},13,muted);
        g.setColour(c(line));g.fillRect(0,69,getWidth(),1);
        if(!state_.blockedAvailable||state_.blockedUrls.isEmpty()){
            paintText(g,state_.blockedAvailable?"Belum ada permintaan yang diblokir.":"Daftar belum tersedia.",{16,82,322,66},14,muted,false,juce::Justification::centred,2);
        }else for(int i=0;i<state_.blockedUrls.size();++i){
            const int y=77+i*28;g.setColour(c(activeGreen));g.fillEllipse(18.f,float(y+12),4.f,4.f);
            const auto url=state_.blockedUrls[i];
            g.setColour(c(ink));g.setFont(font(12));g.drawText(url,juce::Rectangle<int>{30,y,304,28},juce::Justification::centredLeft,true);
        }
        paintText(g,state_.blockedIncomplete?"Daftar mungkin tidak lengkap.":"8 URL terbaru; parameter pribadi disembunyikan.",{16,getHeight()-34,322,23},11,muted,false,juce::Justification::centred,2);
    }
    void drawRow(juce::Graphics& g,int y,const juce::String& label,bool unavailable=false,int h=38){
        g.setColour(c(line));g.fillRect(16,y,322,1);
        paintText(g,label,{16,y+1,242,unavailable?20:h-2},13,unavailable?muted:ink);
        if(unavailable){
            paintText(g,"Belum tersedia",{16,y+20,220,15},10,dim);
            drawSwitch(g,{294,float(y+8),44,22},false,false);
        }
    }
    void relayout(){
        const auto height=showBlocked_?std::max(176,120+28*state_.blockedUrls.size()):(advancedExpanded_?expandedHeight:collapsedHeight)+(helpExpanded_?72:0)+(globalExpanded_?76:0);
        setSize(panelWidth,height);
        resized();refreshVisibility();repaint();
    }
    void refreshVisibility(){
        for(auto* control:{&toggleButton_,&helpButton_,&copyButton_,&advancedButton_,&globalButton_})control->setVisible(!showBlocked_);
        blockedButton_.setVisible(!showBlocked_&&state_.blockedAvailable);
        backButton_.setVisible(showBlocked_);
        if(showBlocked_){for(auto* control:{&trackerButton_,&siteButton_,&scriptButton_,&inspectButton_,&defaultsButton_,&cookieButton_,&phishingButton_})control->setVisible(false);return;}
        inspectButton_.setVisible(helpExpanded_&&state_.canInspect&&bool(inspect_));
        trackerButton_.setVisible(advancedExpanded_);
        phishingButton_.setVisible(advancedExpanded_&&state_.phishingAvailable&&bool(editPhishing_));
        scriptButton_.setVisible(advancedExpanded_&&state_.scriptAvailable&&bool(editScript_));
        siteButton_.setVisible(advancedExpanded_&&state_.canEditSite&&bool(editSite_));
        defaultsButton_.setVisible(globalExpanded_);
        cookieButton_.setVisible(globalExpanded_&&state_.cookieAvailable&&bool(editCookie_));
    }
    void timerCallback()override{
        if(getParentComponent()!=nullptr&&!isShowing())return;
        const auto s=read_?read_():State{};
        const auto now=juce::Time::getMillisecondCounter();
        const bool waiting=holdUntil_!=0&&static_cast<juce::int32>(holdUntil_-now)>0;
        if(!waiting)holdUntil_=0;
        bool changed=!(s==state_);
        const auto layoutChanged=showBlocked_&&s.blockedUrls.size()!=state_.blockedUrls.size();
        state_=s;
        if(copyUntil_!=0&&static_cast<juce::int32>(copyUntil_-now)<=0){copyUntil_=0;changed=true;}
        for(auto* control:{&toggleButton_,&trackerButton_}){
            control->setToggleState(s.active,juce::dontSendNotification);
            control->setEnabled(s.canToggle&&!s.earlyPending);
        }
        defaultsButton_.setToggleState(s.globalActive,juce::dontSendNotification);
        defaultsButton_.setEnabled(s.canToggleGlobal&&!waiting);
        scriptButton_.setToggleState(s.scriptBlocked,juce::dontSendNotification);
        cookieButton_.setToggleState(s.cookieBlocked,juce::dontSendNotification);
        phishingButton_.setToggleState(s.phishingEnabled,juce::dontSendNotification);
        shownSiteToken_=s.canEditSite?s.siteToken:juce::String{};
        siteButton_.setToggleState(s.siteInherited,juce::dontSendNotification);
        siteButton_.setEnabled(s.canEditSite&&!s.siteInherited);
        refreshVisibility();
        if(layoutChanged)relayout();else if(changed)repaint();
    }
    std::function<State()> read_;std::function<bool()> toggle_;std::function<void()> inspect_;
    std::function<void(const juce::String&,int)> editSite_;
    std::function<void(const juce::String&,bool)> editScript_;
    std::function<void(bool)> editCookie_,editPhishing_;
    State state_;
    std::unique_ptr<juce::Drawable> hostIcon_=icon(globeSvg);
    Control toggleButton_{Control::master,"Ubah perlindungan iklan situs ini"},
        helpButton_{Control::help,"Lihat detail perlindungan"},copyButton_{Control::copy,"Salin ringkasan Shields"},
        advancedButton_{Control::advanced,"Pengaturan lanjutan"},
        trackerButton_{Control::toggle,"Ubah filter iklan dan pelacak situs ini"},
        phishingButton_{Control::toggle,"Proteksi domain phishing global dari daftar lokal"},
        scriptButton_{Control::toggle,"Matikan JavaScript situs ini; pemblokir iklan terpisah"},
        siteButton_{Control::toggle,"Gunakan default global untuk situs ini (berlaku setelah refresh)"},
        globalButton_{Control::global,"Pengaturan default global"},
        cookieButton_{Control::toggle,"Blokir cookie pihak ketiga global; login atau video dapat terganggu"},
        defaultsButton_{Control::toggle,"Default Shields global"},
        inspectButton_{Control::inspect,"Periksa filter pada halaman aktif"},
        blockedButton_{Control::counter,"Lihat daftar permintaan situs yang diblokir"},
        backButton_{Control::back,"Kembali ke Shields"};
    juce::String shownSiteToken_;
    bool advancedExpanded_=true,helpExpanded_=false,globalExpanded_=false,showBlocked_=false;
    juce::uint32 holdUntil_=0,copyUntil_=0;
};
}
