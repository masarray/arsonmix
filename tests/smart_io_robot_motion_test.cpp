// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/native_mixer/SmartIoRobotMotion.h"
#include <cassert>
#include <cmath>

using armix::native_mixer::smartIoRobotPose;
using armix::native_mixer::SmartIoRobotExpression;
int main() {
    const auto blink=smartIoRobotPose(875,0);
    const auto shifted=smartIoRobotPose(875,159);
    assert(blink.eyelid < .01f && shifted.eyelid==1.f);
    assert(blink.head==0.f && blink.gaze==0.f);
    const auto right=smartIoRobotPose(2450,0);
    const auto left=smartIoRobotPose(8260,0);
    assert(right.head>.95f && left.head<-.95f);
    assert(right.eyelid==1.f && left.eyelid==1.f);
    const auto glance=smartIoRobotPose(1500,0);
    assert(glance.gaze>.95f && glance.head==0.f && glance.eyelid==1.f);
    assert(smartIoRobotPose(0,0).expression==SmartIoRobotExpression::warm);
    assert(smartIoRobotPose(1730,0).expression==SmartIoRobotExpression::curious);
    assert(smartIoRobotPose(4500,0).expression==SmartIoRobotExpression::delighted);
    assert(smartIoRobotPose(7200,0).expression==SmartIoRobotExpression::focused);
    for(std::uint32_t age=0;age<30000;++age) {
        const auto a=smartIoRobotPose(age,0), b=smartIoRobotPose(age,143);
        assert(a.head==b.head && a.gaze==b.gaze);
        assert(a.eyelid>=0.f && a.eyelid<=1.f && std::abs(a.head)<=1.f);
        assert(a.nextFrame>0u && a.nextFrame<4000u);
    }
}
