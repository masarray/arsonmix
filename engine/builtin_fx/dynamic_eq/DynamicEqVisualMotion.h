// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>

namespace armix::builtin_fx::dynamic_eq {
// Presentation-only scalar. CSS ease-out cubic-bezier(0,0,.58,1),
// evaluated with a fixed eight-iteration inversion; no allocation or locks.
struct VisualTween {
    float value=0.f,from=0.f,target=0.f;
    double start=0.,duration=0.;
    explicit VisualTween(float v=0.f) noexcept : value(v),from(v),target(v) {}
    void snap(float v) noexcept {value=from=target=v;duration=0.;}
    static float easeOut(float x) noexcept {
        float lo=0.f,hi=1.f;
        for(int i=0;i<8;++i){
            const float t=(lo+hi)*.5f,u=1.f-t;
            const float bx=3.f*u*t*t*.58f+t*t*t;
            if(bx<x)lo=t;else hi=t;
        }
        const float t=(lo+hi)*.5f;
        return t*t*(3.f-2.f*t);
    }
    bool advance(double now) noexcept {
        if(duration<=0.)return false;
        const float t=float(std::clamp((now-start)/duration,0.,1.));
        if(t>=1.f){snap(target);return false;}
        value=from+(target-from)*(t<=0.f?0.f:easeOut(t));
        return true;
    }
    void retarget(float v,double now,double ms) noexcept {
        advance(now);
        if(value==v||ms<=0.){snap(v);return;}
        from=value;target=v;start=now;duration=ms;
    }
};
}
