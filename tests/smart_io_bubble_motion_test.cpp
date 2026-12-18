// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/native_mixer/SmartIoBubbleMotion.h"
#include <cassert>

using namespace armix::native_mixer;
constexpr bool resting(SmartIoBubblePose pose){
    return pose.scaleX==1.f&&pose.scaleY==1.f&&pose.dx==0.f&&pose.dy==0.f&&pose.alpha==1.f;
}
static_assert(resting(smartIoBubblePose(0,false)));
static_assert(resting(smartIoBubblePose(smartIoBubblePopMs)));
static_assert(resting(smartIoBubblePose(5000)));
static_assert(smartIoBubblePose(0).dx<0.f&&smartIoBubblePose(0).dy>0.f);
static_assert(smartIoBubblePose(smartIoBubbleApexMs).scaleX>1.05f);

int main(){
    for(std::uint32_t age=0;age<smartIoBubblePopMs;++age){
        const auto pose=smartIoBubblePose(age);
        const auto next=smartIoBubblePose(age+1);
        assert(pose.alpha>=.78f&&pose.alpha<=1.f);
        assert(age<smartIoBubbleApexMs?pose.scaleX<=next.scaleX:pose.scaleX>=next.scaleX);
        assert(age<smartIoBubbleApexMs?pose.dx<=next.dx:pose.dx>=next.dx);
        // The production invalidation covers both the former and current pixels.
        constexpr float width=185.f,height=81.f,anchorX=5.f,anchorY=height-9.f;
        const float left=anchorX*(1.f-pose.scaleX)+pose.dx;
        const float top=anchorY*(1.f-pose.scaleY)+pose.dy;
        const float right=left+pose.scaleX*width,bottom=top+pose.scaleY*height;
        assert(left>=-19.f&&right<=width+19.f);
        assert(top>=-11.f&&bottom<=height+11.f);
    }
}
