// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeCore.h"
namespace arsonmix::bender {
// No GUI state is consulted by the AUDIO owner. Requested settings live in
// ControlPort; this view model contains only editing focus and A/B recall.
class EditorViewModel final {
    NativeCore& core_;
    Settings alternate_{};
    bool b_=false,fineGesture_=false;
    float fineAnchor_=0;
public:
    // Shared by the popup labels and selection handler. Static storage avoids
    // nested-lambda captures of a local array (MSVC C3493).
    inline static constexpr std::array<int,10> manualTempos{60,80,90,100,110,120,128,140,160,180};
    bool setManualTempo(int index)noexcept {
        if(index<0||std::size_t(index)>=manualTempos.size())return false;
        auto s=state();s.tempo=float(manualTempos[std::size_t(index)]);return submit(s);
    }
    bool expanded=false;
    unsigned motionFocus=0,destination=1,voiceFocus=0;
    explicit EditorViewModel(NativeCore& c):core_(c),alternate_(c.port.requested()){}
    Settings state()const noexcept{return core_.port.requested();}
    bool pending()const noexcept{return !core_.quiescent();}
    bool submit(const Settings& s)noexcept{return core_.port.submit(s);}
    bool recall(unsigned index)noexcept{return index<presetNames.size()&&submit(preset(index));}
    int presetIndex()const noexcept{const auto w=encodeWords(state());for(unsigned i=0;i<presetNames.size();++i)if(w==encodeWords(preset(i)))return int(i);return -1;}
    bool swapAB()noexcept{const auto old=state();if(!submit(alternate_))return false;alternate_=old;b_=!b_;return true;}
    bool isB()const noexcept{return b_;}
    void setVoice(unsigned which,float target)noexcept {
        auto s=state();voiceFocus=which<2?which:voiceFocus;
        if(which==2)s.voice.mix=std::clamp(target,0.f,1.f);
        else if(which<2){float& a=which==0?s.voice.pitch:s.voice.formant;float& other=which==0?s.voice.formant:s.voice.pitch;
            if(s.link){const float delta=std::clamp(target-a,std::max(-12.f-a,-12.f-other),std::min(12.f-a,12.f-other));a+=delta;other+=delta;}
            else a=std::clamp(target,-12.f,12.f);
        }
        (void)submit(s);
    }
    // Fine is an edit of the same parameter, not a second DSP pitch offset.
    float fineValue()const noexcept{const auto s=state();const float base=voiceFocus==0?s.voice.pitch:s.voice.formant;return 100*(base-(fineGesture_?fineAnchor_:std::round(base)));}
    void beginFine()noexcept{const auto s=state();fineAnchor_=std::round(voiceFocus==0?s.voice.pitch:s.voice.formant);fineGesture_=true;}
    void endFine()noexcept{fineGesture_=false;}
    void fine(float cents)noexcept{const bool oneShot=!fineGesture_;if(oneShot)beginFine();setVoice(voiceFocus,fineAnchor_+std::clamp(cents,-100.f,100.f)*.01f);if(oneShot)endFine();}
    float hz()const noexcept{return core_.detectedHz();}
    float source(unsigned i)const noexcept{return core_.sourceValue(i);}
    std::uint32_t telemetryRevision()const noexcept{return core_.telemetryRevision();}
    float motionPhase(unsigned i)const noexcept{return core_.motionPhase(i);}
};
} // namespace arsonmix::bender
