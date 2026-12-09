// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../LiveAudioEngine.h"
#include "../ArSonWindowChrome.h"
#include "../NativeOwnedFloatingWindow.h"
#include "../MixerLedMeter.h"
#include "DlmsWorkspaceLayout.h"
#include "../../engine/lms/OfflineSpeakerEditor.h"
#include <BinaryData.h>
#include <charconv>

namespace armix::lms::ui {
// UI owns only selection, gesture and viewport state. Native session owns DSP
// parameters, exact device routes and callback readback. No local audio graph.
class NativeDlmsWorkspace final : public juce::Component, private juce::Timer {
    using Stage=armix::lms::LiveSpeakerOutputStage;
    using R=juce::Rectangle<int>;
    using Editor=armix::lms::OfflineSpeakerEditor;
    using Draft=armix::lms::OfflineSpeakerDraft;
    LiveAudioEngine& engine_;
    juce::Image knob_,cap_,brushed_,keySprites_,pflSprites_;
    R cachedPlot_{};std::vector<double> cachedSplits_;int cachedWays_=0;
    bool filterOverlay_=false;
    armix::ui::meter::PortraitLedPainter led_;
    std::array<armix::ui::meter::LaneState,32> lanes_{};
    int rows_=10;
    std::array<armix::ui::meter::LaneState,2> mainLanes_{};
    std::uint64_t mainEpoch_=0,mainFrame_=0;
    bool compEditor_=false;
    std::array<juce::Path,16> curves_{},fills_{};
    Geometry geo_{};
    Stage::Readback read_{};
    std::uint64_t designRev_=0,gestureRev_=0,menuRev_=0,menuEpoch_=0;
    double graphRate_=0.,lastFrameMs_=-1.,gainStart_=0.;
    int first_=0,offset_=0,split_=-1,selectedSplit_=0,trim_=-1,startY_=0,startOffset_=0,menuScroll_=0;
    bool knobDrag_=false;double knobStartHz_=0.;
    bool focus_=false,linked_=true,divider_=false;
    std::string trimId_,menuId_,selectedOutput_;
    std::vector<LiveDryRoutingLab::DlmsPort> menuPorts_;
    juce::String notice_;
    // Custom owned inspector; selection and entry are presentation only.
    // All accepted edits still pass through the native session revision.
    std::string dspId_;
    juce::TextEditor numeric_;
    enum class Field {gain,delay,ceiling,frequency,q,peqGain,boundary,compThreshold,compRatio,compAttack,compRelease,compKnee,compMakeup,compMix};
    Field field_=Field::gain;
    int fieldBand_=0;
    std::uint64_t entryRev_=0;
    bool entryActive_=false;
    static juce::Image asset(const char* name){
        for(int i=0;i<BinaryData::namedResourceListSize;++i)
            if(juce::String(BinaryData::getNamedResourceOriginalFilename(BinaryData::namedResourceList[i]))==name){
                int size=0;const auto* bytes=BinaryData::getNamedResource(BinaryData::namedResourceList[i],size);
                return juce::ImageFileFormat::loadFrom(bytes,static_cast<std::size_t>(size));
            }
        return {};
    }
    static R rect(Rect r){return {r.x,r.y,r.w,r.h};}
    static juce::Colour colour(int n){
        constexpr std::array<unsigned,8> v{0xffefa64b,0xff73cf83,0xff4ac8ec,0xffba9af5,0xffe98688,0xff74b9ae,0xffd3ce7a,0xff87a8df};
        return juce::Colour(v[static_cast<std::size_t>(std::max(0,n))%v.size()]);
    }
    static juce::String band(int n,int ways){
        if(ways==4&&n>=0&&n<4){constexpr const char* names[]{"SUB","LOW","MID","HIGH"};return names[n];}
        return "WAY "+juce::String(n+1);
    }
    static void text(juce::Graphics& g,const juce::String& s,R r,float size=12.f,juce::Colour c=juce::Colour(0xffc2d2d8),juce::Justification j=juce::Justification::centredLeft){
        g.setColour(c);g.setFont(size);g.drawFittedText(s,r,j,1);
    }
    static void face(juce::Graphics& g,R r,juce::Colour c=juce::Colour(0xff364149)){
        g.setGradientFill(juce::ColourGradient(c.brighter(.12f),0.f,float(r.getY()),c.darker(.45f),0.f,float(r.getBottom()),false));
        g.fillRoundedRectangle(r.toFloat(),3.f);
        g.setColour(juce::Colour(0xff12191e));g.drawRoundedRectangle(r.toFloat().reduced(.5f),3.f,1.f);
    }
    static void key(juce::Graphics& g,R r,const juce::String& s,bool on=false){
        const auto rr=r.toFloat().reduced(.5f);
        g.setColour(juce::Colours::black.withAlpha(.65f));g.fillRoundedRectangle(rr.translated(0,2),r.getHeight()*.48f);
        juce::ColourGradient gr(juce::Colour(on?0xff4fa6bf:0xff344b56),0,float(r.getY()),juce::Colour(0xff101b20),0,float(r.getBottom()),false);
        gr.addColour(.16,juce::Colour(on?0xff236c85:0xff22343f));g.setGradientFill(gr);g.fillRoundedRectangle(rr,r.getHeight()*.48f);
        g.setColour(juce::Colour(on?0xff99deee:0xff71909e));g.drawRoundedRectangle(rr,r.getHeight()*.48f,.8f);
        text(g,s,r.reduced(4),12.f,juce::Colour(0xffe3edf1),juce::Justification::centred);
    }
    void metal(juce::Graphics& g,R r){
        g.setColour(juce::Colour(0xff303336));g.fillRect(r);
        if(brushed_.isValid()){juce::Graphics::ScopedSaveState clip(g);g.reduceClipRegion(r);g.setTiledImageFill(brushed_,r.getX(),r.getY(),1.f);g.fillRect(r);}
        juce::ColourGradient shade(juce::Colour(0xc735383b),0,float(r.getY()),juce::Colour(0xd9282b2e),0,float(r.getBottom()),false);
        g.setGradientFill(shade);g.fillRect(r);
        g.setColour(juce::Colour(0xff52616a));g.drawRect(r);g.setColour(juce::Colour(0xff7b898e));g.fillRect(r.getX()+1,r.getY()+1,std::max(0,r.getWidth()-2),1);
    }
    static void recess(juce::Graphics& g,R r){
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff080e12),0,float(r.getY()),juce::Colour(0xff162126),0,float(r.getBottom()),false));g.fillRect(r);
        g.setColour(juce::Colour(0xff40545e));g.drawRect(r);
    }
    static void tile(juce::Graphics& g,R r,const juce::String& label,const juce::String& value,juce::Colour c){
        recess(g,r);text(g,label,r.reduced(4,0),10.f,c);text(g,value,r.reduced(4,0),11.f,juce::Colour(0xffdeeaf0),juce::Justification::centredRight);
    }
    const Draft* design()const noexcept {const auto& d=engine_.dlmsDesign();return d?&*d:nullptr;}
    const Stage::Route* route(const std::string& id)const {for(const auto& r:engine_.dlmsRoutes())if(r.outputId==id)return &r;return nullptr;}
    R plot()const {const auto r=rect(geo_.graph);return r.withTrimmedLeft(51).withTrimmedRight(18).withTrimmedTop(r.getHeight()<180?34:46).withTrimmedBottom(r.getHeight()<180?23:37);}
    R strip(int i)const{return {geo_.bank.x+(i-geo_.firstOutput)*geo_.stripPitch,geo_.bank.y,geo_.stripWidth,geo_.bank.h};}
    R rackRow(int i,int n)const {auto s=strip(i);return {s.getX()+4,s.getY()+42+n*18,s.getWidth()-8,18};}
    int meterY()const{return 158;}
    R keyRow(R s,int n)const {const int w=(s.getWidth()-12)/3;return {s.getX()+4+n*(w+2),s.getY()+116,w,19};}
    R faderDisplay(R s)const {return {s.getX()+5,s.getY()+137,s.getWidth()-10,19};}
    R meterBox(R s)const {return {s.getX()+5,s.getY()+meterY(),s.getWidth()-10,rows_*14};}
    R titleKey(int n)const {const int w=std::clamp((getWidth()-110)/3,52,130);return {getWidth()-12-(3-n)*(w+4)+4,geo_.graph.y-34,w,27};}
    R filterKey()const{return titleKey(0);}
    R inspectorRect()const{return geo_.inspectorOverlay?R(std::max(8,getWidth()-365),geo_.graph.y,std::min(347,getWidth()-16),std::min(getHeight()-geo_.graph.y-footer,std::max(260,geo_.graph.h))):rect(geo_.inspector);}
    R fader(int i)const {auto s=strip(i);return {s.getRight()-39,s.getY()+meterY(),25,rows_*14};}
    R muteKey(int i)const {return keyRow(strip(i),0);}
    void hardwareKey(juce::Graphics& g,R dst,int kind,bool on,bool enabled){
        const auto& img=kind==2?pflSprites_:keySprites_;
        if(!img.isValid()){key(g,dst,kind==0?"MUTE":kind==1?"SOLO":"PFL",on);return;}
        juce::Graphics::ScopedSaveState save(g);g.setOpacity(enabled?1.f:.38f);
        g.drawImage(img,dst.getX(),dst.getY(),dst.getWidth(),dst.getHeight(),on?57:0,kind==2?0:(kind+1)*30,57,30);
    }
    R portKey(int i)const {auto s=strip(i);return {s.getX()+4,s.getBottom()-35,s.getWidth()-8,20};}
    void rackItem(juce::Graphics& g,R row,const juce::String& label,const juce::String& value,bool active){
        recess(g,row);g.setColour(juce::Colour(active?0xff76cbb1:0xff596b73));g.fillEllipse(float(row.getX()+4),float(row.getCentreY()-3),6.f,6.f);
        text(g,label,row.withTrimmedLeft(13).withWidth(43),10.5f,juce::Colour(0xffc4dfd0));
        text(g,value,row.withTrimmedLeft(55).withTrimmedRight(3),10.f,juce::Colour(0xff9cbac7),juce::Justification::centredRight);
    }
    R focusKey()const{return titleKey(2);}
    R linkKey()const{return titleKey(1);}
    R boundaryRow(int i,int count)const{
        auto in=inspectorRect();
        const int h=std::max(32,std::min(89,(in.getHeight()-40)/std::max(1,count)));
        return {in.getX()+12,in.getY()+33+i*h,in.getWidth()-24,h-3};
    }
    int menuRows()const{return std::max(1,std::min(12,(getHeight()-90)/28));}
    R menuRect()const{
        const int width=std::min(374,getWidth()-16),height=60+28*std::min(menuRows(),int(menuPorts_.size())+1);
        int x=getWidth()-386,y=getHeight()-footer-height;
        if(const auto* d=design())for(int i=first_;i<std::min(int(d->outputs.size()),first_+geo_.visibleOutputs);++i)
            if(d->outputs[static_cast<std::size_t>(i)].outputId==menuId_){const auto anchor=portKey(i);x=anchor.getX();y=anchor.getY()-height;break;}
        return {std::clamp(x,8,std::max(8,getWidth()-width-8)),std::clamp(y,8,std::max(8,getHeight()-height-8)),width,height};
    }
    R chainKey(int n)const{
        const int count=getWidth()<600?4:8;const int x=getWidth()>=1400?122:14;
        const int w=std::min(126,(getWidth()-x-16-(count-1)*6)/count);
        return {x+(n%count)*(w+6),6+(n/count)*30,w,26};
    }
    std::string selectedId()const {
        if(const auto* d=design()){
            for(const auto& p:d->outputs)if(p.outputId==selectedOutput_)return p.outputId;
            if(!d->outputs.empty())return d->outputs[static_cast<std::size_t>(std::clamp(first_,0,int(d->outputs.size())-1))].outputId;
        }return {};
    }
    void openSelectedDsp(){auto id=selectedId();if(!id.empty()){dspId_=std::move(id);compEditor_=false;notice_.clear();repaint();}}
    void openSelectedPort(){auto id=selectedId();if(!id.empty())openPorts(id);}
    R dspRect()const {return R(0,0,std::min(570,getWidth()-16),424).withCentre(getLocalBounds().getCentre());}
    R dspControl(int x,int y,int w,int h)const{auto m=dspRect();return {m.getX()+x*m.getWidth()/570,m.getY()+y,std::max(1,w*m.getWidth()/570),h};}
    R dspCell(int col,int row)const {
        constexpr int xs[]{12,68,190,292,394,498};
        constexpr int ws[]{48,114,94,94,96,60};
        return dspControl(xs[col],124+row*30,ws[col],26);
    }
    R compCell(int n)const {return dspControl(16+(n%2)*270,94+(n/2)*53,252,34);}
    R dspTop(int i)const {return dspControl(12+i*111,54,105,30);}
    const OutputPatch* dspOutput()const {
        const auto* d=design();if(!d)return nullptr;
        for(const auto& p:d->outputs)if(p.outputId==dspId_)return &p;
        return nullptr;
    }
    void cancelEntry(){entryActive_=false;numeric_.setVisible(false);}
    void closeDsp(){cancelEntry();dspId_.clear();compEditor_=false;repaint();}
    void beginEntry(Field field,int band,double value,R r){
        cancelEntry();field_=field;fieldBand_=band;entryRev_=engine_.dlmsDesignRevision();
        entryActive_=true;numeric_.setBounds(r);numeric_.setText(juce::String(value,field==Field::q?3:2),false);
        numeric_.setVisible(true);numeric_.toFront(false);numeric_.grabKeyboardFocus();numeric_.selectAll();
    }
    bool editDsp(const Editor::Edit& e,std::uint64_t rev){
        const auto* d=design();if(!d||!dspOutput()||rev!=engine_.dlmsDesignRevision()){
            notice_="Output changed / reopen inspector";repaint();return false;
        }
        auto next=*d;std::vector<std::string> ids;
        const auto section=dspOutput()->section;
        for(const auto& p:next.outputs)if(p.outputId==dspId_||(linked_&&p.section==section))ids.push_back(p.outputId);
        if(!Editor::editOutputs(next,ids,e)){notice_="Invalid DSP value";repaint();return false;}
        return commit(std::move(next),rev);
    }
    void finishEntry(){
        if(!entryActive_)return;
        const auto input=numeric_.getText().trim().toStdString();double value=0.;
        const auto result=std::from_chars(input.data(),input.data()+input.size(),value);
        if(result.ec!=std::errc{}||result.ptr!=input.data()+input.size()||!std::isfinite(value)){
            notice_="Enter a valid number";repaint();return;
        }
        if(entryRev_!=engine_.dlmsDesignRevision()){cancelEntry();notice_="Design changed / enter again";repaint();return;}
        bool ok=false;
        if(field_==Field::boundary){
            if(const auto* d=design()){
                auto next=*d;
                if(value<maximumHz(rate(next))&&Editor::setBoundary(next,static_cast<std::size_t>(fieldBand_),value))ok=commit(std::move(next),entryRev_);
            }
        }else if(const auto* p=dspOutput()){
            Editor::Edit e;
            switch(field_){
                case Field::gain:e.gainDb=value;break;
                case Field::delay:e.delayMs=value;break;
                case Field::ceiling:e.ceilingDbfs=value;break;
                case Field::frequency:case Field::q:case Field::peqGain:{
                    auto eq=p->peq;
                    if(fieldBand_<0||fieldBand_>=int(eq.size()))return;
                    auto& b=eq[static_cast<std::size_t>(fieldBand_)];
                    if(field_==Field::frequency)b.frequencyHz=value;
                    else if(field_==Field::q)b.q=value;else b.gainDb=value;
                    e.peq=std::move(eq);break;
                }
                case Field::compThreshold:case Field::compRatio:case Field::compAttack:case Field::compRelease:case Field::compKnee:case Field::compMakeup:case Field::compMix:{
                    auto c=p->compressor;const auto n=static_cast<float>(value);
                    switch(field_){
                        case Field::compThreshold:c.settings.thresholdDb=n;break;case Field::compRatio:c.settings.ratio=n;break;
                        case Field::compAttack:c.settings.attackMs=n;break;case Field::compRelease:c.settings.releaseMs=n;break;
                        case Field::compKnee:c.settings.kneeDb=n;break;case Field::compMakeup:c.settings.makeupDb=n;break;
                        case Field::compMix:c.settings.mix=n;break;default:break;
                    }e.compressor=c;break;
                }
                case Field::boundary:break;
            }
            ok=editDsp(e,entryRev_);
        }
        if(ok){cancelEntry();grabKeyboardFocus();}else{notice_="Value outside valid range";repaint();}
    }
    void paintDsp(juce::Graphics& g,const OutputPatch& p){
        auto m=dspRect();g.setColour(juce::Colours::black.withAlpha(.52f));g.fillAll();
        face(g,m,juce::Colour(0xff37464e));
        text(g,"OUTPUT DSP / "+juce::String(p.outputId)+(linked_?" / LINKED L/R":" / INDEPENDENT"),m.withHeight(40).reduced(12,0),14.f);
        key(g,{m.getRight()-40,m.getY()+6,28,26},"X");
        if(compEditor_){
            const auto& c=p.compressor.settings;
            key(g,dspTop(0),p.compressor.enabled?"COMP ON":"COMP OFF",p.compressor.enabled);
            constexpr const char* names[]{"Threshold dB","Ratio","Attack ms","Release ms","Knee dB","Makeup dB","Mix 0-1"};
            const float values[]{c.thresholdDb,c.ratio,c.attackMs,c.releaseMs,c.kneeDb,c.makeupDb,c.mix};
            for(int i=0;i<7;++i){auto row=compCell(i);text(g,names[i],row.withHeight(14),11.f);key(g,row.withTrimmedTop(15),juce::String(values[i],2));}
            text(g,notice_.isNotEmpty()?notice_:"ArSonMix native compressor / click value to edit",m.withTrimmedTop(360).reduced(12,0));return;
        }
        key(g,dspTop(0),juce::String(p.gainDb,1)+" dB");
        key(g,dspTop(1),juce::String(p.delayMs,2)+" ms");
        key(g,dspTop(2),p.polarityInverted?"POL INV":"POL +",p.polarityInverted);
        key(g,dspTop(3),p.limiterEnabled?"LIMIT ON":"LIMIT OFF",p.limiterEnabled);
        key(g,dspTop(4),juce::String(p.ceilingDbfs,1)+" dBFS");
        text(g,"GAIN             DELAY           POLARITY       DIGITAL LIMITER / CEILING",{m.getX()+12,m.getY()+36,m.getWidth()-24,18},11.f);
        constexpr const char* headers[]{"BAND","FREQ Hz","Q","GAIN dB","ENABLE","DELETE"};
        for(int c=0;c<6;++c)text(g,headers[c],dspCell(c,0).translated(0,-28),11.f,juce::Colour(0xffbac9d0),juce::Justification::centred);
        for(int i=0;i<8;++i){
            auto row=dspCell(0,i);
            text(g,juce::String(i+1),row,12.f,juce::Colour(0xffc2d2d8),juce::Justification::centred);
            if(i>=int(p.peq.size())){if(i==int(p.peq.size()))key(g,dspCell(1,i),"+ Add PEQ");continue;}
            const auto& b=p.peq[static_cast<std::size_t>(i)];
            key(g,dspCell(1,i),juce::String(b.frequencyHz,1));key(g,dspCell(2,i),juce::String(b.q,2));
            key(g,dspCell(3,i),juce::String(b.gainDb,1));key(g,dspCell(4,i),b.enabled?"ON":"OFF",b.enabled);
            key(g,dspCell(5,i),"X");
        }
        text(g,notice_.isNotEmpty()?notice_:"Click value / Enter applies / Esc cancels / Digital limiter is not driver protection",
            {m.getX()+12,m.getBottom()-48,m.getWidth()-24,34},11.f);
    }
    void dspClick(juce::Point<int> at){
        const auto* p=dspOutput();if(!p){closeDsp();return;}
        auto m=dspRect();if(!m.contains(at)||R(m.getRight()-40,m.getY()+6,28,26).contains(at)){closeDsp();return;}
        cancelEntry();Editor::Edit e;const auto rev=engine_.dlmsDesignRevision();
        if(compEditor_){
            if(dspTop(0).contains(at)){auto c=p->compressor;c.enabled=!c.enabled;e.compressor=c;editDsp(e,rev);return;}
            const auto& c=p->compressor.settings;
            const float values[]{c.thresholdDb,c.ratio,c.attackMs,c.releaseMs,c.kneeDb,c.makeupDb,c.mix};
            constexpr Field fields[]{Field::compThreshold,Field::compRatio,Field::compAttack,Field::compRelease,Field::compKnee,Field::compMakeup,Field::compMix};
            for(int i=0;i<7;++i)if(compCell(i).contains(at)){beginEntry(fields[i],0,values[i],compCell(i).withTrimmedTop(15));return;}
            return;
        }
        if(dspTop(0).contains(at)){beginEntry(Field::gain,0,p->gainDb,dspTop(0));return;}
        if(dspTop(1).contains(at)){beginEntry(Field::delay,0,p->delayMs,dspTop(1));return;}
        if(dspTop(2).contains(at)){e.polarityInverted=!p->polarityInverted;editDsp(e,rev);return;}
        if(dspTop(3).contains(at)){e.limiterEnabled=!p->limiterEnabled;editDsp(e,rev);return;}
        if(dspTop(4).contains(at)){beginEntry(Field::ceiling,0,p->ceilingDbfs,dspTop(4));return;}
        for(int i=0;i<8;++i){
            auto eq=p->peq;
            if(i>=int(eq.size())){
                if(i==int(eq.size())&&dspCell(1,i).contains(at)){eq.push_back(ParametricBand{});e.peq=std::move(eq);editDsp(e,rev);}
                return;
            }
            auto& b=eq[static_cast<std::size_t>(i)];
            if(dspCell(1,i).contains(at)){beginEntry(Field::frequency,i,b.frequencyHz,dspCell(1,i));return;}
            if(dspCell(2,i).contains(at)){beginEntry(Field::q,i,b.q,dspCell(2,i));return;}
            if(dspCell(3,i).contains(at)){beginEntry(Field::peqGain,i,b.gainDb,dspCell(3,i));return;}
            if(dspCell(4,i).contains(at)){b.enabled=!b.enabled;e.peq=std::move(eq);editDsp(e,rev);return;}
            if(dspCell(5,i).contains(at)){eq.erase(eq.begin()+i);e.peq=std::move(eq);editDsp(e,rev);return;}
        }
    }
    double rate(const Draft& d)const{return read_.sampleRate>0.?read_.sampleRate:d.designRateHz;}
    float xHz(double hz)const{return float(plot().getX()+fractionAt(hz,graphRate_)*plot().getWidth());}
    float yDb(double db)const{return float(plot().getY()+(3.-std::clamp(db,-60.,3.))*plot().getHeight()/63.);}
    bool fresh()const{return lastFrameMs_>=0.&&juce::Time::getMillisecondCounterHiRes()-lastFrameMs_<=250.;}
    void rebuild(){
        const auto* d=design();geo_=embeddedLayout(getWidth(),getHeight(),d?int(d->outputs.size()):0,first_,focus_,offset_);
        first_=geo_.firstOutput;designRev_=engine_.dlmsDesignRevision();
        if(geo_.fits&&!focus_){const int n=meterRows(geo_.bank.h);if(n!=rows_){rows_=n;led_.prepare(rows_,true);lanes_={};mainLanes_={};}}
        if(!geo_.fits||!d){cachedWays_=0;for(auto& p:curves_)p.clear();for(auto& p:fills_)p.clear();return;}
        const auto nextRate=rate(*d);const auto b=plot();
        if(cachedWays_==d->ways&&cachedSplits_==d->crossoverHz&&cachedPlot_==b&&graphRate_==nextRate)return;
        cachedWays_=d->ways;cachedSplits_=d->crossoverHz;cachedPlot_=b;
        for(auto& p:curves_)p.clear();for(auto& p:fills_)p.clear();
        graphRate_=nextRate;auto copy=*d;copy.designRateHz=graphRate_;
        const int samples=std::clamp(b.getWidth()/2,128,768);
        for(int i=0;i<copy.ways&&i<16;++i){
            auto& path=curves_[static_cast<std::size_t>(i)];
            for(int j=0;j<=samples;++j){
                const double f=hzAt(double(j)/samples,graphRate_);
                const float x=float(b.getX())+float(b.getWidth())*float(j)/float(samples);
                const float y=yDb(20.*std::log10(std::max(1.e-8,std::abs(crossoverResponse(copy,i,f)))));
                if(!j)path.startNewSubPath(x,y);else path.lineTo(x,y);
            }
            auto& fill=fills_[static_cast<std::size_t>(i)];fill=path;fill.lineTo(float(b.getRight()),float(b.getBottom()));fill.lineTo(float(b.getX()),float(b.getBottom()));fill.closeSubPath();
        }
    }
    void refresh(){
        const auto next=engine_.dlmsReadback();const auto now=juce::Time::getMillisecondCounterHiRes();
        const bool advanced=next.frames>0&&(next.frames!=read_.frames||next.appliedRevision!=read_.appliedRevision||next.epoch!=read_.epoch);
        if(next.epoch!=read_.epoch||next.appliedRevision!=read_.appliedRevision)lastFrameMs_=-1.;
        if(advanced)lastFrameMs_=now;read_=next;
        const auto main=engine_.dlmsMainMeter();
        if(!main.valid||main.epoch!=mainEpoch_){mainLanes_={};mainEpoch_=main.epoch;mainFrame_=0;}
        const bool mainNew=main.valid&&main.frame!=mainFrame_;mainFrame_=main.frame;
        mainLanes_[0].observe(mainNew,20.f*std::log10(std::max(1.e-6f,main.left)),now,rows_);
        mainLanes_[1].observe(mainNew,20.f*std::log10(std::max(1.e-6f,main.right)),now,rows_);
        if(designRev_!=engine_.dlmsDesignRevision()||(design()&&rate(*design())!=graphRate_))rebuild();
        if(!dspId_.empty()&&!dspOutput())closeDsp();
        if(auto* d=design())for(std::size_t i=0;i<std::min(d->outputs.size(),lanes_.size());++i){
            auto* r=route(d->outputs[i].outputId);
            const bool live=r&&!r->mute&&r->ordinal>=0&&r->ordinal<Stage::maxPins&&fresh()&&read_.status[static_cast<std::size_t>(r->ordinal)]==Stage::Status::live;
            const float v=live?read_.peak[static_cast<std::size_t>(r->ordinal)]:0.f;
            lanes_[i].observe(advanced&&live,20.f*std::log10(std::max(1.e-6f,v)),now,rows_);
        }
        repaint();
    }
    void timerCallback()override {if(isVisible())refresh();}
    bool commit(Draft d,std::uint64_t rev){
        if(!engine_.replaceDlmsDesign(rev,std::move(d))){notice_="Design changed or not accepted";repaint();return false;}
        notice_.clear();rebuild();gestureRev_=engine_.dlmsDesignRevision();repaint();return true;
    }
    void moveBoundary(double hz){
        const auto* d=design();if(!d||split_<0||split_>=int(d->crossoverHz.size())||gestureRev_!=engine_.dlmsDesignRevision())return;
        auto next=*d;const auto i=static_cast<std::size_t>(split_);
        const double lo=(i?next.crossoverHz[i-1]:20.)*1.01;
        const double hi=i+1<next.crossoverHz.size()?next.crossoverHz[i+1]/1.01:std::min(maximumHz(rate(next)),maximumHz(next.designRateHz));
        if(hi-lo<=.002)return;
        if(Editor::setBoundary(next,i,std::clamp(hz,lo+.001,hi-.001)))commit(std::move(next),gestureRev_);
    }
    void moveGain(double db){
        const auto* d=design();if(!d||trim_<0||trim_>=int(d->outputs.size())||gestureRev_!=engine_.dlmsDesignRevision())return;
        auto next=*d;const auto& p=next.outputs[static_cast<std::size_t>(trim_)];if(p.outputId!=trimId_)return;
        std::vector<std::string> ids;for(const auto& o:next.outputs)if(o.outputId==p.outputId||(linked_&&o.section==p.section))ids.push_back(o.outputId);
        Editor::Edit e;e.gainDb=std::clamp(std::round(db*10.)/10.,-60.,6.);
        if(Editor::editOutputs(next,ids,e))commit(std::move(next),gestureRev_);
    }
    void openPorts(const std::string& id){
        menuId_=id;menuRev_=engine_.dlmsDesignRevision();menuEpoch_=engine_.dryRoutingLabEpoch();
        menuPorts_=engine_.dlmsPorts();
        for(auto& p:menuPorts_)for(const auto& r:engine_.dlmsRoutes())
            if(r.ordinal==p.ordinal&&r.outputId!=id)p.occupied=true;
        menuScroll_=0;repaint();
    }
    void choosePort(int i){
        if(i<0||i>int(menuPorts_.size()))return;
        bool ok=false;if(!i)ok=engine_.setDlmsRoute(menuRev_,menuEpoch_,menuId_,-1,{});
        else {const auto& p=menuPorts_[static_cast<std::size_t>(i-1)];if(!p.occupied)ok=engine_.setDlmsRoute(menuRev_,menuEpoch_,menuId_,p.physical,p.name);}
        notice_=ok?juce::String{}:juce::String("Output unavailable / choose another port");menuId_.clear();refresh();
    }
