// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../engine/builtin_fx/HarmonyMusicKey.h"

namespace rappson {
// One analyzer per accepted source, owned by the published native graph.
class NativeMusicSourceAnalyzer final {
public:
    bool prepare(double rate)noexcept{active_=false;return detector_.prepare(rate);}
    void idle()noexcept{if(active_){detector_.reset();active_=false;}}
    void observe(const float* l,const float* r,int n,bool anyFresh)noexcept{
        if(!active_||!anyFresh)detector_.reset();
        active_=true;detector_.process(l,r,n);
    }
    armix::harmony::MusicKeyEstimate key()const noexcept{return detector_.estimate();}
    armix::harmony::MusicChordEstimate chord()const noexcept{return detector_.chordEstimate();}
private:
    armix::harmony::MusicKeyDetector detector_{};
    bool active_=false;
};
} // namespace rappson
