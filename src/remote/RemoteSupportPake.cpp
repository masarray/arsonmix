// SPDX-License-Identifier: AGPL-3.0-only
#include "RemoteSupportPake.h"
#include <openssl/curve25519.h>
#include <string>
#ifndef BORINGSSL_PREFIX
#error "ArSonLink SPAKE2 must link only its dedicated symbol-prefixed BoringSSL crypto library"
#endif
namespace armix::remote {
SupportPake::SupportPake(bool owner,std::string_view id){
    const std::string ownerId="ArSonLink/friend-support/pake/v1/owner/"+std::string(id);
    const std::string helperId="ArSonLink/friend-support/pake/v1/helper/"+std::string(id);
    const auto& self=owner?ownerId:helperId;
    const auto& peer=owner?helperId:ownerId;
    ctx_=SPAKE2_CTX_new(owner?spake2_role_bob:spake2_role_alice,
        reinterpret_cast<const unsigned char*>(self.data()),self.size(),
        reinterpret_cast<const unsigned char*>(peer.data()),peer.size());
}
SupportPake::~SupportPake(){if(ctx_)SPAKE2_CTX_free(static_cast<SPAKE2_CTX*>(ctx_));}
bool SupportPake::generate(std::span<const unsigned char> password,Message& out){
    std::size_t n=0;
    return ctx_&&SPAKE2_generate_msg(static_cast<SPAKE2_CTX*>(ctx_),out.data(),&n,out.size(),
        password.data(),password.size())==1&&n==out.size();
}
bool SupportPake::complete(const Message& peer,Key& out){
    std::size_t n=0;
    return ctx_&&SPAKE2_process_msg(static_cast<SPAKE2_CTX*>(ctx_),out.data(),&n,out.size(),peer.data(),peer.size())==1&&n==out.size();
}
}
