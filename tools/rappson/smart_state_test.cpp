// SPDX-License-Identifier: AGPL-3.0-only
#include "SessionProfile.h"
#include <cstdlib>
#include <iostream>
using namespace rappson;
static void req(bool ok){if(!ok)std::exit(1);}
int main(){
    unsigned exposed=0;for(unsigned i=0;i<index(Param::count);++i)exposed+=smartParameter(static_cast<Param>(i));req(exposed==22);
    for(unsigned i=0;i<5;++i){
        auto s=smartFactoryPreset(i);req(validSmartSnapshot(s));
        for(unsigned p:{1u,3u,5u,7u}){Snapshot next{};unsigned id=0;req(decodeSmartSession(encodeSmartSession(s,p),next,id)&&next==s&&id==p);}
        auto old=s;unsigned id=3;req(!decodeSmartSession(encodeSession(s,1),old,id)&&old==s&&id==3);
        req(encodeSmartSession(s,0).empty());s[index(Param::fxOn)]=1;req(!validSmartSnapshot(s)&&encodeSmartSession(s,1).empty());
    }
    std::cout<<"SMART_STATE_PASS exposed=22 profiles=4 presets=5\n";
}