public:
    explicit NativeDlmsWorkspace(LiveAudioEngine& engine):engine_(engine),knob_(asset("mixer-gain-knob-brushed-steel.png")),cap_(asset("FADER-ARI-SILVER.png")),brushed_(asset("dlms-v71-brushed.png")),keySprites_(asset("dlms-v71-keys.png")),pflSprites_(asset("dlms-v71-pfl.png")){
        setOpaque(true);setWantsKeyboardFocus(true);
        addChildComponent(numeric_);numeric_.setMultiLine(false);numeric_.setInputRestrictions(24,"0123456789.-+eE");
        numeric_.setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff0b171d));
        numeric_.setColour(juce::TextEditor::textColourId,juce::Colour(0xffd5edf2));
        numeric_.onReturnKey=[this]{finishEntry();};numeric_.onEscapeKey=[this]{cancelEntry();grabKeyboardFocus();repaint();};
        if(brushed_.isValid())brushed_=brushed_.rescaled(100,100,juce::Graphics::highResamplingQuality);
        led_.prepare(10,true);
    }
    std::function<void()> onExit;
    void present(){
        if(!design())commit(Editor::newStereoFourWay(),engine_.dlmsDesignRevision());
        setVisible(true);toFront(false);grabKeyboardFocus();refresh();startTimerHz(24);
    }
    void dismiss(){stopTimer();menuId_.clear();filterOverlay_=false;closeDsp();split_=trim_=-1;divider_=false;setVisible(false);}
    void resized()override {cancelEntry();split_=trim_=-1;knobDrag_=divider_=false;rebuild();menuScroll_=std::clamp(menuScroll_,0,std::max(0,int(menuPorts_.size())+1-menuRows()));}
