// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../LiveAudioEngine.h"
#include "DlmsWorkspaceLayout.h"
#include "../../engine/lms/OfflineSpeakerEditor.h"
namespace armix::lms::ui {
// All edit transactions target the authoritative native session. No second
// parameter copy or optimistic DSP state; only a transient transaction draft.
class DlmsWorkspaceViewModel final {
    using Stage=armix::lms::LiveSpeakerOutputStage;
    using Editor=armix::lms::OfflineSpeakerEditor;
    using Draft=armix::lms::OfflineSpeakerDraft;
    LiveAudioEngine& engine_;
public:
    enum class Field {gain,delay,ceiling,frequency,q,peqGain,boundary,compThreshold,compRatio,compAttack,compRelease,compKnee,compMakeup};
    explicit DlmsWorkspaceViewModel(LiveAudioEngine& engine):engine_(engine){}
    std::uint64_t revision()const noexcept{return engine_.dlmsDesignRevision();}
    const Draft* design()const noexcept{const auto& d=engine_.dlmsDesign();return d?&*d:nullptr;}
    const OutputPatch* output(const std::string& id)const noexcept{if(const auto* d=design())for(const auto& p:d->outputs)if(p.outputId==id)return &p;return nullptr;}
    const Stage::Route* route(const std::string& id)const noexcept{for(const auto& r:engine_.dlmsRoutes())if(r.outputId==id)return &r;return nullptr;}
    bool commit(Draft d,std::uint64_t rev){return engine_.replaceDlmsDesign(rev,std::move(d));}
    bool edit(const std::string& id,bool input,bool link,const Editor::Edit& e,std::uint64_t rev,double rate){
        const auto* d=design();const auto* p=output(id);
        if(!d||!p||rev!=revision())return false;
        auto next=*d;
        if(input){
            if(!e.peq||!OfflineSpeakerDraftPolicy::validPeq(*e.peq,rate)||!OfflineSpeakerDraftPolicy::validPeq(*e.peq,next.designRateHz))return false;
            next.inputPeq=*e.peq;
        }else{
            std::vector<std::string> ids;
            for(const auto& o:next.outputs)if(o.outputId==id||(link&&o.section==p->section))ids.push_back(o.outputId);
            if(!Editor::editOutputs(next,ids,e))return false;
        }
        return commit(std::move(next),rev);
    }
    bool boundary(int band,double hz,std::uint64_t rev,double rate,bool clamp){
        const auto* d=design();if(!d||rev!=revision()||band<0||band>=int(d->crossoverHz.size())||!std::isfinite(hz))return false;
        auto next=*d;const auto i=std::size_t(band);
        const double lo=(i?next.crossoverHz[i-1]:20.)*1.01;
        const double hi=i+1<next.crossoverHz.size()?next.crossoverHz[i+1]/1.01:std::min(maximumHz(rate),maximumHz(next.designRateHz));
        if(clamp){if(hi-lo<=.002)return false;hz=std::clamp(hz,lo+.001,hi-.001);}
        if(hz>=maximumHz(rate)||!Editor::setBoundary(next,i,hz))return false;
        return commit(std::move(next),rev);
    }
    bool scalar(const std::string& id,bool input,bool link,Field field,int band,double value,std::uint64_t rev,double rate){
        if(!std::isfinite(value))return false;
        if(field==Field::boundary)return boundary(band,value,rev,rate,false);
        const auto* p=output(id);const auto* d=design();if(!p||!d||rev!=revision())return false;
        Editor::Edit e;
        switch(field){
            case Field::gain:e.gainDb=value;break;
            case Field::delay:e.delayMs=value;break;
            case Field::ceiling:e.ceilingDbfs=value;break;
            case Field::frequency:case Field::q:case Field::peqGain:{
                auto eq=input?d->inputPeq:p->peq;
                if(band<0||band>=int(eq.size()))return false;
                auto& b=eq[std::size_t(band)];
                if(field==Field::frequency)b.frequencyHz=value;else if(field==Field::q)b.q=value;else b.gainDb=value;
                e.peq=std::move(eq);break;
            }
            case Field::compThreshold:case Field::compRatio:case Field::compAttack:case Field::compRelease:case Field::compKnee:case Field::compMakeup:{
                auto c=p->compressor;const auto n=static_cast<float>(value);
                switch(field){
                    case Field::compThreshold:c.settings.thresholdDb=n;break;case Field::compRatio:c.settings.ratio=n;break;
                    case Field::compAttack:c.settings.attackMs=n;break;case Field::compRelease:c.settings.releaseMs=n;break;
                    case Field::compKnee:c.settings.kneeDb=n;break;case Field::compMakeup:c.settings.makeupDb=n;break;
                    default:break;
                }e.compressor=c;break;
            }
            case Field::boundary:break;
        }
        return edit(id,input,link,e,rev,rate);
    }
    juce::String playbackDevice()const{return engine_.dlmsPlaybackDevice();}
    auto ports(const std::string& id)const{
        auto list=engine_.dlmsPorts();
        for(auto& p:list)for(const auto& r:engine_.dlmsRoutes())if(r.ordinal==p.ordinal&&r.outputId!=id)p.occupied=true;
        return list;
    }
    std::uint64_t deviceEpoch()const noexcept{return engine_.dryRoutingLabEpoch();}
    bool selectPort(std::uint64_t rev,std::uint64_t epoch,const std::string& id,int pin,const juce::String& name,bool muted=true){return engine_.setDlmsRoute(rev,epoch,id,pin,name,muted);}
    bool mute(std::uint64_t rev,const std::string& id,bool mute){return engine_.setDlmsRouteMute(rev,id,mute);}
};
}
