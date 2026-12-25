// SPDX-License-Identifier: AGPL-3.0-only
#include "LanTransport.h"
#include <iostream>
#include <string>
int main(){
    using namespace armix::remote;
    std::string link,label,line;
    std::cerr<<"Private invitation link: ";
    if(!std::getline(std::cin,link))return 1;
    auto invite=LanInvite::parsePrivateLink(link);link.clear();
    if(!invite){std::cerr<<"Invalid private invitation.\n";return 1;}
    std::cerr<<"Your name: ";if(!std::getline(std::cin,label)||label.empty())return 1;
    std::cerr<<"Verification phrase: "<<std::string(invite->pin.data()+56,8)<<"\n";
    LanClient client;
    if(!client.connectPinned(*invite,label)){std::cerr<<"Connection failed. Request a new invitation.\n";return 2;}
    invite.reset();
    std::cerr<<"Waiting for owner approval...\n";
    if(!client.awaitApproval()){std::cerr<<"Not approved.\n";return 2;}
    std::cerr<<"Connected (limited developer controls). STATE<TAB>0 shows accepted values; quit ends.\n";
    while(std::getline(std::cin,line)&&line!="quit"){
        LanFrame req,reply;
        if(!LanFrame::make(line,req)){std::cerr<<"Invalid command.\n";continue;}
        if(!client.exchange(req,reply)){std::cerr<<"Connection ended.\n";return 0;}
        std::cout<<reply.view()<<'\n';
    }
    client.disconnect();
}
