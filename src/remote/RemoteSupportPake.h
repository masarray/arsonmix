// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace armix::remote {
// Only this small implementation TU includes prefixed BoringSSL headers.
// The TLS transport continues to use its original pinned OpenSSL instance.
class SupportPake final {
public:
    using Message=std::array<unsigned char,32>;
    using Key=std::array<unsigned char,64>;
    SupportPake(bool owner,std::string_view id);
    ~SupportPake();
    SupportPake(const SupportPake&)=delete;
    SupportPake& operator=(const SupportPake&)=delete;
    bool generate(std::span<const unsigned char> boundPassword,Message& out);
    bool complete(const Message& peer,Key& out);
private:
    void* ctx_=nullptr;
};
}
