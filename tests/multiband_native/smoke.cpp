// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/builtin_fx/multiband/MultibandFieldQualification.h"
#include <iostream>
int main(){
    juce::ScopedJuceInitialiser_GUI gui;
    const auto out=juce::File::getCurrentWorkingDirectory().getChildFile("multiband-qualification");
    const auto rc=armix::builtin_fx::multiband::qualification::run(out,"standalone");
    std::cout<<out.getChildFile("report.txt").loadFileAsString()<<'\n';
    return rc;
}
