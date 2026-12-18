// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/native_mixer/SmartIoRobotMotion.h"
#include <array>
#include <cassert>
#include <cmath>

using armix::native_mixer::SmartIoRobotExpression;
using armix::native_mixer::smartIoRobotPose;
int main() {
    // Independent gaze stays lively without a one-eye animation state.
    bool sawSeeking=false,sawSurprise=false,sawJoy=false,sawFocus=false;
    for(std::uint32_t ms=0;ms<60'000;ms+=16) {
        const auto p=smartIoRobotPose(ms,404u);
        if(p.expressionStrength>.6f){
            sawSeeking|=p.expression==SmartIoRobotExpression::seeking;
            sawSurprise|=p.expression==SmartIoRobotExpression::curious;
            sawJoy|=p.expression==SmartIoRobotExpression::delighted;
            sawFocus|=p.expression==SmartIoRobotExpression::focused;
        }
        assert(p.eyelid>=0.f&&p.eyelid<=1.f);
    }
    assert(sawSeeking&&sawSurprise&&sawJoy&&sawFocus);
    using armix::native_mixer::smartIoHelmetBlend;
    float lastFront=1.f,lastSide=0.f;
    for(int i=0;i<=1000;++i){
        const float yaw=float(i)/1000.f;
        const auto right=smartIoHelmetBlend(yaw,true);
        const auto left=smartIoHelmetBlend(-yaw,true);
        assert(left.front==right.front && left.side==right.side);
        assert(!left.mirror && right.mirror==(i>0));
        assert(right.front<=lastFront && right.side>=lastSide);
        assert(lastFront-right.front<.016f && right.side-lastSide<.002f);
        // Source-over opacity where both helmets overlap stays above 97%.
        assert(right.side+right.front*(1.f-right.side)>.97f);
        lastFront=right.front;lastSide=right.side;
    }
    assert(lastFront==0.f && lastSide==1.f);
    assert(smartIoHelmetBlend(.9f,true).front==1.f);
    assert(smartIoHelmetBlend(-1.f,false).side==1.f);
    assert(smartIoHelmetBlend(1.f,false).mirror);
    const auto fallback=smartIoHelmetBlend(0.f,false);
    assert(fallback.front==0.f && fallback.side==1.f && !fallback.mirror);

    const auto right=smartIoRobotPose(4440,0);
    const auto left=smartIoRobotPose(14890,0);
    assert(right.head>.95f && left.head<-.95f);
    auto w0=smartIoRobotPose(0,0);
    assert(w0.expression==SmartIoRobotExpression::warm && w0.eyelid==1.f);
    for(const std::uint32_t seed : {0u,1u,143u,837625u,0xffffffffu}) {
        int blinks=0,shortToastBlinks=0;
        int helpOnset=-1;
        std::uint32_t first=0,last=0,shortest=99999,longest=0;
        bool closed=false, changesWithSeed=false, movesEyesAlone=false, blinksAlone=false;
        int headSamples=0;
        std::array<bool,6> seen{};
        for(std::uint32_t age=0;age<30000;++age) {
            const auto a=smartIoRobotPose(age,seed), b=smartIoRobotPose(age,seed+97u);
            const auto help=smartIoRobotPose(age,seed,true);
            assert(help.head==a.head&&help.eyelid==a.eyelid);
            if(help.expressionStrength>.5f&&helpOnset<0)helpOnset=int(age);
            assert(help.expression==SmartIoRobotExpression::warm||help.expression==SmartIoRobotExpression::curious||
                help.expression==SmartIoRobotExpression::focused);
            assert(help.nextFrame>0u&&help.nextFrame<4000u);
            assert(a.head==b.head); // Changing facial randomness never changes head timing.
            changesWithSeed|=a.eyelid!=b.eyelid||a.gaze!=b.gaze||a.expression!=b.expression;
            movesEyesAlone|=std::abs(a.gaze)>.9f&&a.head==0.f;
            blinksAlone|=a.eyelid<.02f&&a.head==0.f;
            seen[static_cast<unsigned>(a.expression)]=true;
            if(std::abs(a.head)>.001f)++headSamples;
            if(age<4000)assert(a.head==0.f);
            assert(a.expressionStrength>=0.f&&a.expressionStrength<=1.f);
            if(a.eyelid<.15f&&!closed){
                if(blinks==0)first=age;
                else {shortest=std::min(shortest,age-last);longest=std::max(longest,age-last);}
                last=age;++blinks;
                if(age<3600u)++shortToastBlinks;
            }
            closed=a.eyelid<.15f;
            assert(a.eyelid>=0.f&&a.eyelid<=1.f&&std::abs(a.head)<=1.f);
            assert(a.nextFrame>0u&&a.nextFrame<4000u);
        }
        assert(helpOnset>=0&&helpOnset<250);
        assert(first>=445u&&first<830u&&shortToastBlinks>=2);
        assert(blinks>=15&&blinks<=17&&longest>shortest+220u&&shortest>950u);
        assert(changesWithSeed&&movesEyesAlone&&blinksAlone);
        assert(std::count(seen.begin(),seen.end(),true)>=5);
        assert(headSamples<3400);
    }
}

