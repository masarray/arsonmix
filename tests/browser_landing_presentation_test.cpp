// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/browser/BrowserLandingPresentation.h"
#include <cassert>
#include <iostream>
#include <vector>
int main(){
    using namespace armix::browser;
    constexpr int w=640,h=480;
    std::vector<std::uint32_t> pixels(w*h);
    assert(!hasVisibleWebsiteContent(nullptr,w,h));
    assert(!hasVisibleWebsiteContent(pixels.data(),w,h)); // transparent transport
    for(auto base:{0xffffffffu,0xff111719u,0xff000000u}){
        std::fill(pixels.begin(),pixels.end(),base);
        assert(!hasVisibleWebsiteContent(pixels.data(),w,h)); // CEF blank background
        for(int x:{15,25,35})pixels[5*w+x]=base&0xff000000u;
        if(base!=0xff000000u&&base!=0xff111719u)
            assert(hasVisibleWebsiteContent(pixels.data(),w,h)); // small high-contrast content
        for(int x:{15,25,35})pixels[5*w+x]=0xff50c9ffu;
        assert(hasVisibleWebsiteContent(pixels.data(),w,h)); // small masthead
    }
    assert(landingWebsiteOpacity(0,true)==0.f);
    assert(landingWebsiteOpacity(500,true)==.5f);
    assert(landingWebsiteOpacity(999,true)<1.f);
    assert(landingWebsiteOpacity(1000,true)==1.f);
    assert(landingWebsiteOpacity(12000,true)==1.f);
    assert(landingWebsiteOpacity(0,false)==1.f);
    std::cout<<"Local Browser landing: blank, visible content, 1000ms and reduced motion PASS\n";
}