#if defined(ARMIX_DLMS_FIELD_SMOKE)
    // Same compiled native component, isolated from device/session startup.
    // Evidence is native BODY raster + logical edit, not HWND or physical FAT.
    static int fieldQualification(const juce::File& output,const juce::String& source){
        if(output.createDirectory().failed())return 1;
        LiveAudioEngine engine;
        NativeDlmsWorkspace view(engine);
        if(!view.brushed_.isValid()||!view.keySprites_.isValid()||!view.pflSprites_.isValid()||!view.knob_.isValid()||!view.cap_.isValid())return 2;
        if(!engine.replaceDlmsDesign(engine.dlmsDesignRevision(),Editor::newStereoFourWay()))return 3;
        const auto save=[&](const char* name,int w,int h,bool focus,bool filter){
            view.focus_=focus;view.filterOverlay_=filter;view.setSize(w,h);view.rebuild();
            if(!view.geo_.fits||view.plot().getWidth()<=0||view.plot().getHeight()<=0||(!focus&&(view.geo_.visibleOutputs<=0||(w>=1024&&view.geo_.visibleOutputs!=8))))return false;
            auto raster=view.createComponentSnapshot(view.getLocalBounds(),true,1.f);
            if(!raster.isValid()||raster.getWidth()!=w||raster.getHeight()!=h)return false;
            juce::PNGImageFormat png;auto stream=output.getChildFile(juce::String(name)+".png").createOutputStream();
            if(!stream||!png.writeImageToStream(raster,*stream))return false;
            stream->flush();
            juce::JPEGImageFormat jpeg;jpeg.setQuality(.8f);
            auto jpg=output.getChildFile(juce::String(name)+".jpg").createOutputStream();
            const int width=std::min(w,1280),height=std::max(1,h*width/w);
            return jpg&&jpeg.writeImageToStream(raster.rescaled(width,height,juce::Graphics::highResamplingQuality),*jpg);
        };
        if(!save("desktop",1920,944,false,false)||!save("compact",1024,692,false,false)||
           !save("workarea",1366,652,false,false)||!save("browser-dock-716",716,936,false,false)||!save("browser-dock-544",544,652,false,false)||!save("browser-dock-288",288,576,false,false)||!save("filter",1024,692,false,true)||
           !save("focus",1366,652,true,false))return 4;
        view.focus_=false;view.filterOverlay_=false;view.setSize(1024,692);view.rebuild();
        view.handlePress(view.rackRow(0,0).getCentre());
        if(view.dspId_!="OUT-1"||view.compEditor_)return 9;
        view.closeDsp();view.handlePress(view.rackRow(0,1).getCentre());
        if(view.dspId_!="OUT-1"||!view.compEditor_)return 10;
        view.handlePress(view.dspTop(0).getCentre());
        if(!view.dspOutput()||!view.dspOutput()->compressor.enabled)return 11;
        view.handlePress(view.dspTop(0).getCentre());
        if(view.dspOutput()->compressor.enabled)return 12;
        view.closeDsp();view.handlePress(view.rackRow(0,0).getCentre());
        Editor::Edit edit;edit.delayMs=2.5;edit.gainDb=-3.;
        if(!view.editDsp(edit,engine.dlmsDesignRevision())||!view.dspOutput()||view.dspOutput()->delayMs!=2.5||view.dspOutput()->gainDb!=-3.)return 5;
        if(!save("dsp",1024,692,false,false))return 6;
        if(!engine.dlmsRoutes().empty())return 7;
        return output.getChildFile("report.txt").replaceWithText("DLMS_NATIVE_BODY_SMOKE_PASS "+source+" / offline design and render only")?0:8;
    }
