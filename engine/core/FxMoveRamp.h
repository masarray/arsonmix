// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

namespace armix::dsp
{
// De-click around a rack's single atomic order publication.
// 1 = fade old processing 1->0; 2 = fade new processing 0->1.
// A callback completes one stage; its channel slices share one envelope.
// Does not duplicate VST processing or allocate on the audio thread.
struct FxMoveRamp final
{
    static constexpr float gain (int stage, int sample, int frames) noexcept
    {
        if (stage != 1 && stage != 2) return 1.f;
        if (frames <= 1) return stage == 1 ? 0.f : 1.f;
        const float phase = static_cast<float>(sample) / static_cast<float>(frames-1);
        return stage == 1 ? 1.f-phase : phase;
    }
};

// AUDIO-owned window for the affected channel only. Prepare once per device
// callback; never restart the envelope at JUCE/mixer slice boundaries.
struct FxMoveChannelRamp final
{
    void begin(int stage,int frames) noexcept
    {
        stage_=(stage==1||stage==2)&&frames>0?stage:0;
        total_=frames;offset_=0;
    }
    void apply(float* left,float* right,int frames) noexcept
    {
        if(!stage_||!left||!right||left==right||frames<=0)return;
        for(int i=0;i<frames;++i){
            if(offset_+1<total_){
                const float g=FxMoveRamp::gain(stage_,offset_++,total_);
                left[i]*=g;right[i]*=g;
            }else if(stage_==1){
                left[i]=0.f;right[i]=0.f;
            }
        }
    }
private:
    int stage_=0,total_=0,offset_=0;
};
} // namespace armix::dsp
