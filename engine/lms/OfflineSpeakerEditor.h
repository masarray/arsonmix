// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "LmsOfflineDraft.h"
#include <complex>
#include <span>
#include <string_view>

namespace armix::lms {
// CONTROL-side editing of the session-owned draft; no device or PCM writer.
class OfflineSpeakerEditor final {
public:
    static OfflineSpeakerDraft newStereoFourWay() {
        OfflineSpeakerDraft d;
        d.ways=4; d.stereo=true; d.crossoverHz={80.,250.,2400.};
        for(int way=0;way<4;++way) for(int side=0;side<2;++side) {
            OutputPatch p; p.outputId="OUT-"+std::to_string(way*2+side+1);
            p.section=way; p.sourceSide=side; d.outputs.push_back(std::move(p));
        }
        return d;
    }
    // Shared split is edited once, without rebuilding or clearing routes.
    static bool setBoundary(OfflineSpeakerDraft& d,std::size_t index,double hz) {
        if(index>=d.crossoverHz.size()||!std::isfinite(hz)||hz<20.)return false;
        const auto low=index?d.crossoverHz[index-1]:15.;
        const auto high=index+1<d.crossoverHz.size()?d.crossoverHz[index+1]:d.designRateHz*.45;
        if(hz<=low*1.01||hz>=high||
           (index+1<d.crossoverHz.size()&&high<=hz*1.01))return false;
        d.crossoverHz[index]=hz;return true;
    }
    struct Edit {
        std::optional<double> gainDb,delayMs,ceilingDbfs;
        std::optional<bool> polarityInverted,limiterEnabled;
        std::optional<int> section,side;
        std::optional<std::vector<ParametricBand>> peq;
        std::optional<OutputCompressor> compressor;
    };
    // Selection/link group members are stable logical IDs. Reject an entire
    // batch if any member is stale or any resulting setting is invalid.
    static bool editOutputs(OfflineSpeakerDraft& d,std::span<const std::string> ids,const Edit& e) {
        if(ids.empty()||ids.size()>d.outputs.size())return false;
        auto next=d;
        std::unordered_set<std::string_view> visited;
        for(const auto& id:ids) {
            if(!visited.insert(id).second)return false;
            auto it=std::find_if(next.outputs.begin(),next.outputs.end(),[&](const auto& p){return p.outputId==id;});
            if(it==next.outputs.end())return false;
            auto& p=*it;
            if(e.gainDb)p.gainDb=*e.gainDb;
            if(e.delayMs)p.delayMs=*e.delayMs;
            if(e.ceilingDbfs)p.ceilingDbfs=*e.ceilingDbfs;
            if(e.polarityInverted)p.polarityInverted=*e.polarityInverted;
            if(e.limiterEnabled)p.limiterEnabled=*e.limiterEnabled;
            if(e.section)p.section=*e.section;
            if(e.side)p.sourceSide=*e.side;
            if(e.peq)p.peq=*e.peq;
            if(e.compressor)p.compressor=*e.compressor;
        }
        if(!OfflineSpeakerDraftPolicy::valid(next))return false;
        d=std::move(next);return true;
    }
};
// Exact electrical transfer of the adjacent LR4 cascades in PreparedSpeakerSystem.
// No claim of flat acoustic summation or real hardware response.
inline std::complex<double> crossoverResponse(const OfflineSpeakerDraft& d,int way,double hz) noexcept {
    if(way<0||way>=d.ways||d.crossoverHz.size()!=static_cast<std::size_t>(d.ways-1)||
       !std::isfinite(d.designRateHz)||d.designRateHz<8000.||
       !std::isfinite(hz)||hz<0.||hz>=d.designRateHz*.5)return {};
    constexpr double pi=3.14159265358979323846;
    const auto z=std::polar(1.,-2.*pi*hz/d.designRateHz),z2=z*z;
    auto response=std::complex<double>{1.,0.};
    const auto cascade=[&](double fc,bool high) {
        const auto b=Biquad::make(d.designRateHz,fc,high);
        const auto h=(b.b0+b.b1*z+b.b2*z2)/(1.+b.a1*z+b.a2*z2);
        response*=h*h;
    };
    if(way>0)cascade(d.crossoverHz[static_cast<std::size_t>(way-1)],true);
    if(way+1<d.ways)cascade(d.crossoverHz[static_cast<std::size_t>(way)],false);
    return response;
}
} // namespace armix::lms
