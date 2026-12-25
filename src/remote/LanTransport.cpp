// SPDX-License-Identifier: AGPL-3.0-only
#include "LanTransport.h"
#if defined(ARMIX_ARSONLINK_PAKE)
 #include "RemoteSupportPake.h"
 #include <openssl/hmac.h>
#endif
#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <winsock2.h>
 #include <ws2tcpip.h>
#else
 #include <arpa/inet.h>
 #include <fcntl.h>
 #include <pthread.h>
 #include <signal.h>
 #include <sys/socket.h>
 #include <unistd.h>
#endif
#include <openssl/ssl.h>
#include <openssl/rand.h>
#include <openssl/crypto.h>
#include <openssl/x509.h>
#include <openssl/evp.h>
#include <openssl/err.h>
#include <algorithm>
#include <chrono>
#include <charconv>
#include <cerrno>
#include <climits>
#include <cstring>
#include <thread>

namespace armix::remote {
namespace {
using Clock=std::chrono::steady_clock;
using namespace std::chrono_literals;
using Deadline=Clock::time_point;
#if defined(_WIN32)
using Socket=SOCKET;
constexpr Socket invalidSocket=INVALID_SOCKET;
void closeSocket(Socket s){closesocket(s);}
bool wouldBlock(){const auto e=WSAGetLastError();return e==WSAEWOULDBLOCK||e==WSAEINPROGRESS;}
struct Network {WSADATA data{};bool ready=WSAStartup(MAKEWORD(2,2),&data)==0;
    ~Network(){if(ready)WSACleanup();}};
bool nonblocking(Socket s){u_long yes=1;return ioctlsocket(s,FIONBIO,&yes)==0;}
#else
using Socket=int;
constexpr Socket invalidSocket=-1;
void closeSocket(Socket s){::close(s);}
bool wouldBlock(){return errno==EAGAIN||errno==EWOULDBLOCK||errno==EINPROGRESS;}
struct Network {
    bool ready=false;
    // SSL can encounter a peer-reset during write. Block SIGPIPE only on
    // the dedicated network worker; never alter the mixer process handler.
    Network(){sigset_t set;sigemptyset(&set);sigaddset(&set,SIGPIPE);
        ready=pthread_sigmask(SIG_BLOCK,&set,nullptr)==0;}
};
bool nonblocking(Socket s){const int flags=fcntl(s,F_GETFL,0);return flags>=0&&fcntl(s,F_SETFL,flags|O_NONBLOCK)==0;}
#endif
struct Sock {
    Socket value=invalidSocket;
    Sock()=default;
    explicit Sock(Socket s):value(s){}
    Sock(const Sock&)=delete;
    Sock& operator=(const Sock&)=delete;
    Sock(Sock&& o)noexcept:value(o.value){o.value=invalidSocket;}
    Sock& operator=(Sock&& o)noexcept {if(this!=&o){reset();value=o.value;o.value=invalidSocket;}return *this;}
    ~Sock(){reset();}
    void reset(){if(value!=invalidSocket){closeSocket(value);value=invalidSocket;}}
    explicit operator bool()const noexcept{return value!=invalidSocket;}
};
template<class T,void(*Free)(T*)>
using Handle=std::unique_ptr<T,decltype(Free)>;
using Context=Handle<SSL_CTX,SSL_CTX_free>;
using Tls=Handle<SSL,SSL_free>;
using Key=Handle<EVP_PKEY,EVP_PKEY_free>;
using Cert=Handle<X509,X509_free>;
constexpr std::string_view ackWait="WAIT",ackYes="OK",ackNo="DENY";
bool stopped(const std::atomic<bool>* stop){return stop&&stop->load(std::memory_order_acquire);}
bool until(Deadline end,const std::atomic<bool>* stop){return !stopped(stop)&&Clock::now()<end;}
bool pollReady(Socket sock,bool writing,Deadline end,const std::atomic<bool>* stop) {
#if !defined(_WIN32)
    if(sock<0||sock>=FD_SETSIZE)return false;
#endif
    while(until(end,stop)){
        fd_set rf,wf;FD_ZERO(&rf);FD_ZERO(&wf);
        if(writing)FD_SET(sock,&wf);else FD_SET(sock,&rf);
        timeval tv{0,20000};
#if defined(_WIN32)
        const int n=select(0,&rf,&wf,nullptr,&tv);
#else
        const int n=select(sock+1,&rf,&wf,nullptr,&tv);
#endif
        if(n>0)return !stopped(stop);
        if(n<0)return false;
    }
    return false;
}
template<class Action>
bool tlsAction(SSL* ssl,Socket sock,Action fn,Deadline end,const std::atomic<bool>* stop){
    while(until(end,stop)){
        ERR_clear_error();
        const int n=fn();
        if(n==1)return true;
        const int err=SSL_get_error(ssl,n);
        if((err!=SSL_ERROR_WANT_READ&&err!=SSL_ERROR_WANT_WRITE)||
           !pollReady(sock,err==SSL_ERROR_WANT_WRITE,end,stop))return false;
    }
    return false;
}
bool transfer(SSL* ssl,Socket sock,char* data,std::size_t size,bool write,
              Deadline end,const std::atomic<bool>* stop){
    std::size_t offset=0;
    while(offset<size&&until(end,stop)){
        const auto remaining=static_cast<int>(size-offset);
        ERR_clear_error();
        const int n=write?SSL_write(ssl,data+offset,remaining):SSL_read(ssl,data+offset,remaining);
        if(n>0){offset+=static_cast<std::size_t>(n);continue;}
        const int err=SSL_get_error(ssl,n);
        if((err!=SSL_ERROR_WANT_READ&&err!=SSL_ERROR_WANT_WRITE)||
           !pollReady(sock,err==SSL_ERROR_WANT_WRITE,end,stop))return false;
    }
    return offset==size&&!stopped(stop);
}
bool sendFrame(SSL* ssl,Socket sock,const LanFrame& data,Deadline end,const std::atomic<bool>* stop=nullptr){
    if(!data.size||data.size>data.bytes.size())return false;
    std::array<char,4> prefix{};
    for(unsigned i=0;i<4;++i)prefix[i]=static_cast<char>((data.size>>(24-8*i))&255u);
    return transfer(ssl,sock,prefix.data(),prefix.size(),true,end,stop)&&
           transfer(ssl,sock,const_cast<char*>(data.bytes.data()),data.size,true,end,stop); // write path is read-only
}
bool receiveFrame(SSL* ssl,Socket sock,LanFrame& out,Deadline end,const std::atomic<bool>* stop=nullptr){
    std::array<char,4> prefix{};
    if(!transfer(ssl,sock,prefix.data(),prefix.size(),false,end,stop))return false;
    std::uint32_t n=0;for(char c:prefix)n=(n<<8)|static_cast<unsigned char>(c);
    // Reject oversized/malformed frames before reading/allocating the body.
    if(!n||n>out.bytes.size())return false;
    if(!transfer(ssl,sock,out.bytes.data(),n,false,end,stop))return false;
    out.size=n;return true;
}
bool sendText(SSL* ssl,Socket sock,std::string_view text,Deadline end,const std::atomic<bool>* stop=nullptr){
    LanFrame frame;return LanFrame::make(text,frame)&&sendFrame(ssl,sock,frame,end,stop);
}
bool attach(SSL* ssl,Socket sock){
    // OpenSSL socket BIO takes int on Windows as well. Do not truncate an
    // unrepresentable WinSock handle.
    return sock!=invalidSocket&&static_cast<std::uint64_t>(sock)<=INT_MAX&&
        SSL_set_fd(ssl,static_cast<int>(sock))==1;
}
template<std::size_t N>
void hex(const unsigned char* bytes,std::array<char,N>& out){
    static constexpr char digits[]="0123456789abcdef";
    for(std::size_t i=0;i<N/2;++i){
        out[2*i]=digits[bytes[i]>>4];out[2*i+1]=digits[bytes[i]&15];
    }
}
bool validHex(std::string_view text){
    return std::all_of(text.begin(),text.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});
}
// Encode big-endian bit strings with two leading zero bits (48 -> 10, 128 -> 26).
// Decode supports ordinary Crockford transcription aliases and optional grouping
// whitespace. Reject out-of-range leading digits and excess symbols, not truncate.
constexpr std::string_view crockford="0123456789ABCDEFGHJKMNPQRSTVWXYZ";
template<std::size_t N> std::string base32(const std::array<unsigned char,N>& bytes){
    constexpr std::size_t count=(N*8+4)/5, pad=count*5-N*8;
    std::string result(count,'0');
    for(std::size_t i=0;i<count;++i){
        unsigned digit=0;
        for(std::size_t j=0;j<5;++j){
            const auto pos=i*5+j;digit<<=1;
            if(pos>=pad){const auto bit=pos-pad;digit|=(bytes[bit/8]>>(7-bit%8))&1u;}
        }
        result[i]=crockford[digit];
    }
    return result;
}
template<std::size_t N> bool decode32(std::string_view text,std::array<unsigned char,N>& out){
    constexpr std::size_t count=(N*8+4)/5, pad=count*5-N*8;
    if(text.size()>count*2)return false;
    out.fill(0);std::size_t i=0;
    for(char ch:text){
        if(ch=='-'||ch==' '||ch=='\t'||ch=='\n'||ch=='\r')continue;
        if(ch>='a'&&ch<='z')ch=static_cast<char>(ch-'a'+'A');
        if(ch=='O')ch='0';
        if(ch=='I'||ch=='L')ch='1';
        const auto d=crockford.find(ch);
        if(i>=count||d==crockford.npos||(i==0&&d>=(1u<<(5-pad))))return false;
        for(std::size_t j=0;j<5;++j){
            const auto pos=i*5+j;
            if(pos>=pad){const auto bit=pos-pad;out[bit/8]|=static_cast<unsigned char>(((d>>(4-j))&1u)<<(7-bit%8));}
        }
        ++i;
    }
    return i==count;
}
bool unhexToken(const std::array<char,32>& token,std::array<unsigned char,16>& raw){
    if(!validHex({token.data(),token.size()}))return false;
    auto digit=[](char c){return c<='9'?c-'0':c-'a'+10;};
    for(std::size_t i=0;i<raw.size();++i)raw[i]=static_cast<unsigned char>((digit(token[2*i])<<4)|digit(token[2*i+1]));
    return true;
}
struct PskMaterial {
    std::string identity;
    std::array<unsigned char,16> key{};
    ~PskMaterial(){OPENSSL_cleanse(key.data(),key.size());}
    bool from(const LanInvite& invite){
        if(invite.auth!=LanAuth::supportPsk||!unhexToken(invite.token,key))return false;
        const auto id=invite.sessionId();
        if(id.empty())return false;
        // Dedicated per-invitation random PSK never shared with pinned/phone roles.
        identity="ArSonLink/friend-support/psk-dhe/v1/"+id;
        return true;
    }
};
SSL_SESSION* externalSession(SSL* ssl,const PskMaterial& material){
    // External PSK session object is owned by libssl after callback success,
    // not a cached resumption ticket. AES-128-GCM uses SHA-256 for binders.
    const unsigned char cipherId[]={0x13,0x01};
    const auto* cipher=SSL_CIPHER_find(ssl,cipherId);
    auto* session=SSL_SESSION_new();
    if(!cipher||!session||SSL_SESSION_set_protocol_version(session,TLS1_3_VERSION)!=1||
       SSL_SESSION_set_cipher(session,cipher)!=1||
       SSL_SESSION_set1_master_key(session,material.key.data(),material.key.size())!=1||
       SSL_SESSION_set_max_early_data(session,0)!=1){
        SSL_SESSION_free(session);return nullptr;
    }
    return session;
}
int offerSupportPsk(SSL* ssl,const EVP_MD* md,const unsigned char** id,std::size_t* idLen,SSL_SESSION** session){
    const auto* material=static_cast<const PskMaterial*>(SSL_get_app_data(ssl));
    if(!material||(md&&EVP_MD_get_type(md)!=NID_sha256))return 0;
    *session=externalSession(ssl,*material);if(!*session)return 0;
    *id=reinterpret_cast<const unsigned char*>(material->identity.data());
    *idLen=material->identity.size();return 1;
}
int findSupportPsk(SSL* ssl,const unsigned char* id,std::size_t idLen,SSL_SESSION** session){
    const auto* material=static_cast<const PskMaterial*>(SSL_get_app_data(ssl));
    // Returning failure for another role/ID rules out certificate fallback.
    if(!material||idLen!=material->identity.size()||
       CRYPTO_memcmp(id,material->identity.data(),idLen)!=0)return 0;
    *session=externalSession(ssl,*material);return *session?1:0;
}
bool configuredSupport(SSL_CTX* ctx,bool server){
    if(SSL_CTX_set_ciphersuites(ctx,"TLS_AES_128_GCM_SHA256")!=1||
       SSL_CTX_set_max_early_data(ctx,0)!=1||SSL_CTX_set_recv_max_early_data(ctx,0)!=1)return false;
    // Explicitly forbid PSK-only key exchange. The peer must negotiate an
    // ephemeral group with the strong pre-shared key. No cert is provisioned.
    SSL_CTX_clear_options(ctx,SSL_OP_ALLOW_NO_DHE_KEX);
    SSL_CTX_set_session_cache_mode(ctx,SSL_SESS_CACHE_OFF);
    if(server)SSL_CTX_set_psk_find_session_callback(ctx,findSupportPsk);
    else SSL_CTX_set_psk_use_session_callback(ctx,offerSupportPsk);
    return true;
}
bool supportAuthenticated(SSL* ssl){
    return SSL_version(ssl)==TLS1_3_VERSION&&SSL_session_reused(ssl)==1&&
        SSL_get_negotiated_group(ssl)>0&&SSL_get_early_data_status(ssl)==SSL_EARLY_DATA_NOT_SENT;
}
#if defined(ARMIX_ARSONLINK_PAKE)
template<class Arr> struct ClearOnExit{
    Arr& arr;
    ~ClearOnExit(){OPENSSL_cleanse(arr.data(),arr.size());}
};
constexpr std::string_view pakeHello="SUPPORT/PAKE/1\t";
bool configuredShortSupport(SSL_CTX* ctx){
    SSL_CTX_clear_options(ctx,SSL_OP_ALLOW_NO_DHE_KEX);
    SSL_CTX_set_session_cache_mode(ctx,SSL_SESS_CACHE_OFF);
    return SSL_CTX_set_max_early_data(ctx,0)==1&&SSL_CTX_set_recv_max_early_data(ctx,0)==1;
}
bool shortTlsChannel(SSL* ssl){
    // The ephemeral certificate establishes encryption only; it never
    // authenticates either party. Require fresh TLS 1.3 with ephemeral group.
    return SSL_version(ssl)==TLS1_3_VERSION&&SSL_session_reused(ssl)==0&&
        SSL_get_negotiated_group(ssl)>0&&SSL_get_early_data_status(ssl)==SSL_EARLY_DATA_NOT_SENT;
}
template<class Arr> bool sendBytes(SSL* ssl,Socket sock,const Arr& bytes,Deadline end,const std::atomic<bool>* stop){
    return sendText(ssl,sock,{reinterpret_cast<const char*>(bytes.data()),bytes.size()},end,stop);
}
template<class Arr> bool receiveBytes(SSL* ssl,Socket sock,Arr& bytes,Deadline end,const std::atomic<bool>* stop){
    LanFrame f;
    if(!receiveFrame(ssl,sock,f,end,stop)||f.size!=bytes.size())return false;
    std::memcpy(bytes.data(),f.bytes.data(),bytes.size());return true;
}
bool confirmPake(SSL* ssl,Socket sock,const LanInvite& invite,bool owner,Deadline end,const std::atomic<bool>* stop){
    // Android ADB provides the deployed SPAKE2 channel-binding model:
    // password plus RFC 8446 TLS exporter prevents a terminating TLS relay
    // from forwarding a valid PAKE proof across distinct TLS channels.
    if(invite.auth!=LanAuth::supportPake||!LanInvite::validShortPassword(invite.shortCode)||!shortTlsChannel(ssl))return false;
    const auto id=invite.sessionId();
    if(id.size()!=10)return false;
    constexpr std::string_view exporterLabel="EXPORTER-ArSonLink-friend-support-pake-v1";
    std::array<unsigned char,32> exporter{};
    ClearOnExit clearExporter{exporter};
    if(SSL_export_keying_material(ssl,exporter.data(),exporter.size(),exporterLabel.data(),exporterLabel.size(),
          reinterpret_cast<const unsigned char*>(id.data()),id.size(),1)!=1)return false;
    // Explicit password length + digits + exporter. Right hand segment is
    // fixed-size binary; no ambiguity even with a leading zero in the code.
    std::array<unsigned char,41> boundPassword{};
    ClearOnExit clearPassword{boundPassword};
    boundPassword[0]=static_cast<unsigned char>(invite.shortCode.size());
    std::copy(invite.shortCode.begin(),invite.shortCode.end(),boundPassword.begin()+1);
    std::copy(exporter.begin(),exporter.end(),boundPassword.begin()+1+invite.shortCode.size());
    SupportPake pake(owner,id);
    SupportPake::Message self{},peer{};
    SupportPake::Key shared{};
    ClearOnExit clearShared{shared};
    if(!pake.generate({boundPassword.data(),1+invite.shortCode.size()+exporter.size()},self))return false;
    // Helper sends first; owner responds once. No arbitrary pre-auth frames.
    if(owner){if(!receiveBytes(ssl,sock,peer,end,stop)||!sendBytes(ssl,sock,self,end,stop))return false;}
    else if(!sendBytes(ssl,sock,self,end,stop)||!receiveBytes(ssl,sock,peer,end,stop))return false;
    if(!pake.complete(peer,shared))return false;
    // Directional key confirmation using the library's full shared secret
    // and HMAC-SHA256 over the two messages, same exporter and session ID.
    // Distinct role bytes prevent reflecting the helper's proof as owner's.
    constexpr std::string_view domain="ArSonLink/friend-support/pake-confirm/v1";
    std::array<unsigned char,domain.size()+1+10+32+32+32> transcript{};
    auto pos=std::copy(domain.begin(),domain.end(),transcript.begin());
    auto role=pos++;
    pos=std::copy(id.begin(),id.end(),pos);
    pos=std::copy(exporter.begin(),exporter.end(),pos);
    const auto& helperMessage=owner?peer:self;const auto& ownerMessage=owner?self:peer;
    pos=std::copy(helperMessage.begin(),helperMessage.end(),pos);
    std::copy(ownerMessage.begin(),ownerMessage.end(),pos);
    auto proof=[&](bool ofOwner,std::array<unsigned char,32>& out){
        *role=ofOwner?1:2;
        unsigned len=0;
        return HMAC(EVP_sha256(),shared.data(),static_cast<int>(shared.size()),transcript.data(),transcript.size(),
                    out.data(),&len)!=nullptr&&len==out.size();
    };
    std::array<unsigned char,32> ours{},expected{},received{};
    ClearOnExit co{ours};ClearOnExit ce{expected};ClearOnExit cr{received};
    if(!proof(owner,ours)||!proof(!owner,expected))return false;
    auto verifyPeer=[&]{return receiveBytes(ssl,sock,received,end,stop)&&
        CRYPTO_memcmp(received.data(),expected.data(),expected.size())==0;};
    if(owner)return verifyPeer()&&sendBytes(ssl,sock,ours,end,stop);
    return sendBytes(ssl,sock,ours,end,stop)&&verifyPeer();
}
bool generateShortPassword(std::string& result){
    // Rejection sampling avoids modulo bias. Uniform decimal 00000000..99999999.
    constexpr std::uint32_t modulus=100000000u;
    constexpr std::uint64_t range=std::uint64_t{1}<<32, limit=range-range%modulus;
    std::uint32_t number=0;
    for(unsigned attempt=0;attempt<64;++attempt){
        if(RAND_priv_bytes(reinterpret_cast<unsigned char*>(&number),sizeof(number))!=1)break;
        if(number<limit){
            number%=modulus;
            result.assign(8,'0');
            for(auto i=result.rbegin();i!=result.rend();++i){*i=static_cast<char>('0'+number%10);number/=10;}
            OPENSSL_cleanse(&number,sizeof(number));return true;
        }
    }
    OPENSSL_cleanse(&number,sizeof(number));return false;
}
#else
constexpr std::string_view pakeHello="SUPPORT/PAKE/1\t";
bool configuredShortSupport(SSL_CTX*){return false;}
bool generateShortPassword(std::string&){return false;}
bool confirmPake(SSL*,Socket,const LanInvite&,bool,Deadline,const std::atomic<bool>*){return false;}
#endif
bool certificatePin(X509* cert,std::array<char,64>& out){
    unsigned char digest[EVP_MAX_MD_SIZE];unsigned n=0;
    if(!cert||X509_digest(cert,EVP_sha256(),digest,&n)!=1||n!=32)return false;
    hex(digest,out);return true;
}
Context createContext(bool server){
    Context ctx(SSL_CTX_new(server?TLS_server_method():TLS_client_method()),SSL_CTX_free);
    if(!ctx||SSL_CTX_set_min_proto_version(ctx.get(),TLS1_3_VERSION)!=1||
       SSL_CTX_set_max_proto_version(ctx.get(),TLS1_3_VERSION)!=1)return {nullptr,SSL_CTX_free};
    SSL_CTX_set_options(ctx.get(),SSL_OP_NO_COMPRESSION|SSL_OP_NO_RENEGOTIATION);
    if(server){
        SSL_CTX_set_session_cache_mode(ctx.get(),SSL_SESS_CACHE_OFF);
        if(SSL_CTX_set_num_tickets(ctx.get(),0)!=1)return {nullptr,SSL_CTX_free};
    }
    return ctx;
}
bool randomToken(LanInvite& invite){
    unsigned char token[16]{};
    const bool ok=RAND_bytes(token,sizeof(token))==1;
    if(ok)hex(token,invite.token);
    OPENSSL_cleanse(token,sizeof(token));return ok;
}
bool ephemeralIdentity(SSL_CTX* ctx,LanInvite& invite,bool pinned=true){
    Key key(EVP_PKEY_Q_keygen(nullptr,nullptr,"EC","prime256v1"),EVP_PKEY_free);
    Cert cert(X509_new(),X509_free);
    if(!key||!cert||(pinned&&!randomToken(invite)))return false;
    auto* name=X509_get_subject_name(cert.get());
    if(X509_set_version(cert.get(),2)!=1||ASN1_INTEGER_set(X509_get_serialNumber(cert.get()),1)!=1||
       !X509_gmtime_adj(X509_getm_notBefore(cert.get()),-60)||
       !X509_gmtime_adj(X509_getm_notAfter(cert.get()),86400)||
       !name||X509_NAME_add_entry_by_txt(name,"CN",MBSTRING_ASC,
       reinterpret_cast<const unsigned char*>("ArSonLink invitation"),-1,-1,0)!=1||
       X509_set_issuer_name(cert.get(),name)!=1||X509_set_pubkey(cert.get(),key.get())!=1||
       X509_sign(cert.get(),key.get(),EVP_sha256())<=0)return false;
    return SSL_CTX_use_certificate(ctx,cert.get())==1&&
        SSL_CTX_use_PrivateKey(ctx,key.get())==1&&SSL_CTX_check_private_key(ctx)==1&&
        (!pinned||certificatePin(cert.get(),invite.pin));
}
bool safeName(std::string_view name){
    return !name.empty()&&name.size()<=64&&
        std::all_of(name.begin(),name.end(),[](unsigned char c){return c>=32&&c<127;});
}
bool endpoint(std::string_view text,std::uint16_t port,sockaddr_in& a)noexcept{
    if(!privateIpv4(text))return false;
    std::array<char,16> ip{};std::copy(text.begin(),text.end(),ip.begin());
    a={};a.sin_family=AF_INET;a.sin_port=htons(port);
    return inet_pton(AF_INET,ip.data(),&a.sin_addr)==1;
}
Sock listenerAt(std::string_view address,std::uint16_t requested,std::uint16_t& port){
    sockaddr_in a{};if(!endpoint(address,requested,a))return Sock{};
    Sock sock(::socket(AF_INET,SOCK_STREAM,IPPROTO_TCP));
    if(!sock||!nonblocking(sock.value)||
       bind(sock.value,reinterpret_cast<sockaddr*>(&a),sizeof(a))!=0||
       listen(sock.value,1)!=0)return Sock{};
#if defined(_WIN32)
    int n=sizeof(a);
#else
    socklen_t n=sizeof(a);
#endif
    if(getsockname(sock.value,reinterpret_cast<sockaddr*>(&a),&n)!=0)return Sock{};
    port=ntohs(a.sin_port);return sock;
}
Sock listener(std::string_view address,std::uint16_t& port){
    const auto preferred=port;
    // For rotation, try the exact released endpoint without unsafe port-sharing
    // socket options. If unavailable, publish the actual fresh ID honestly.
    if(preferred){auto sock=listenerAt(address,preferred,port);if(sock)return sock;}
    return listenerAt(address,0,port);
}
Sock connectSocket(std::string_view address,std::uint16_t port,Deadline end,const std::atomic<bool>* stop){
    sockaddr_in a{};if(!port||!endpoint(address,port,a))return Sock{};
    Sock sock(::socket(AF_INET,SOCK_STREAM,IPPROTO_TCP));
    if(!sock||!nonblocking(sock.value))return Sock{};
    if(connect(sock.value,reinterpret_cast<sockaddr*>(&a),sizeof(a))!=0){
        if(!wouldBlock()||!pollReady(sock.value,true,end,stop))return Sock{};
        int err=0;
#if defined(_WIN32)
        int n=sizeof(err);
#else
        socklen_t n=sizeof(err);
#endif
        if(getsockopt(sock.value,SOL_SOCKET,SO_ERROR,reinterpret_cast<char*>(&err),&n)!=0||err)return Sock{};
    }
    return sock;
}
}
bool privateIpv4(std::string_view text)noexcept{
    // Strict dotted decimal: explicit loopback or RFC1918 LAN address only.
    // No hostname resolution, wildcard, public listener or UPnP.
    if(text.empty()||text.size()>15)return false;
    std::array<unsigned,4> octets{};unsigned count=0,n=0,digits=0;
    for(char c:text){
        if(c=='.'){
            if(!digits||count>=3)return false;
            octets[count++]=n;n=0;digits=0;
        }else{
            if(c<'0'||c>'9'||digits>=3||(digits&&n==0))return false;
            n=n*10+static_cast<unsigned>(c-'0');++digits;if(n>255)return false;
        }
    }
    if(count!=3||!digits)return false;
    octets[3]=n;
    return octets[0]==127||octets[0]==10||
        (octets[0]==172&&octets[1]>=16&&octets[1]<=31)||
        (octets[0]==192&&octets[1]==168);
}
bool LanFrame::make(std::string_view s,LanFrame& out)noexcept{
    if(s.empty()||s.size()>out.bytes.size())return false;
    std::copy(s.begin(),s.end(),out.bytes.begin());out.size=static_cast<std::uint32_t>(s.size());return true;
}
namespace {
std::string pinnedLink(const LanInvite& invite,LanAuth expected,std::string_view scheme){
    if(invite.auth!=expected||!privateIpv4(invite.address)||!invite.port||
       !validHex({invite.pin.data(),invite.pin.size()})||!validHex({invite.token.data(),invite.token.size()}))return {};
    return std::string(scheme)+invite.address+":"+std::to_string(invite.port)+"/v1#"+
        std::string(invite.pin.data(),invite.pin.size())+":"+std::string(invite.token.data(),invite.token.size());
}
std::optional<LanInvite> parsePinnedLink(std::string_view text,LanAuth role,std::string_view prefix){
    constexpr std::string_view separator="/v1#";
    if(!text.starts_with(prefix)||text.size()>prefix.size()+15+1+5+separator.size()+64+1+32)return {};
    text.remove_prefix(prefix.size());
    const auto colon=text.find(':');const auto sep=text.find(separator);
    if(colon==text.npos||sep==text.npos||colon>=sep)return {};
    const auto ip=text.substr(0,colon);const auto portText=text.substr(colon+1,sep-colon-1);
    unsigned port=0;const auto result=std::from_chars(portText.data(),portText.data()+portText.size(),port);
    if(!privateIpv4(ip)||portText.empty()||portText.size()>5||result.ec!=std::errc{}||
       result.ptr!=portText.data()+portText.size()||!port||port>65535)return {};
    const auto credentials=text.substr(sep+separator.size());
    if(credentials.size()!=97||credentials[64]!=':'||
       !validHex(credentials.substr(0,64))||!validHex(credentials.substr(65)))return {};
    LanInvite out;out.auth=role;out.address=ip;out.port=static_cast<std::uint16_t>(port);
    std::copy_n(credentials.begin(),64,out.pin.begin());
    std::copy_n(credentials.begin()+65,32,out.token.begin());return out;
}
constexpr std::string_view phoneHello="PHONE/1\n";
}
std::string LanInvite::privateLink()const{
    return pinnedLink(*this,LanAuth::pinnedInvite,"arsonlink://");
}
std::optional<LanInvite> LanInvite::parsePrivateLink(std::string_view text){
    return parsePinnedLink(text,LanAuth::pinnedInvite,"arsonlink://");
}
std::string LanInvite::phoneLink()const{
    return pinnedLink(*this,LanAuth::phonePinned,"arsonremote://");
}
std::optional<LanInvite> LanInvite::parsePhoneLink(std::string_view text){
    return parsePinnedLink(text,LanAuth::phonePinned,"arsonremote://");
}
std::string LanInvite::sessionId()const{
    if((auth!=LanAuth::supportPsk&&auth!=LanAuth::supportPake)||!privateIpv4(address)||!port)return {};
    sockaddr_in a{};
    if(!endpoint(address,port,a))return {};
    const auto ip=ntohl(a.sin_addr.s_addr);
    std::array<unsigned char,6> bytes{};
    for(unsigned i=0;i<4;++i)bytes[i]=static_cast<unsigned char>(ip>>(24-8*i));
    bytes[4]=static_cast<unsigned char>(port>>8);bytes[5]=static_cast<unsigned char>(port);
    return base32(bytes);
}
std::string LanInvite::password()const{
    if(sessionId().empty())return {};
    if(auth==LanAuth::supportPake)return validShortPassword(shortCode)?shortCode:std::string{};
    if(auth!=LanAuth::supportPsk)return {};
    std::array<unsigned char,16> raw{};
    if(!unhexToken(token,raw))return {};
    auto result=base32(raw);OPENSSL_cleanse(raw.data(),raw.size());return result;
}
std::optional<LanInvite> LanInvite::parseSupportCredentials(std::string_view id,std::string_view password){
    std::array<unsigned char,6> endpointBytes{};
    if(!decode32(id,endpointBytes))return {};
    LanInvite out;out.auth=LanAuth::supportPsk;
    out.address=std::to_string(endpointBytes[0])+"."+std::to_string(endpointBytes[1])+"."+
        std::to_string(endpointBytes[2])+"."+std::to_string(endpointBytes[3]);
    out.port=static_cast<std::uint16_t>((unsigned(endpointBytes[4])<<8)|endpointBytes[5]);
    if(!privateIpv4(out.address)||!out.port)return {};
    std::array<unsigned char,16> secret{};
    const bool ok=decode32(password,secret);
    if(ok)hex(secret.data(),out.token);
    OPENSSL_cleanse(secret.data(),secret.size());
    if(!ok)return {};
    return out;
}
bool LanInvite::validShortPassword(std::string_view code)noexcept{
    return code.size()>=6&&code.size()<=8&&std::all_of(code.begin(),code.end(),[](char ch){return ch>='0'&&ch<='9';});
}
std::optional<LanInvite> LanInvite::parseShortSupportCredentials(std::string_view id,std::string_view password){
    if(!validShortPassword(password))return {};
    std::array<unsigned char,6> endpointBytes{};
    if(!decode32(id,endpointBytes))return {};
    LanInvite out;out.auth=LanAuth::supportPake;
    out.address=std::to_string(endpointBytes[0])+"."+std::to_string(endpointBytes[1])+"."+
        std::to_string(endpointBytes[2])+"."+std::to_string(endpointBytes[3]);
    out.port=static_cast<std::uint16_t>((unsigned(endpointBytes[4])<<8)|endpointBytes[5]);
    if(!privateIpv4(out.address)||!out.port)return {};
    out.shortCode=password;return out;
}
std::shared_ptr<LanSession> LanSession::start(std::string address){
    return startMode(std::move(address),LanAuth::pinnedInvite);
}
std::shared_ptr<LanSession> LanSession::startSupport(std::string address){
    return startMode(std::move(address),LanAuth::supportPsk);
}
std::shared_ptr<LanSession> LanSession::startPhone(std::string address){
    return startMode(std::move(address),LanAuth::phonePinned);
}
bool LanSession::shortSupportAvailable()noexcept{
#if defined(ARMIX_ARSONLINK_PAKE)
    return true;
#else
    return false;
#endif
}
std::shared_ptr<LanSession> LanSession::startShortSupport(std::string address,std::string password,std::uint16_t preferredPort){
    if(!shortSupportAvailable()||(!password.empty()&&!LanInvite::validShortPassword(password)))return {};
    return startMode(std::move(address),LanAuth::supportPake,std::move(password),preferredPort);
}
LanSession::~LanSession(){
    OPENSSL_cleanse(invite_.token.data(),invite_.token.size());
    if(!invite_.shortCode.empty())OPENSSL_cleanse(invite_.shortCode.data(),invite_.shortCode.size());
}
std::shared_ptr<LanSession> LanSession::startMode(std::string address,LanAuth auth,std::string password,std::uint16_t preferredPort){
    if(!privateIpv4(address))return {};
    auto session=std::shared_ptr<LanSession>(new LanSession(std::move(address),auth,std::move(password),preferredPort));
    try {
        // Worker owns shared state only. Control teardown never joins.
        std::thread([session]{session->run();}).detach();
    }catch(...){return {};}
    return session;
}
bool LanSession::invite(LanInvite& out)const{
    if(!inviteReady_.load(std::memory_order_acquire)||phase()!=LanPhase::inviting||
       stop_.load(std::memory_order_acquire))return false;
    out=invite_;return true;
}
std::string LanSession::helperLabel()const{
    if(!labelReady_.load(std::memory_order_acquire))return {};
    return std::string(label_.data());
}
bool LanSession::approve()noexcept{
    if(stop_.load(std::memory_order_acquire)||phase()!=LanPhase::awaitingConsent)return false;
    int expected=0;return consent_.compare_exchange_strong(expected,1,std::memory_order_acq_rel);
}
void LanSession::decline()noexcept{
    int expected=0;
    if(!consent_.compare_exchange_strong(expected,-1,std::memory_order_acq_rel))stop();
}
void LanSession::stop()noexcept{stop_.store(true,std::memory_order_release);}
bool LanSession::stopIfUnused()noexcept{
    const auto p=phase();
    if(p!=LanPhase::starting&&p!=LanPhase::inviting)return false;
    unsigned expected=0;
    if(!admission_.compare_exchange_strong(expected,2,std::memory_order_acq_rel))return false;
    stop();return true;
}
bool LanSession::takeRequest(LanFrame& out)noexcept{
    return active()&&incoming_.tryPop(out);
}
bool LanSession::respond(const LanFrame& frame)noexcept{
    return frame.size&&frame.size<=frame.bytes.size()&&active()&&outgoing_.tryPush(frame);
}
void LanSession::run()noexcept{
    // Done is published after socket/TLS destructors have run.
    const auto work=[this]()->bool{
        Network network;if(!network.ready)return false;
        auto ctx=createContext(true);if(!ctx)return false;
        invite_.address=address_;invite_.auth=auth_;
        const bool support=auth_==LanAuth::supportPsk,phone=auth_==LanAuth::phonePinned,pake=auth_==LanAuth::supportPake;
        const std::size_t tokenOffset=phone?phoneHello.size():0, nameOffset=tokenOffset+33;
        PskMaterial psk;
        if(support){if(!randomToken(invite_)||!configuredSupport(ctx.get(),true))return false;}
        else if(pake){
            if(!shortSupportAvailable()||!configuredShortSupport(ctx.get())||
               (invite_.shortCode.empty()&&!generateShortPassword(invite_.shortCode))||
               !LanInvite::validShortPassword(invite_.shortCode)||!ephemeralIdentity(ctx.get(),invite_,false))return false;
        }else if(!ephemeralIdentity(ctx.get(),invite_))return false;
        auto listenSock=listener(address_,invite_.port);if(!listenSock)return false;
        if(support&&!psk.from(invite_))return false;
        inviteReady_.store(true,std::memory_order_release);
        phase_.store(LanPhase::inviting,std::memory_order_release);
        const auto expires=Clock::now()+2min;
        Sock peer;
        Tls tls(nullptr,SSL_free);
        for(unsigned attempt=0;attempt<4&&until(expires,&stop_);++attempt){
            if(!pollReady(listenSock.value,false,expires,&stop_))break;
            peer=Sock(accept(listenSock.value,nullptr,nullptr));
            if(!peer||!nonblocking(peer.value))continue;
            tls=Tls(SSL_new(ctx.get()),SSL_free);
            if(support&&tls&&SSL_set_app_data(tls.get(),&psk)!=1){tls.reset();peer.reset();continue;}
            const auto handshake=(std::min)(expires,Clock::now()+4s);
            LanFrame hello;
            if(tls&&attach(tls.get(),peer.value)&&
               tlsAction(tls.get(),peer.value,[&]{return SSL_accept(tls.get());},handshake,&stop_)&&
               (!support||supportAuthenticated(tls.get()))&&
               (!pake||confirmPake(tls.get(),peer.value,invite_,true,handshake,&stop_))&&
               receiveFrame(tls.get(),peer.value,hello,handshake,&stop_)&&
               (pake?(hello.view().starts_with(pakeHello)&&safeName(hello.view().substr(pakeHello.size()))):
                support?(hello.view().starts_with("SUPPORT\t")&&safeName(hello.view().substr(8))):
                (hello.size>nameOffset&&(!phone||hello.view().starts_with(phoneHello))&&hello.bytes[tokenOffset+32]=='\n'&&
                 CRYPTO_memcmp(hello.bytes.data()+tokenOffset,invite_.token.data(),32)==0&&safeName(hello.view().substr(nameOffset))))){
                unsigned unused=0;
                if(!admission_.compare_exchange_strong(unused,1,std::memory_order_acq_rel)){
                    OPENSSL_cleanse(hello.bytes.data(),hello.bytes.size());return true;
                }
                const auto name=hello.view().substr(pake?pakeHello.size():support?8:nameOffset);
                if(support){SSL_set_app_data(tls.get(),nullptr);OPENSSL_cleanse(psk.key.data(),psk.key.size());}
                std::copy(name.begin(),name.end(),label_.begin());
                labelReady_.store(true,std::memory_order_release);
                OPENSSL_cleanse(hello.bytes.data(),hello.bytes.size());
                // A legitimate token is spent now: close the listener before
                // asking for local consent, no duplicate/parallel helper.
                listenSock.reset();
                phase_.store(LanPhase::awaitingConsent,std::memory_order_release);
                break;
            }
            OPENSSL_cleanse(hello.bytes.data(),hello.bytes.size());
            tls.reset();peer.reset();
        }
        if(phase()!=LanPhase::awaitingConsent||!peer||!tls)return stopped(&stop_)||Clock::now()>=expires;
        if(!sendText(tls.get(),peer.value,ackWait,Clock::now()+2s,&stop_))return false;
        while(until(expires,&stop_)&&consent_.load(std::memory_order_acquire)==0){
            // Observe a helper Cancel/disconnect before consent rather than
            // leaving the owner staring at a stale approval prompt for 2 min.
            if(!pollReady(peer.value,false,Clock::now()+20ms,&stop_))continue;
            char unexpected=0;ERR_clear_error();
            const int seen=SSL_peek(tls.get(),&unexpected,1);
            if(seen>0)return false; // strictly no application data before approval
            const int why=SSL_get_error(tls.get(),seen);
            if(why!=SSL_ERROR_WANT_READ&&why!=SSL_ERROR_WANT_WRITE)return true;
        }
        if(!until(expires,&stop_)||consent_.load(std::memory_order_acquire)!=1){
            // No authorization, no request handling. Local revoke doesn't
            // wait for a peer ACK. Explicit decline may send a short result
            // while the worker remains responsible for transport closure.
            if(!stopped(&stop_)&&consent_.load(std::memory_order_acquire)==-1)
                (void)sendText(tls.get(),peer.value,ackNo,Clock::now()+1s,&stop_);
            return true;
        }
        if(!sendText(tls.get(),peer.value,ackYes,Clock::now()+2s,&stop_))return false;
        phase_.store(LanPhase::active,std::memory_order_release);
        while(!stopped(&stop_)){
            LanFrame request;
            if(!receiveFrame(tls.get(),peer.value,request,Clock::now()+60s,&stop_))break;
            if(request.view()=="PING"){
                if(!sendText(tls.get(),peer.value,"PONG",Clock::now()+2s,&stop_))break;
                continue;
            }
            if(!incoming_.tryPush(request))break;
            LanFrame answer;const auto deadline=Clock::now()+(request.view().starts_with("IORESULT\t")?35s:10s);
            bool received=false;
            while(until(deadline,&stop_)){
                if(outgoing_.tryPop(answer)){received=true;break;}
                std::this_thread::sleep_for(1ms);
            }
            // Deadline/disconnect leaves outcome unknown. Do not fabricate
            // a rejection or replay an operation on reconnect.
            if(!received||!sendFrame(tls.get(),peer.value,answer,Clock::now()+2s,&stop_))break;
        }
        return true;
    };
    bool ok=false;try{ok=work();}catch(...){}
    stop_.store(true,std::memory_order_release);
    phase_.store(ok?LanPhase::ended:LanPhase::failed,std::memory_order_release);
    done_.store(true,std::memory_order_release);
}
struct LanClient::Impl {
    Network network;
    Context ctx{nullptr,SSL_CTX_free};
    Sock socket;
    Tls tls{nullptr,SSL_free};
    bool approved=false;
};
LanClient::LanClient():impl_(std::make_unique<Impl>()){}
LanClient::~LanClient()=default;
void LanClient::disconnect()noexcept{
    impl_->approved=false;impl_->tls.reset();impl_->socket.reset();impl_->ctx.reset();
}
bool LanClient::connectPinned(const LanInvite& invite,std::string_view name,const std::atomic<bool>* stop){
    return connectPinnedMode(invite,LanAuth::pinnedInvite,name,stop);
}
bool LanClient::connectPhone(const LanInvite& invite,std::string_view name,const std::atomic<bool>* stop){
    return connectPinnedMode(invite,LanAuth::phonePinned,name,stop);
}
bool LanClient::connectPinnedMode(const LanInvite& invite,LanAuth expected,std::string_view name,const std::atomic<bool>* stop){
    disconnect();
    const bool phone=expected==LanAuth::phonePinned;
    if(!impl_->network.ready||!safeName(name)||invite.auth!=expected||
       (phone?invite.phoneLink().empty():invite.privateLink().empty()))return false;
    const auto end=Clock::now()+4s;
    auto sock=connectSocket(invite.address,invite.port,end,stop);if(!sock)return false;
    auto ctx=createContext(false);if(!ctx)return false;
    Tls ssl(SSL_new(ctx.get()),SSL_free);
    if(!ssl||!attach(ssl.get(),sock.value)||
       !tlsAction(ssl.get(),sock.value,[&]{return SSL_connect(ssl.get());},end,stop))return false;
    // TLS handshake alone doesn't grant acceptance. Verify exact certificate
    // pin from the physical invite BEFORE sending the secret token or any
    // application data. No system trust bypass for a general web client.
    Cert cert(SSL_get1_peer_certificate(ssl.get()),X509_free);
    std::array<char,64> actual{};
    if(!certificatePin(cert.get(),actual)||
       CRYPTO_memcmp(actual.data(),invite.pin.data(),actual.size())!=0)return false;
    LanFrame hello;
    const auto offset=phone?phoneHello.size():0,size=invite.token.size()+offset;
    if(phone)std::copy(phoneHello.begin(),phoneHello.end(),hello.bytes.begin());
    std::copy(invite.token.begin(),invite.token.end(),hello.bytes.begin()+offset);
    hello.bytes[size]='\n';
    std::copy(name.begin(),name.end(),hello.bytes.begin()+size+1);
    hello.size=static_cast<std::uint32_t>(size+1+name.size());
    const bool sent=sendFrame(ssl.get(),sock.value,hello,end,stop);
    OPENSSL_cleanse(hello.bytes.data(),hello.bytes.size());
    LanFrame answer;
    if(!sent||!receiveFrame(ssl.get(),sock.value,answer,end,stop)||answer.view()!=ackWait)return false;
    impl_->socket=std::move(sock);impl_->ctx=std::move(ctx);impl_->tls=std::move(ssl);return true;
}
bool LanClient::connectSupport(const LanInvite& invite,std::string_view name,const std::atomic<bool>* stop){
    disconnect();
    PskMaterial psk;
    if(!impl_->network.ready||!safeName(name)||!psk.from(invite))return false;
    const auto end=Clock::now()+4s;
    auto sock=connectSocket(invite.address,invite.port,end,stop);if(!sock)return false;
    auto ctx=createContext(false);if(!ctx||!configuredSupport(ctx.get(),false))return false;
    Tls ssl(SSL_new(ctx.get()),SSL_free);
    if(!ssl||SSL_set_app_data(ssl.get(),&psk)!=1||!attach(ssl.get(),sock.value)||
       !tlsAction(ssl.get(),sock.value,[&]{return SSL_connect(ssl.get());},end,stop)||
       !supportAuthenticated(ssl.get()))return false;
    SSL_set_app_data(ssl.get(),nullptr);
    // No password is ever transmitted as application data. The external
    // TLS 1.3 PSK binder and both Finished messages authenticate the peer.
    LanFrame answer;
    if(!sendText(ssl.get(),sock.value,std::string("SUPPORT\t")+std::string(name),end,stop)||
       !receiveFrame(ssl.get(),sock.value,answer,end,stop)||answer.view()!=ackWait)return false;
    impl_->socket=std::move(sock);impl_->ctx=std::move(ctx);impl_->tls=std::move(ssl);return true;
}
bool LanClient::connectShortSupport(const LanInvite& invite,std::string_view name,const std::atomic<bool>* stop){
    disconnect();
    if(!LanSession::shortSupportAvailable()||!impl_->network.ready||!safeName(name)||
       invite.auth!=LanAuth::supportPake||!LanInvite::validShortPassword(invite.shortCode)||invite.sessionId().empty())return false;
    const auto end=Clock::now()+4s;
    auto sock=connectSocket(invite.address,invite.port,end,stop);if(!sock)return false;
    auto ctx=createContext(false);if(!ctx||!configuredShortSupport(ctx.get()))return false;
    Tls ssl(SSL_new(ctx.get()),SSL_free);
    if(!ssl||!attach(ssl.get(),sock.value)||
       !tlsAction(ssl.get(),sock.value,[&]{return SSL_connect(ssl.get());},end,stop)||
       !confirmPake(ssl.get(),sock.value,invite,false,end,stop))return false;
    // Only AFTER PAKE mutual proof and channel binding may the peer see the
    // helper's display name. Short code is never sent on the wire.
    LanFrame answer;
    if(!sendText(ssl.get(),sock.value,std::string(pakeHello)+std::string(name),end,stop)||
       !receiveFrame(ssl.get(),sock.value,answer,end,stop)||answer.view()!=ackWait)return false;
    impl_->socket=std::move(sock);impl_->ctx=std::move(ctx);impl_->tls=std::move(ssl);return true;
}
bool LanClient::awaitApproval(const std::atomic<bool>* stop){
    if(!impl_->tls||impl_->approved)return false;
    LanFrame answer;
    const bool ok=receiveFrame(impl_->tls.get(),impl_->socket.value,answer,Clock::now()+2min,stop)&&answer.view()==ackYes;
    if(ok)impl_->approved=true;else disconnect();
    return ok;
}
bool LanClient::exchange(const LanFrame& request,LanFrame& answer,const std::atomic<bool>* stop){
    if(!impl_->tls||!impl_->approved)return false;
    const auto end=Clock::now()+(request.view().starts_with("IORESULT\t")?37s:12s);
    const bool ok=sendFrame(impl_->tls.get(),impl_->socket.value,request,end,stop)&&
        receiveFrame(impl_->tls.get(),impl_->socket.value,answer,end,stop);
    if(!ok)disconnect();
    return ok;
}
} // namespace armix::remote
