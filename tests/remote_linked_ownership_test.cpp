// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/remote/NativeRemoteLinkedOwnership.h"
#include <cassert>
#include <iostream>
int main(){
    using namespace armix::remote;
    const std::array<std::uint64_t,2> selected{1,2};
    const auto sends=[](std::uint64_t c)->std::optional<std::uint64_t>{return c==1?10:c==2?20:0;};
    const std::array<std::uint64_t,1> visible{1};
    const auto channelOf=[](std::uint64_t c){return c;};
    const auto gesture=[](std::uint64_t,std::uint64_t c,std::uint64_t e){return c==1&&e==10;};
    assert(linkedGestureOwns(selected,2,20,visible,channelOf,sends,gesture));
    assert(!linkedGestureOwns(selected,2,21,visible,channelOf,sends,gesture));
    assert(!linkedGestureOwns(selected,3,0,visible,channelOf,sends,gesture));
    assert(linkedSelectionOwns(selected,2,20,sends));
    assert(!linkedSelectionOwns(selected,2,10,sends));
    auto expected=juce::JSON::parse(R"([{"channel":"1","edge":"0","op":"SET_FADER","value":-10},{"channel":"2","edge":"0","op":"SET_FADER","value":-12},{"channel":"3","edge":"30","op":"SET_WIRE_GAIN","value":-5}])");
    assert(linkedExpectedOwns(expected,2,"SET_FADER",0));
    assert(!linkedExpectedOwns(expected,2,"SET_PAN",0));
    assert(!linkedExpectedOwns(expected,4,"SET_FADER",0));
    assert(linkedExpectedOwns(expected,3,"SET_WIRE_GAIN",30));
    assert(!linkedExpectedOwns(expected,3,"SET_WIRE_GAIN",31));
    std::cout<<"ARSONLINK_LINKED_EXACT_LOCAL_TARGET_OWNERSHIP_PASS\n";
}
