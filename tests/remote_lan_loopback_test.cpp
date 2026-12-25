// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/remote/LanTransport.h"
#if defined(ARMIX_ARSONLINK_PAKE)
 #include "../src/remote/RemoteSupportPake.h"
#endif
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
void exercise(LanAuth auth){
    const bool support=auth==LanAuth::supportPsk,phone=auth==LanAuth::phonePinned,pake=auth==LanAuth::supportPake;
    LanFrame bounded;require(!LanFrame::make(std::string(LanFrame::limit+1,'x'),bounded),"oversized frame rejected");
    require(privateIpv4("127.0.0.1")&&privateIpv4("192.168.1.10")&&
            privateIpv4("172.16.1.1")&&privateIpv4("10.1.1.1"),"private addresses");
    require(!privateIpv4("0.0.0.0")&&!privateIpv4("8.8.8.8")&&
            !privateIpv4("192.168.001.1")&&!privateIpv4("172.32.1.1"),"public/wildcard rejected");
    require(!LanSession::start("0.0.0.0"),"wildcard listener forbidden");
    auto session=pake?LanSession::startShortSupport("127.0.0.1","01234567"):
        support?LanSession::startSupport("127.0.0.1"):(phone?LanSession::startPhone("127.0.0.1"):LanSession::start("127.0.0.1"));
    require(bool(session),"start worker");
    LanInvite invite;
    require(waitFor([&]{return session->invite(invite);}),"invite ready");
    auto connect=[&](LanClient& client,const LanInvite& credential,std::string_view name){
        return pake?client.connectShortSupport(credential,name):support?client.connectSupport(credential,name):(phone?client.connectPhone(credential,name):client.connectPinned(credential,name));
    };
    if(pake){
        const auto id=invite.sessionId(),password=invite.password();
        require(id.size()==10&&password=="01234567"&&invite.privateLink().empty()&&invite.phoneLink().empty()&&
            invite.pin==std::array<char,64>{}&&invite.token==std::array<char,32>{},"short code is neither certificate pin nor PSK");
        auto parsed=LanInvite::parseShortSupportCredentials(id,password);
        require(parsed&&parsed->auth==LanAuth::supportPake&&parsed->address==invite.address&&parsed->port==invite.port&&
            parsed->password()==password,"short code endpoint roundtrip");
        require(!LanInvite::parseShortSupportCredentials(id,"12345")&&!LanInvite::parseShortSupportCredentials(id,"123456789")&&
            !LanInvite::parseShortSupportCredentials(id,"123abc")&&!LanInvite::parseShortSupportCredentials("Z"+id.substr(1),password)&&
            !LanInvite::parseShortSupportCredentials("081040G7WG",password),"invalid short code and public endpoint reject");
        {
            auto bad=*parsed;bad.shortCode="01234568";
            LanClient client;require(!client.connectShortSupport(bad,"wrong code"),"wrong PAKE password denied");
        }
        {
            auto bad=*parsed;bad.auth=LanAuth::supportPsk;bad.token.fill('0');
            LanClient client;require(!client.connectSupport(bad,"wrong role"),"old PSK cannot enter PAKE listener");
            require(!client.connectSupport(*parsed,"wrong API")&&!client.connectPhone(*parsed,"wrong API"),"typed short code cannot downgrade");
        }
        invite=*parsed;
    }else if(support){
        const auto id=invite.sessionId(), password=invite.password();
        require(id.size()==10&&password.size()==26&&invite.privateLink().empty(),"support ID/password not a phone invite");
        auto parsed=LanInvite::parseSupportCredentials(id,password);
        require(parsed&&parsed->auth==LanAuth::supportPsk&&parsed->port==invite.port&&
                parsed->address==invite.address&&parsed->token==invite.token&&parsed->pin==std::array<char,64>{},
                "strict ID/password roundtrip");
        require(!LanInvite::parseSupportCredentials("Z"+id.substr(1),password)&&
                !LanInvite::parseSupportCredentials(id,"Z"+password.substr(1))&&
                !LanInvite::parseSupportCredentials(id+"0",password)&&
                !LanInvite::parseSupportCredentials(id,password.substr(1))&&
                !LanInvite::parseSupportCredentials("0000000000",password)&&
                !LanInvite::parseSupportCredentials("000000000!",password),"malformed, overflow and invalid endpoint reject");
        auto group=[](std::string text){
            for(auto& c:text)if(c>='A'&&c<='Z')c=static_cast<char>(c-'A'+'a');
            text.insert(5,"-");return text;
        };
        auto grouped=LanInvite::parseSupportCredentials(group(id),group(password));
        require(grouped&&grouped->token==invite.token&&grouped->port==invite.port,"copy/paste grouping and transcription");
        {
            auto bad=*parsed;bad.token[0]=bad.token[0]=='0'?'1':'0';
            LanClient client;require(!client.connectSupport(bad,"wrong password"),"wrong PSK rejected");
        }
        {
            // Deliberately present a legacy certificate client to this support
            // endpoint with the same secret. Neither TLS nor app fallback is allowed.
            auto phoneCredential=*parsed;phoneCredential.auth=LanAuth::phonePinned;phoneCredential.pin.fill('0');
            LanClient client;require(!client.connectPhone(phoneCredential,"wrong role"),"phone pinned role cannot enter PSK listener");
            require(!client.connectPinned(*parsed,"wrong API"),"typed support credential cannot enter pinned API");
        }
        invite=*parsed;
    }else{
        const auto link=phone?invite.phoneLink():invite.privateLink();
        auto parsed=phone?LanInvite::parsePhoneLink(link):LanInvite::parsePrivateLink(link);
        require(parsed&&parsed->auth==auth&&parsed->pin==invite.pin&&parsed->token==invite.token&&parsed->port==invite.port,"strict link roundtrip");
        require(phone?(!LanInvite::parsePrivateLink(link)&&invite.privateLink().empty()):(!LanInvite::parsePhoneLink(link)&&invite.phoneLink().empty()),"schemes and credential types never interchangeable");
        require(phone?!LanInvite::parsePhoneLink(link+"x"):!LanInvite::parsePrivateLink(link+"x"),"invalid suffix");
        require(!LanInvite::parsePrivateLink("arsonlink://8.8.8.8:1/v1#abc")&&!LanInvite::parsePhoneLink("arsonremote://8.8.8.8:1/v1#abc"),"public link rejected");
        {
            auto bad=invite;bad.pin[0]=bad.pin[0]=='0'?'1':'0';
            LanClient client;require(!connect(client,bad,"wrong pin"),"wrong certificate pin rejected");
        }
        {
            auto bad=invite;bad.token[0]=bad.token[0]=='0'?'1':'0';
            LanClient client;require(!connect(client,bad,"wrong token"),"wrong invitation rejected");
        }
        {
            // A legacy TLS certificate endpoint must never cause a support
            // client to send its secret or continue on certificate fallback.
            auto cross=invite;cross.auth=phone?LanAuth::pinnedInvite:LanAuth::phonePinned;
            LanClient client;
            require(!client.connectSupport(invite,"wrong API"),"typed pinned invite cannot enter PSK API");
            require(!(phone?client.connectPinned(cross,"wrong role"):client.connectPhone(cross,"wrong role")),
                "same pin/token cannot cross phone/legacy hello roles");
        }
    }
    std::atomic<bool> joined=false,approved=false,complete=false;
    std::thread helper([&]{
        LanClient client;require(connect(client,invite,"Local helper"),"authenticated invite");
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
    {
        LanClient stale;require(!connect(stale,invite,"duplicate helper"),"listener closed before owner consent");
    }
    require(!session->stopIfUnused(),"auto-retire cannot revoke authenticated incoming request");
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
    {
        LanClient stale;require(!connect(stale,invite,"expired helper"),"revoked credential cannot reconnect");
    }
    std::cout<<(pake?"ARSONLINK_SHORT_PASSPHRASE_PAKE_TYPED_CONSENT_REPLAY_REVOKE_PASS\n":support?"ARSONLINK_SUPPORT_PSK_DHE_ID_PASSWORD_CONSENT_TYPED_REPLAY_REVOKE_PASS\n":phone?"ARSONREMOTE_PHONE_TLS_PIN_ROLE_SEPARATION_LOOPBACK_PASS\n":"ARSONLINK_TLS_PIN_CONSENT_TYPED_LOOPBACK_REPLAY_REVOKE_PASS\n");
}
int main(){
    const auto fixture=LanInvite::parseSupportCredentials("60N00GM7WG","01081G81860W40J2GB1G6GW3RG");
    require(fixture&&fixture->address=="192.168.1.10"&&fixture->port==8080&&fixture->sessionId()=="60N00GM7WG"&&
        std::string(fixture->token.data(),fixture->token.size())=="0102030405060708090a0b0c0d0e0f10","canonical byte/bit packing vector");
    require(!LanInvite::parseSupportCredentials("081040G7WG","01081G81860W40J2GB1G6GW3RG"),"encoded public address rejected");
    exercise(LanAuth::pinnedInvite);exercise(LanAuth::supportPsk);exercise(LanAuth::phonePinned);
    // Independent fallback probe: even if the peer is a working certificate
    // TLS listener and the caller supplied the same secret, support requires
    // an external PSK-DHE session and never sends a legacy hello or token.
    {
        auto old=LanSession::start("127.0.0.1");LanInvite inv;
        require(old&&waitFor([&]{return old->invite(inv);}),"certificate fallback fixture");
        inv.auth=LanAuth::supportPsk;
        LanClient client;require(!client.connectSupport(inv,"forged role"),"PSK client refuses negotiated certificate session");
        require(old->phase()==LanPhase::inviting&&!old->active(),"no legacy authorization after failed support");
        old->stop();require(waitFor([&]{return old->done();}),"fallback fixture closed");
    }
    {
        auto limited=LanSession::startSupport("127.0.0.1");LanInvite inv;
        require(limited&&waitFor([&]{return limited->invite(inv);}),"bounded attempts fixture");
        auto wrong=inv;wrong.token[0]=wrong.token[0]=='0'?'1':'0';
        for(int i=0;i<4;++i){LanClient client;require(!client.connectSupport(wrong,"wrong password"),"invalid PSK attempt denied");}
        require(waitFor([&]{return limited->done();})&&!limited->active(),"bounded attempt budget consumes invitation");
        LanClient stale;require(!stale.connectSupport(inv,"stale credential"),"correct password cannot revive exhausted invitation");
    }
    std::cout<<"ARSONLINK_SUPPORT_NO_CERT_FALLBACK_AND_BOUNDED_ATTEMPTS_PASS\n";
    if(LanSession::shortSupportAvailable()){
        require(!LanSession::startShortSupport("127.0.0.1","12345")&&!LanSession::startShortSupport("127.0.0.1","123456789"),"invalid edit cannot start");
        exercise(LanAuth::supportPake);
        {
            auto old=LanSession::start("127.0.0.1");LanInvite inv;
            require(old&&waitFor([&]{return old->invite(inv);}),"certificate endpoint fallback fixture");
            inv.auth=LanAuth::supportPake;inv.shortCode="12345678";
            LanClient client;require(!client.connectShortSupport(inv,"fake PAKE"),"certificate-only server cannot complete PAKE");
            require(!old->active(),"legacy server no consent");
            old->stop();require(waitFor([&]{return old->done();}),"legacy closed");
        }
        {
            auto prev=LanSession::startShortSupport("127.0.0.1");LanInvite old;
            require(prev&&waitFor([&]{return prev->invite(old);})&&old.password().size()==8&&LanInvite::validShortPassword(old.password()),
                "default generated eight digit password");
            require(prev->stopIfUnused()&&!prev->stopIfUnused(),"one-time unused retirement claim");
            require(waitFor([&]{return prev->done();}),"retired listener fully closed before rotation");
            const std::string newCode=old.password()=="007123"?"007124":"007123";
            auto rotated=LanSession::startShortSupport("127.0.0.1",newCode,old.port);LanInvite fresh;
            require(rotated&&waitFor([&]{return rotated->invite(fresh);}),"rotated invitation");
            require(fresh.sessionId()==old.sessionId()&&fresh.port==old.port&&fresh.password()==newCode,
                "released local port stably reused with actual new user code");
            {
                LanClient stale;require(!stale.connectShortSupport(old,"old helper"),"old short password no longer authorizes");
            }
            {
                LanClient valid;require(valid.connectShortSupport(fresh,"new helper"),"new short password works");
                require(!rotated->stopIfUnused(),"incoming claim wins retirement");
                rotated->decline();require(!valid.awaitApproval(),"owner decline terminal");
            }
            require(waitFor([&]{return rotated->done();}),"rotated listener terminal");
        }
        {
            auto limited=LanSession::startShortSupport("127.0.0.1","123456");LanInvite inv;
            require(limited&&waitFor([&]{return limited->invite(inv);}),"PAKE bounded attempts ready");
            auto wrong=inv;wrong.shortCode="123457";
            for(int i=0;i<4;++i){LanClient client;require(!client.connectShortSupport(wrong,"wrong short code"),"PAKE bad guess denied");}
            require(waitFor([&]{return limited->done();})&&!limited->active(),"bounded online PAKE guesses consume invitation");
            LanClient valid;require(!valid.connectShortSupport(inv,"exhausted invite"),"correct code cannot revive exhausted PAKE invite");
        }
#if defined(ARMIX_ARSONLINK_PAKE)
        {
            // Simulated terminating TLS relay: distinct exporter material
            // with the same user code produces different SPAKE2 shared keys.
            SupportPake owner(true,"60N00GM7WG"),helper(false,"60N00GM7WG");
            std::array<unsigned char,39> ownerPassword{},helperPassword{};
            ownerPassword[0]=helperPassword[0]=6;
            for(std::size_t i=0;i<6;++i)ownerPassword[1+i]=helperPassword[1+i]=static_cast<unsigned char>('1'+i);
            ownerPassword[7]=1;helperPassword[7]=2;
            SupportPake::Message a{},b{};SupportPake::Key ka{},kb{};
            require(owner.generate(ownerPassword,a)&&helper.generate(helperPassword,b)&&owner.complete(b,ka)&&helper.complete(a,kb)&&ka!=kb,
                    "separate TLS exporter breaks relayed SPAKE2 exchange");
        }
#endif
        std::cout<<"ARSONLINK_SHORT_PAKE_ROTATE_STABLE_ID_BOUNDED_GUESSES_EXPORTER_BINDING_PASS\n";
    }else require(!LanSession::startShortSupport("127.0.0.1","123456"),"no short password fallback when dependency absent");
}
