// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../LiveAudioEngine.h"
#include "AfsSpectrumPresentation.h"
namespace armix::lms::ui {
// Presentation-only ownership; accepted design and PCM remain in native
// engine. One subscription for the visible editor, no secondary render clock.
class DlmsTelemetryViewModel {
    using Stage=armix::lms::LiveSpeakerOutputStage;
    using Runtime=armix::lms::afs::Runtime;
    LiveAudioEngine& engine_;
    afs::SpectrumPresentation spectrum_;
    LimiterHistory limiter_;
    int peq_=-1,limit_=-1;
    std::uint64_t scope_=0,intent_=0,continuity_=0,gen_=0,sequence_=0,epoch_=0,plan_=0,revision_=0;
    double lastLimit_=-1.;
    void resetSpectrum(){intent_=continuity_=sequence_=0;spectrum_.select(peq_==-1?afs::SpectrumSource::off:afs::SpectrumSource::post,++gen_);}
public:
    explicit DlmsTelemetryViewModel(LiveAudioEngine& e):engine_(e){}
    ~DlmsTelemetryViewModel(){select(-1,-1);}
    void select(int peq,int limit){
        if(peq_!=peq){peq_=peq;engine_.setDlmsPeqTap(peq);resetSpectrum();}
        if(limit_!=limit){limit_=limit;engine_.setDlmsLimiterTap(limit);limiter_.reset();lastLimit_=-1.;}
    }
    void refresh(const Stage::Readback& r,bool fresh,double now){
        const auto scope=engine_.dlmsAfsScope();
        if(scope_!=scope){scope_=scope;resetSpectrum();}
        if(peq_!=-1){
            if(const auto p=engine_.dlmsPeqReadback();p&&fresh&&!r.pending&&!r.failed){
                if(p->intent!=intent_||p->continuity!=continuity_){resetSpectrum();intent_=p->intent;continuity_=p->continuity;}
                const auto age=std::chrono::duration<double>(Runtime::Clock::now()-p->received).count();
                if(p->sequence!=sequence_&&age>=0.&&age<=.5){
                    // Small normalized frequency smoothing in power domain.
                    auto v=p->values;
                    for(std::size_t i=1;i+1<v.size();++i)v[i]=float(10.*std::log10(.25*std::pow(10.,p->values[i-1]/10.)+.5*std::pow(10.,p->values[i]/10.)+.25*std::pow(10.,p->values[i+1]/10.)));
                    if(spectrum_.accept({v,afs::SpectrumSource::post,gen_,p->sequence,now-age}))sequence_=p->sequence;
                }
            }
            spectrum_.advance(now);
        }
        if(epoch_!=r.epoch||plan_!=r.preparedRevision||revision_!=r.appliedRevision){epoch_=r.epoch;plan_=r.preparedRevision;revision_=r.appliedRevision;limiter_.reset();lastLimit_=-1.;}
        if(limit_>=0&&limit_<Stage::maxPins){
            const auto i=std::size_t(limit_);
            if(fresh&&!r.pending&&!r.failed&&r.status[i]==Stage::Status::live){
                if(limiter_.observe(r.limiterMeter[i]))lastLimit_=now;
                if(lastLimit_>=0.&&now-lastLimit_>.5){limiter_.expire();lastLimit_=-1.;}
            }else{limiter_.expire();lastLimit_=-1.;}
        }
    }
    const auto& spectrum()const noexcept{return spectrum_.values();}
    const auto& limiter()const noexcept{return limiter_;}
};
}
