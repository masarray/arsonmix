// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../engine/builtin_fx/HarmonyMusicKey.h"
#include "NativeMusicGuideLatch.h"

namespace rappson {
// One analyzer per accepted source, owned by the published native graph.
class NativeMusicSourceAnalyzer final {
public:
    bool prepare(double rate)noexcept{active_=scaleActive_=false;if(!detector_.prepare(rate))return false;scale_.prepare(rate);return true;}
    void idle()noexcept{if(active_){detector_.reset();active_=false;}if(scaleActive_){scale_.reset();scaleActive_=false;}}
    void observe(const float* l,const float* r,int n,bool anyFresh,bool scaleRequested=false)noexcept{
        if(!active_||!anyFresh){detector_.reset();if(scaleActive_)scale_.reset();}
        active_=true;detector_.process(l,r,n);
        if(scaleRequested){
            if(!scaleActive_)scale_.reset();
            scaleActive_=true;if(n>0)scale_.observe(detector_.chordEstimate(),unsigned(n));
        }else if(scaleActive_){scale_.reset();scaleActive_=false;}
    }
    armix::harmony::MusicKeyEstimate scaleEvidence()const noexcept{
        return scaleActive_?scale_.estimate():armix::harmony::MusicKeyEstimate{};
    }
    armix::harmony::MusicKeyEstimate key()const noexcept{return detector_.estimate();}
    armix::harmony::MusicChordEstimate chord()const noexcept{return detector_.chordEstimate();}
private:
    armix::harmony::MusicKeyDetector detector_{};
    ChordScaleEvidence scale_{};
    bool active_=false,scaleActive_=false;
};
} // namespace rappson
