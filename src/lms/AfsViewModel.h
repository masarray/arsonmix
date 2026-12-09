// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeAfsPanel.h"
#include "../LiveAudioEngine.h"

namespace armix::lms::ui::afs {
// Message-thread adapter, shared by the embedded and owned floating views.
// The native session remains the sole authority for options and fixed slots;
// runtime snapshots are the sole source of active cuts and PCM telemetry.
class AfsViewModel final {
    using Runtime=armix::lms::afs::Runtime;
    using Model=armix::lms::afs::SavedSettings;
    using Edit=armix::lms::afs::Edit;
    using View=NativeAfsPanel;
    LiveAudioEngine& engine_;
    SpectrumSource source_=SpectrumSource::pre;
    bool visible_=false;
    std::uint64_t lastFrames_=0,lastScope_=0;
    double lastFrameTime_=-1.;
    juce::String notice_;
    static Runtime::Source nativeSource(SpectrumSource s) noexcept {
        return s==SpectrumSource::pre?Runtime::Source::pre:s==SpectrumSource::post?Runtime::Source::post:Runtime::Source::off;
    }
public:
    explicit AfsViewModel(LiveAudioEngine& engine):engine_(engine){}
    void setVisible(bool visible) noexcept {
        if(visible_==visible)return;
        visible_=visible;engine_.setDlmsAfsSpectrum(visible?nativeSource(source_):Runtime::Source::off);
    }
    void submit(const View::Intent& i){
        if(i.scopeGeneration!=engine_.dlmsAfsScope()){notice_="OUTPUT CHANGED / TRY AGAIN";return;}
        bool ok=false;
        if(i.kind==View::Intent::Kind::mode&&i.value>=0&&i.value<=4){
            ok=engine_.setDlmsAfsMode(static_cast<Runtime::Mode>(i.value));
            if(!ok){notice_="ASSIGN A DLMS OUTPUT FIRST";return;}
        }else if(i.kind==View::Intent::Kind::spectrum&&i.value>=0&&i.value<=2){
            source_=static_cast<SpectrumSource>(i.value);engine_.setDlmsAfsSpectrum(visible_?nativeSource(source_):Runtime::Source::off);ok=true;
        }else if(i.kind==View::Intent::Kind::action){
            const auto action=static_cast<View::Action>(i.value);
            const auto& d=engine_.dlmsDesign();if(!d)return;
            auto o=d->afsSettings.options;
            switch(action){
                case View::Action::profile:if(i.choice>=0&&i.choice<=2){o.profile=i.choice;ok=engine_.setDlmsAfsOptions(o);}break;
                case View::Action::sensitivity:if(i.choice>=0&&i.choice<=2){o.sensitivity=i.choice;ok=engine_.setDlmsAfsOptions(o);}break;
                case View::Action::range:if(i.choice>=0&&i.choice<=2){o.range=i.choice;ok=engine_.setDlmsAfsOptions(o);}break;
                case View::Action::lift:if(i.choice>=0&&i.choice<=4){o.lift=i.choice;ok=engine_.setDlmsAfsOptions(o);}break;
                case View::Action::ringout:ok=engine_.setDlmsAfsMode(Runtime::Mode::fixed);break; // never increases gain
                case View::Action::freeze:ok=engine_.editDlmsAfs(Edit::freeze,i.slot,i.slotGeneration);break;
                case View::Action::remove:ok=engine_.editDlmsAfs(Edit::remove,i.slot,i.slotGeneration);break;
                case View::Action::clearLive:ok=engine_.editDlmsAfs(Edit::clearLive,-1,0);break;
                case View::Action::settings:case View::Action::history:return;
            }
        }
        notice_=ok?juce::String{}:juce::String("NO CHANGE / CHECK OUTPUT OR SELECTED FILTER");
    }
    void refresh(View& view){
        View::Snapshot next;next.source=source_;next.scopeGeneration=engine_.dlmsAfsScope();
        const auto& draft=engine_.dlmsDesign();if(!draft){view.setReadback(std::move(next));return;}
        next.available=true;next.rate=draft->designRateHz;
        auto settings=draft->afsSettings.options;
        const auto a=engine_.dlmsAfsReadback();
        const auto routing=engine_.dlmsReadback();
        const double now=juce::Time::getMillisecondCounterHiRes()/1000.;
        if(lastScope_!=next.scopeGeneration){lastScope_=next.scopeGeneration;lastFrames_=0;lastFrameTime_=-1.;}
        if(routing.frames&&routing.frames!=lastFrames_){lastFrames_=routing.frames;lastFrameTime_=now;}
        const bool freshPcm=lastFrameTime_>=0.&&now-lastFrameTime_<.5;
        if(a){
            next.rate=a->rate;next.revision=a->revision;settings=a->options;
            next.mode=static_cast<View::Mode>((freshPcm?a->appliedIntent:a->modeIntent)&7U);
            next.status=!freshPcm||!a->active?"WAITING FOR DLMS PCM":a->modeIntent!=a->appliedIntent||a->revision!=a->settledRevision?"APPLYING FILTERS":next.mode==View::Mode::bypass?"BYPASS / DLMS BRANCH ONLY":"FIELD / DLMS BRANCH ONLY";
            for(std::size_t i=0;i<a->captured.size();++i)next.slots[i]={a->captured[i],a->generations[i],i<12,i<12};
            for(std::uint64_t n=0;n<std::min<std::uint64_t>(a->historyCount,a->history.size());++n){
                const auto& event=a->history[(a->historyCount-1-n)%a->history.size()];
                next.history.add(juce::String(event.slot+1).paddedLeft('0',2)+(event.captured?"  CAPTURE  ":"  REMOVE  ")+juce::String(event.spec.hz,1)+" Hz");
            }
        }else{
            const auto fixed=armix::lms::afs::prepareFixed(draft->afsSettings,next.rate);
            for(std::size_t i=0;i<12;++i)next.slots[i]={fixed[i],0,true,true};
            next.revision=engine_.dlmsDesignRevision();next.status="ASSIGN A DLMS OUTPUT / OFFLINE SETTINGS";
        }
        next.profile=juce::StringArray{"MUSIC","MIXED","SPEECH"}[settings.profile];
        next.sensitivity=juce::StringArray{"-6 dB","0 dB","+6 dB"}[settings.sensitivity];
        next.range=juce::StringArray{"80 Hz – 16 kHz","160 Hz – 8 kHz","500 Hz – 8 kHz"}[settings.range];
        next.lift=juce::StringArray{"OFF","30 sec","2 min","5 min","10 min"}[settings.lift];
        if(notice_.isNotEmpty())next.status=notice_;
        const auto scope=next.scopeGeneration;view.setReadback(std::move(next));
        if(a&&freshPcm&&a->active&&a->source==nativeSource(source_)&&a->received!=Runtime::Clock::time_point{}){
            const auto age=std::chrono::duration<double>(Runtime::Clock::now()-a->received).count();
            if(age>=0.&&age<=.5)view.setSpectrum({a->spectrum,source_,scope,a->sequence,now-age});
        }
    }
};
} // namespace armix::lms::ui::afs
