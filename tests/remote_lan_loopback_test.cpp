// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/remote/LanTransport.h"
#include "../engine/remote/RemoteWireCodec.h"
#include <array>
#include <chrono>
#include <thread>
#include <iostream>
#include <cstdlib>
#include <atomic>
#include <vector>

namespace {
using namespace armix::remote;
using namespace std::chrono_literals;
void require(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::abort();}}
template<class Predicate> bool waitFor(Predicate predicate,std::chrono::milliseconds duration=5000ms){
    const auto end=std::chrono::steady_clock::now()+duration;
    while(std::chrono::steady_clock::now()<end){
        if(predicate())return true;
        std::this_thread::sleep_for(2ms);
    }
    return predicate();
}
}
int main(){
    LanFrame bounded;require(!LanFrame::make(std::string(LanFrame::limit+1,'x'),bounded),"oversized frame rejected");
    require(privateIpv4("127.0.0.1")&&privateIpv4("192.168.1.10")&&
            privateIpv4("172.16.1.1")&&privateIpv4("10.1.1.1"),"private addresses");
    require(!privateIpv4("0.0.0.0")&&!privateIpv4("8.8.8.8")&&
            !privateIpv4("192.168.001.1")&&!privateIpv4("172.32.1.1"),"public/wildcard rejected");
    require(!LanSession::start("0.0.0.0"),"wildcard listener forbidden");
    auto session=LanSession::start("127.0.0.1");require(bool(session),"start worker");
    LanInvite invite;
    require(waitFor([&]{return session->invite(invite);}),"invite ready");
    const auto link=invite.privateLink();
    auto parsed=LanInvite::parsePrivateLink(link);
    require(parsed&&parsed->pin==invite.pin&&parsed->token==invite.token&&parsed->port==invite.port,"strict link roundtrip");
    require(!LanInvite::parsePrivateLink(link+"x")&&!LanInvite::parsePrivateLink("arsonlink://8.8.8.8:1/v1#abc"),"invalid link");
    {
        auto bad=invite;bad.pin[0]=bad.pin[0]=='0'?'1':'0';
        LanClient client;require(!client.connectPinned(bad,"wrong pin"),"wrong certificate pin rejected");
    }
    {
        auto bad=invite;bad.token[0]=bad.token[0]=='0'?'1':'0';
        LanClient client;require(!client.connectPinned(bad,"wrong token"),"wrong invitation rejected");
    }
    std::atomic<bool> joined=false,approved=false,complete=false;
    std::thread helper([&]{
        LanClient client;require(client.connectPinned(invite,"Local helper"),"authenticated invite");
        joined.store(true,std::memory_order_release);
        LanFrame request,answer;
        require(LanFrame::make("PING",request)&&!client.exchange(request,answer),"no commands before local consent");
        require(client.awaitApproval(),"consent");
        approved.store(true,std::memory_order_release);
        require(client.exchange(request,answer)&&answer.view()=="PONG","authenticated ping");
        require(LanFrame::make("SET\t1\t0\t2\t3\t4\t7\tSET_FADER\t1\t0\t-8.5",request)&&
                client.exchange(request,answer)&&answer.view()=="ACK\t1\tACCEPTED","typed control loopback");
        require(LanFrame::make("SET\t1\t0\t2\t3\t4\t7\tSET_FADER\t1\t0\t-4",request)&&
                client.exchange(request,answer)&&answer.view()=="ACK\t1\tREJECTED","replay rejection roundtrip");
        complete.store(true,std::memory_order_release);
        // Owner revoke must terminate peer, and not accept more work.
        require(waitFor([&]{return !session->active();}),"revoke visible locally");
        require(!client.exchange(request,answer),"revoked connection cannot mutate");
    });
    require(waitFor([&]{return joined.load(std::memory_order_acquire);})&&
            session->phase()==LanPhase::awaitingConsent&&session->helperLabel()=="Local helper",
            "exact helper awaiting local consent");
    LanFrame request,answer;require(!session->takeRequest(request)&&!session->active(),"no control before consent");
    require(session->approve()&&!session->approve(),"single owner approval");
    require(waitFor([&]{return approved.load(std::memory_order_acquire);}),"connected");
    require(waitFor([&]{return session->takeRequest(request);}),"owner sees request");
    require(session->active(),"owner active");
    // Real TLS frames and canonical typed policy, using an in-memory fixture.
    // This does not run JUCE or claim physical/native PCM mutation.
    std::array<ChannelStripDefinition,1> rows{};rows[0].id=ChannelId{1};
    const std::array<ChannelId,1> ids{ChannelId{1}};
    const Revision rev{0,2,3,4};const Grant grant{Role::mix,0,13,100,ids,{},true};
    AcceptedFrame accepted{rev,rows,13,0,10};
    const auto decoded=decodeWire(request.view(),13);
    require(decoded.kind==WireKind::scalar,"strict scalar decoder");
    accepted.localControl={rev,{Operation::faderDb,ChannelId{1},0},7,false};
    require(authorizeMutation(grant,accepted,decoded.intent)==Fault::none,"exact scope and fence admitted");
    rows[0].faderLinear=static_cast<float>(std::pow(10.,std::get<double>(decoded.intent.value)/20.));
    accepted.lastConsumedSequence=decoded.intent.sequence;
    require(LanFrame::make("ACK\t1\tACCEPTED",answer)&&session->respond(answer),"owner ACK");
    require(waitFor([&]{return session->takeRequest(request);}),"replay delivered to owner");
    const auto replay=decodeWire(request.view(),13);
    require(replay.kind==WireKind::scalar&&authorizeMutation(grant,accepted,replay.intent)==Fault::replay,
        "owner replay rejected");
    require(LanFrame::make("ACK\t1\tREJECTED",answer)&&session->respond(answer),"owner reject ACK");
    require(waitFor([&]{return complete.load(std::memory_order_acquire);}),"helper got both ACKs");
    require(decodeWire("SET\t2\t0\t2\t3\t4\t7\tEXEC_OS\t1\t0\t0",13).kind==WireKind::invalid&&
        decodeWire("SET\t2\t0\t2\t3\t4\t7\tSET_FADER\t1\t0\tnan",13).kind==WireKind::invalid&&
        decodeWire("SET\t2\t0\t2\t3\t4\t7\tSET_MUTE\t1\t0\t1",13).kind==WireKind::invalid,
        "arbitrary and malformed commands rejected");
    session->stop();
    require(!session->active()&&!session->takeRequest(request),"immediate local revoke");
    helper.join();require(waitFor([&]{return session->done();}),"worker closes");
    std::cout<<"ARSONLINK_TLS_PIN_CONSENT_TYPED_LOOPBACK_REPLAY_REVOKE_PASS\n";
}