#endif
    void paint(juce::Graphics& g)override {
        g.fillAll(juce::Colour(0xff171f24));
        const auto* d=design();if(!geo_.fits){text(g,"Enlarge mixer for DLMS",{14,20,getWidth()-28,44},14.f);return;}
        metal(g,{8,4,getWidth()-16,std::min(getWidth()<600?68:40,geo_.graph.y-40)});
        if(!d)key(g,{12,6,136,26},"Create DLMS");
        else{
            if(getWidth()>=1400)text(g,"MAIN L/R",{18,9,98,26},12.f,juce::Colour(0xff95e4f8));
            constexpr const char* modules[]{"ROUTING","INPUT PEQ","CROSSOVER","OUTPUT PEQ","DELAY / POL","COMP","LIMITER","OUTPUT MAP"};
            constexpr const char* compactModules[]{"ROUTE","IN PEQ","XOVER","OUT PEQ","DELAY/POL","COMP","LIMIT","OUT MAP"};
            for(int n=0;n<8;++n){juce::Graphics::ScopedSaveState state(g);if(n==1)g.setOpacity(.42f);key(g,chainKey(n),getWidth()<800?compactModules[n]:modules[n],n==2);}
            if(getWidth()>=1700)text(g,"Stereo "+juce::String(d->ways)+"-way / "+juce::String(int(d->outputs.size()))+" outputs",{getWidth()-260,9,242,26},12.f,juce::Colour(0xff95e4f8),juce::Justification::centredRight);
        }
        const int titleY=geo_.graph.y-36;
        metal(g,{8,titleY,getWidth()-16,geo_.graph.h+42});
        face(g,{9,titleY+1,getWidth()-18,32},juce::Colour(0xff344a55));
        if(geo_.inspectorOverlay)key(g,filterKey(),getWidth()<640?"Filters":"Filter controls",filterOverlay_);
        key(g,linkKey(),linked_?"Link L/R":"Independent",linked_);key(g,focusKey(),focus_?"Outputs":getWidth()<640?"Focus":"Focus tuning");
        text(g,getWidth()<640?juce::String("LR4 / ")+juce::String(d?d->ways:4)+"-WAY":"CROSSOVER / "+juce::String(d?d->ways:4)+"-WAY SYSTEM RESPONSE",{18,geo_.graph.y-34,std::max(1,std::min(350,filterKey().getX()-24)),27},13.f);
        if(getWidth()>=1500)text(g,"Electrical magnitude / LR4 / 24 dB/oct",{384,geo_.graph.y-34,370,27},12.f,juce::Colour(0xffa0b5bf));
        if(!d){text(g,notice_,rect(geo_.graph));return;}
        const auto box=rect(geo_.graph),b=plot();recess(g,box);
        for(int db:{0,-6,-12,-24,-36,-48,-60}){g.setColour(juce::Colour(db==0?0xff657984:0xff2c424c));g.drawHorizontalLine(juce::roundToInt(yDb(db)),float(b.getX()),float(b.getRight()));text(g,juce::String(db),{box.getX()+3,juce::roundToInt(yDb(db))-8,43,16},11.f);}
        for(int f:{20,50,100,200,500,1000,2000,5000,10000,20000})if(f<=maximumHz(graphRate_)){const int x=juce::roundToInt(xHz(f));g.setColour(juce::Colour(0xff30444c));g.drawVerticalLine(x,float(b.getY()),float(b.getBottom()));text(g,f>=1000?juce::String(f/1000)+"k":juce::String(f),{x-19,b.getBottom()+4,38,18},11.f,juce::Colour(0xffa7bac2),juce::Justification::centred);}
        {juce::Graphics::ScopedSaveState clip(g);g.reduceClipRegion(b);for(int i=0;i<d->ways&&i<16;++i){g.setColour(colour(i).withAlpha(.25f));g.fillPath(fills_[static_cast<std::size_t>(i)]);}for(int i=0;i<d->ways&&i<16;++i){g.setColour(colour(i));g.strokePath(curves_[static_cast<std::size_t>(i)],juce::PathStrokeType(2.2f));}}
        for(std::size_t i=0;i<d->crossoverHz.size();++i){const int x=juce::roundToInt(xHz(d->crossoverHz[i]));g.setColour(juce::Colour(0xffadbec4));g.drawVerticalLine(x,float(b.getY()),float(b.getBottom()));g.setColour(int(i)==selectedSplit_?juce::Colour(0xffe8f7fa):juce::Colour(0xffadbec4));g.fillEllipse(float(x)-5.5f,yDb(-6.02)-5.5f,11.f,11.f);g.setColour(juce::Colour(0xff344a55));g.fillEllipse(float(x)-4.f,yDb(-6.02)-4.f,8.f,8.f);text(g,juce::String(d->crossoverHz[i],0)+" Hz",{x-45,box.getY()+25,90,18},12.f,juce::Colour(0xffe4edef),juce::Justification::centred);}
        for(int i=0;i<d->ways;++i){const double lo=i?d->crossoverHz[static_cast<std::size_t>(i-1)]:20.,hi=i+1<d->ways?d->crossoverHz[static_cast<std::size_t>(i)]:maximumHz(graphRate_);text(g,band(i,d->ways),{juce::roundToInt(xHz(std::sqrt(lo*hi)))-44,box.getY()+3,88,22},13.f,colour(i),juce::Justification::centred);}
        if(!focus_){
            const auto bank=rect(geo_.bank),main=rect(geo_.main);
            metal(g,main);face(g,main.withHeight(20),juce::Colour(0xff298e7a));
            text(g,"MAIN L/R",main.withHeight(20),12.f,juce::Colour(0xffdeeaf0),juce::Justification::centred);
            recess(g,main.withTrimmedTop(22).withHeight(18).reduced(4,0));
            text(g,"Post-master",main.withTrimmedTop(22).withHeight(18),11.f,juce::Colour(0xff95e4f8),juce::Justification::centred);
            text(g,"SOURCE TAP",main.withTrimmedTop(44).withHeight(18),11.f,juce::Colour(0xff9cbac7),juce::Justification::centred);
            text(g,"Read-only",main.withTrimmedTop(64).withHeight(18),11.f,juce::Colour(0xff9cbac7),juce::Justification::centred);
            auto md=faderDisplay(main);recess(g,md);text(g,"MAIN LEVEL",md,11.f,juce::Colour(0xff95e4f8),juce::Justification::centred);
            auto mb=meterBox(main);recess(g,mb);
            led_.paint(g,float(mb.getCentreX()-15),float(mb.getY()),mainLanes_[0]);
            led_.paint(g,float(mb.getCentreX()+5),float(mb.getY()),mainLanes_[1]);
            text(g,"L      R",{mb.getX(),mb.getBottom()+1,mb.getWidth(),14},10.f,juce::Colour(0xffa0b5bf),juce::Justification::centred);
            metal(g,{8,bank.getY()-35,getWidth()-16,31});
            text(g,"MAIN / "+juce::String(int(d->outputs.size()))+(getWidth()<480?" OUT":" OUTPUTS"),{18,bank.getY()-35,getWidth()<480?80:175,31},12.f);
            const int bx=getWidth()<480?100:std::max(195,bank.getX());
            if(geo_.visibleOutputs<int(d->outputs.size())){key(g,{bx,bank.getY()-33,32,26},"<");key(g,{bx+36,bank.getY()-33,32,26},">");}
            text(g,"Outputs "+juce::String(first_+1)+"-"+juce::String(first_+geo_.visibleOutputs)+" / "+juce::String(int(d->outputs.size())),{bx+78,bank.getY()-33,std::max(1,std::min(220,getWidth()-bx-86)),26},getWidth()<480?10.f:12.f);
            g.setColour(juce::Colour(0xff63717a));g.fillRect(rect(geo_.splitter));
            juce::Graphics::ScopedSaveState clip(g);g.reduceClipRegion(bank);
            const auto selected=selectedId();
            for(int i=first_;i<std::min(int(d->outputs.size()),first_+geo_.visibleOutputs);++i){
                const auto& p=d->outputs[static_cast<std::size_t>(i)];const auto s=strip(i);const auto* r=route(p.outputId);
                metal(g,s);face(g,s.withHeight(20),colour(p.section));
                text(g,band(p.section,d->ways)+(p.sourceSide?" R":" L"),s.withHeight(20),12.f,juce::Colours::white,juce::Justification::centred);
                if(p.outputId==selected){g.setColour(colour(p.section));g.fillRect(s.getX()+2,s.getY()+20,s.getWidth()-4,2);}
                auto source=s.withTrimmedTop(22).withHeight(18).reduced(4,0);recess(g,source);
                text(g,p.sourceSide?"MAIN R":"MAIN L",source,10.5f,juce::Colour(0xffb6cad2),juce::Justification::centred);
                rackItem(g,rackRow(i,0),"PEQ",p.peq.empty()?"Flat":juce::String(int(p.peq.size()))+" b",!p.peq.empty());
                rackItem(g,rackRow(i,1),"COMP",p.compressor.enabled?"On":"Off",p.compressor.enabled);
                rackItem(g,rackRow(i,2),"DELAY",juce::String(p.delayMs,1)+"ms",p.delayMs>0.);
                rackItem(g,rackRow(i,3),"LIMIT",p.limiterEnabled?"On":"Off",p.limiterEnabled);
                hardwareKey(g,muteKey(i),0,!r||r->mute,true);hardwareKey(g,keyRow(s,1),1,false,false);hardwareKey(g,keyRow(s,2),2,false,false);
                auto display=faderDisplay(s);recess(g,display);text(g,juce::String(p.gainDb,1)+" dB",display,12.f,juce::Colour(0xff95e4f8),juce::Justification::centred);
                auto box=meterBox(s),f=fader(i);recess(g,box);g.setColour(juce::Colour(0xff30373b));g.fillRect(f);
                g.setColour(juce::Colour(0xff020609));g.fillRect(f.getCentreX()-3,f.getY()+12,6,f.getHeight()-24);
                const int cy=f.getY()+12+juce::roundToInt((6.-p.gainDb)*(f.getHeight()-24)/66.);
                if(cap_.isValid())g.drawImageWithin(cap_,f.getCentreX()-9,cy-12,18,24,juce::RectanglePlacement::stretchToFit);
                led_.paint(g,float(box.getX()+3),float(box.getY()),lanes_[static_cast<std::size_t>(i)]);
                for(int db:{0,-12,-24,-36,-48,-60}){const int y=box.getY()+int((-db)*(box.getHeight()-12)/60);text(g,juce::String(db),{box.getX()+13,y,std::max(18,f.getX()-box.getX()-15),12},9.f,juce::Colour(0xffa0b5bf),juce::Justification::centredRight);}
                auto port=portKey(i);recess(g,port);text(g,r?juce::String(r->identity):"Select output >",port.reduced(3,0),10.f);
                juce::String status="UNASSIGNED";
                if(r){status="PENDING";if(r->mute)status="MUTED";else if(read_.failed)status="FAILED";else if(read_.pending||read_.appliedRevision!=read_.revision)status="PENDING";else if(fresh()&&r->ordinal>=0&&r->ordinal<Stage::maxPins){switch(read_.status[static_cast<std::size_t>(r->ordinal)]){case Stage::Status::live:status="LIVE";break;case Stage::Status::occupied:status="PORT IN USE";break;case Stage::Status::missing:status="PORT MISSING";break;default:break;}}else status="NO PCM";}
                text(g,status,{s.getX()+4,s.getBottom()-15,s.getWidth()-8,13},10.f,colour(p.section));
            }
        }
        text(g,notice_.isNotEmpty()?notice_:(read_.pending?"Preparing speaker settings":read_.failed?"Speaker preparation failed":"Digital output / no hardware protection claim"),{10,getHeight()-26,getWidth()-20,24},11.f);
        if(!geo_.inspectorOverlay||filterOverlay_){auto in=inspectorRect();recess(g,in);text(g,"LINKED CROSSOVER POINTS",in.withHeight(30).reduced(12,0),13.f);
            const int rowH=std::max(32,std::min(89,(in.getHeight()-40)/std::max(1,int(d->crossoverHz.size()))));
            for(int i=0;i<int(d->crossoverHz.size());++i){R row=boundaryRow(i,int(d->crossoverHz.size()));if(row.getBottom()>in.getBottom())break;if(knob_.isValid()&&rowH>=60){const float cx=float(row.getX()+29),cy=float(row.getY()+29);juce::Path arc;arc.addCentredArc(cx,cy,25.f,25.f,0.f,-2.35f,2.35f,true);g.setColour(juce::Colour(0xffbac9d0));g.strokePath(arc,juce::PathStrokeType(3.f));juce::Path pos;pos.addCentredArc(cx,cy,25.f,25.f,0.f,-2.35f,float(-2.35+4.7*fractionAt(d->crossoverHz[static_cast<std::size_t>(i)],graphRate_)),true);g.setColour(juce::Colour(0xffefa64b));g.strokePath(pos,juce::PathStrokeType(3.f));g.drawImageWithin(knob_,row.getX()+9,row.getY()+9,40,40,juce::RectanglePlacement::centred);}text(g,band(i,d->ways)+" / "+band(i+1,d->ways),row.withTrimmedLeft(rowH>=60?70:0).withHeight(22),12.f,colour(i));auto value=row.withTrimmedLeft(rowH>=60?70:0).withTrimmedTop(22).withHeight(std::min(25,row.getHeight()-22));
                recess(g,value);text(g,juce::String(d->crossoverHz[static_cast<std::size_t>(i)],1)+" Hz",value,14.f,juce::Colour(0xff95e4f8),juce::Justification::centred);
                if(rowH>=79)text(g,"Linkwitz-Riley / 24 dB/oct",row.withTrimmedLeft(70).withTrimmedTop(48).withHeight(18),11.f);}}
        if(!menuId_.empty()){auto m=menuRect();metal(g,m);text(g,"OUTPUT / "+juce::String(menuId_),m.withHeight(30).reduced(10,0),13.f);for(int i=menuScroll_;i<std::min(int(menuPorts_.size())+1,menuScroll_+menuRows());++i){R row(m.getX()+7,m.getY()+32+(i-menuScroll_)*28,m.getWidth()-14,27);bool used=i&&menuPorts_[static_cast<std::size_t>(i-1)].occupied;juce::String label=i?menuPorts_[static_cast<std::size_t>(i-1)].name:"Unassign";if(used)label+=" / IN USE";text(g,label,row.reduced(6,0),12.f,used?juce::Colour(0xff77848b):juce::Colour(0xffd9e5e9));}text(g,"Scroll for more / Esc to close",{m.getX()+10,m.getBottom()-25,m.getWidth()-20,20},11.f);}
        if(const auto* p=dspOutput())paintDsp(g,*p);
    }
    void mouseDown(const juce::MouseEvent& e)override {grabKeyboardFocus();handlePress(e.getPosition());}
    void handlePress(juce::Point<int> at){
        if(!dspId_.empty()){dspClick(at);return;}
        if(entryActive_)cancelEntry();
        if(!menuId_.empty()){auto m=menuRect();if(m.contains(at)&&at.y>=m.getY()+32&&at.y<m.getBottom()-28){choosePort(menuScroll_+(at.y-m.getY()-32)/28);return;}menuId_.clear();repaint();return;}
        const auto* d=design();gestureRev_=engine_.dlmsDesignRevision();
        if(!d){if(R(12,6,136,26).contains(at))commit(Editor::newStereoFourWay(),gestureRev_);return;}
        if(!geo_.fits)return;
        for(int n=0;n<8;++n)if(chainKey(n).contains(at)){
            if(n==0||n==7)openSelectedPort();
            else if(n==3||n==4||n==5||n==6){openSelectedDsp();compEditor_=n==5;}
            else if(n==2){filterOverlay_=false;repaint();}
            return;
        }
        if(geo_.inspectorOverlay&&filterKey().contains(at)){filterOverlay_=!filterOverlay_;repaint();return;}
        if(focusKey().contains(at)){focus_=!focus_;rebuild();repaint();return;}if(linkKey().contains(at)){linked_=!linked_;repaint();return;}
        if(!focus_&&rect(geo_.splitter).expanded(0,4).contains(at)){divider_=true;startY_=at.y;startOffset_=offset_;return;}
        if(plot().contains(at)&&!(geo_.inspectorOverlay&&filterOverlay_&&inspectorRect().contains(at))){double nearest=18.;for(int i=0;i<int(d->crossoverHz.size());++i){const auto dist=std::abs(double(xHz(d->crossoverHz[static_cast<std::size_t>(i)]))-at.x);if(dist<nearest){split_=selectedSplit_=i;nearest=dist;}}return;}
        if(!geo_.inspectorOverlay||filterOverlay_)for(int i=0;i<int(d->crossoverHz.size());++i){auto row=boundaryRow(i,int(d->crossoverHz.size()));if(row.getBottom()<=inspectorRect().getBottom()&&row.contains(at)){split_=selectedSplit_=i;knobDrag_=true;knobStartHz_=d->crossoverHz[static_cast<std::size_t>(i)];startY_=at.y;return;}}
        if(geo_.inspectorOverlay&&filterOverlay_&&inspectorRect().contains(at))return;
        if(focus_)return;
        const int bx=getWidth()<480?100:std::max(195,geo_.bank.x);
        if(geo_.visibleOutputs<int(d->outputs.size())&&(R(bx,geo_.bank.y-33,32,26).contains(at)||R(bx+36,geo_.bank.y-33,32,26).contains(at))){first_=pageBank(geo_,at.x<bx+34?-1:1);rebuild();repaint();return;}
        for(int i=first_;i<std::min(int(d->outputs.size()),first_+geo_.visibleOutputs);++i)if(strip(i).contains(at)){const auto& p=d->outputs[static_cast<std::size_t>(i)];selectedOutput_=p.outputId;repaint();if(rackRow(i,0).contains(at)||rackRow(i,1).contains(at)||rackRow(i,2).contains(at)||rackRow(i,3).contains(at)){
            dspId_=p.outputId;compEditor_=rackRow(i,1).contains(at);notice_.clear();
            if(rackRow(i,2).contains(at))beginEntry(Field::delay,0,p.delayMs,dspTop(1));
            else if(rackRow(i,3).contains(at))beginEntry(Field::ceiling,0,p.ceilingDbfs,dspTop(4));
            repaint();}else if(portKey(i).contains(at))openPorts(p.outputId);else if(muteKey(i).contains(at)){if(auto* r=route(p.outputId)){if(!engine_.setDlmsRouteMute(gestureRev_,p.outputId,!r->mute))notice_="Route no longer current";refresh();}else openPorts(p.outputId);}else if(fader(i).expanded(8,0).contains(at)){trim_=i;trimId_=p.outputId;gainStart_=p.gainDb;startY_=at.y;}return;}
    }
    void mouseDoubleClick(const juce::MouseEvent& e)override {
        if(!dspId_.empty()||!menuId_.empty())return;
        const auto* d=design();if(!d||!geo_.fits)return;
        const auto at=e.getPosition();
        for(int i=0;i<int(d->crossoverHz.size());++i){
            const int x=juce::roundToInt(xHz(d->crossoverHz[static_cast<std::size_t>(i)]));
            R value(x-45,rect(geo_.graph).getY()+25,90,18);
            if(value.contains(at)||((!geo_.inspectorOverlay||filterOverlay_)&&boundaryRow(i,int(d->crossoverHz.size())).contains(at))){
                split_=-1;knobDrag_=false;selectedSplit_=i;beginEntry(Field::boundary,i,d->crossoverHz[static_cast<std::size_t>(i)],value);return;
            }
        }
    }
    void mouseDrag(const juce::MouseEvent& e)override {if(divider_){offset_=startOffset_+e.y-startY_;rebuild();repaint();return;}if(split_>=0){moveBoundary(knobDrag_?knobStartHz_*std::exp2(double(startY_-e.y)/96.):hzAt(double(e.x-plot().getX())/std::max(1,plot().getWidth()),graphRate_));return;}if(trim_>=0)moveGain(gainStart_+double(startY_-e.y)*66./std::max(1,fader(trim_).getHeight()-24));}
    void mouseUp(const juce::MouseEvent&)override {split_=trim_=-1;divider_=knobDrag_=false;trimId_.clear();}
    void mouseWheelMove(const juce::MouseEvent&,const juce::MouseWheelDetails& w)override {if(!dspId_.empty())return;if(!menuId_.empty()){menuScroll_=std::clamp(menuScroll_+(w.deltaY<0?3:-3),0,std::max(0,int(menuPorts_.size())+1-menuRows()));repaint();}else if(!focus_){const auto delta=std::abs(w.deltaX)>std::abs(w.deltaY)?w.deltaX:w.deltaY;if(delta!=0.f){first_=pageBank(geo_,delta<0?-1:1);rebuild();repaint();}}}
    bool keyPressed(const juce::KeyPress& k)override {
        if(!dspId_.empty()){if(k==juce::KeyPress::escapeKey){closeDsp();return true;}return false;}
        if(k==juce::KeyPress::escapeKey){if(!menuId_.empty()){menuId_.clear();repaint();}else if(filterOverlay_){filterOverlay_=false;repaint();}else if(onExit)onExit();return true;}
        if(!menuId_.empty())return false;
        const auto* d=design();if(!d||d->crossoverHz.empty())return false;
        if(k==juce::KeyPress::leftKey||k==juce::KeyPress::rightKey){
            selectedSplit_=std::clamp(selectedSplit_+(k==juce::KeyPress::leftKey?-1:1),0,int(d->crossoverHz.size())-1);repaint();return true;
        }
        if(k==juce::KeyPress::upKey||k==juce::KeyPress::downKey){
            split_=std::clamp(selectedSplit_,0,int(d->crossoverHz.size())-1);gestureRev_=engine_.dlmsDesignRevision();
            moveBoundary(d->crossoverHz[static_cast<std::size_t>(split_)]*std::exp2((k==juce::KeyPress::upKey?1.:-1.)*(k.getModifiers().isShiftDown()?1./120.:1./12.)));
            split_=-1;return true;
        }
        return false;
    }
};
} // namespace armix::lms::ui
