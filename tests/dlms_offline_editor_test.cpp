// SPDX-License-Identifier: AGPL-3.0-only
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../engine/lms/OfflineSpeakerEditor.h"
#include <array>
#include <cassert>
#include <cstdio>
using namespace armix::lms;
int main(){
    auto d=OfflineSpeakerEditor::newStereoFourWay();
    assert(OfflineSpeakerDraftPolicy::valid(d)&&d.outputs.size()==8);
    for(const auto& p:d.outputs)assert(p.portIdentity.empty()&&p.mute&&!p.limiterEnabled);
    assert(OfflineSpeakerEditor::setBoundary(d,0,90.));
    assert(!OfflineSpeakerEditor::setBoundary(d,0,249.));
    assert(d.crossoverHz[0]==90.&&d.crossoverHz[1]==250.);
    const std::array<std::string,2> pair{"OUT-1","OUT-2"};
    OfflineSpeakerEditor::Edit edit;edit.gainDb=-3.;edit.delayMs=2.;
    assert(OfflineSpeakerEditor::editOutputs(d,pair,edit));
    assert(d.outputs[0].gainDb==-3.&&d.outputs[1].delayMs==2.&&d.outputs[2].gainDb==0.);
    edit.gainDb=7.;assert(!OfflineSpeakerEditor::editOutputs(d,pair,edit));
    assert(d.outputs[0].gainDb==-3.&&d.outputs[1].gainDb==-3.);
    edit.gainDb=-4.;
    const std::array<std::string,2> stale{"OUT-1","missing"};
    assert(!OfflineSpeakerEditor::editOutputs(d,stale,edit)&&d.outputs[0].gainDb==-3.);
    edit.section=3;edit.side=1;assert(OfflineSpeakerEditor::editOutputs(d,pair,edit));
    assert(d.outputs[0].section==3&&d.outputs[1].sourceSide==1);
    edit.section=4;assert(!OfflineSpeakerEditor::editOutputs(d,pair,edit));
    for(double rate:{8000.,44100.,48000.,96000.,192000.}){
        d.designRateHz=rate;assert(OfflineSpeakerDraftPolicy::valid(d));
        for(int way=0;way<4;++way)for(double hz:{40.,90.,250.,1000.,2400.,3000.}){
            auto v=crossoverResponse(d,way,hz);assert(std::isfinite(std::abs(v)));
            auto lr=[&](double fc){double x=std::tan(3.14159265358979323846*hz/rate)/std::tan(3.14159265358979323846*fc/rate);return 1./(1.+x*x*x*x);};
            const auto expected=(way?1.-lr(d.crossoverHz[way-1]):1.)*(way<3?lr(d.crossoverHz[way]):1.);
            assert(std::abs(std::abs(v)-expected)<1.e-8);
        }
    }
    SpeakerSystemRequest disconnected;
    assert(OfflineSpeakerDraftPolicy::restoreDisconnected(d,disconnected));
    std::unique_ptr<PreparedSpeakerSystem> kernel;
    assert(!PreparedSpeakerSystem::prepare(disconnected,kernel).ok()&&!kernel);
    std::puts("PASS DLMS V7.1 offline edits, linked output transaction, LR4 response, disconnected restore");
}
