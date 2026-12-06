// SPDX-License-Identifier: AGPL-3.0-only
// Mirror the production translation unit's sibling names: the isolated
// editor must compile even when other native processors define Band/limiter.
namespace armix::builtin_fx { struct Band {}; namespace limiter {} }
#include "../../engine/builtin_fx/multiband/MultibandFieldQualification.h"
#include <iostream>
int main(){
    juce::ScopedJuceInitialiser_GUI gui;
    const auto out=juce::File::getCurrentWorkingDirectory().getChildFile("multiband-qualification");
    auto owner=std::make_unique<armix::builtin_fx::MultibandProcessor>();
    owner->prepareToPlay(48000,128);
    const auto rc=armix::builtin_fx::multiband::qualification::run(out,"standalone",std::move(owner));
    std::cout<<out.getChildFile("report.txt").loadFileAsString()<<'\n';
    return rc;
}
