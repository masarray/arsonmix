// SPDX-License-Identifier: AGPL-3.0-only
#include "SessionProfile.h"
#include <iostream>
#include <cstdlib>
using namespace rappson;
static void req(bool x){if(!x){std::cerr<<"SESSION_CODEC_FAIL\n";std::exit(1);}}
int main(){
    auto s=PreviewPort().capture();s[index(Param::humanize)]=71;
    for(unsigned i=0;i<8;++i){
        Snapshot out{};unsigned id=99;
        req(decodeSession(encodeSession(s,i),out,id)&&out==s&&id==i);
        req(decodeSnapshot(encodeSnapshot(s),out)&&out==s);
    }
    req(encodeSession(s,0)==encodeSnapshot(s));
    req(encodeSession(s,8).empty());
    Snapshot out=s;unsigned id=4;
    for(const auto* bad:{"RAPPSON_SESSION_2\nprofile=8\n","RAPPSON_SESSION_2\nprofile=01\n","RAPPSON_SESSION_2\nprofile=-1\n","RAPPSON_STATE_1\n","RAPPSON_SESSION_2\nprofile=2\nRAPPSON_STATE_1\n"}){
        req(!decodeSession(bad,out,id)&&out==s&&id==4);
    }
    ProfileSelection p,q;req(p.active()==-1&&p.requested()==0);
    req(p.request(5)&&!p.request(5)&&!p.request(8)&&p.active()==-1);
    p.applied(5);req(p.request(2)&&p.active()==5&&p.requested()==2&&q.requested()==0);
    p.inactive();req(p.active()==-1&&p.requested()==2);
    std::cout<<"RAPPSON_SESSION_CODEC_PASS\n";
}
