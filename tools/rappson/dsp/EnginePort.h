// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../ParameterPort.h"
#include <atomic>
#include <bit>
#include <cstdint>

namespace rappson::dsp {
// Single control writer (message thread); one audio reader. Sequentially
// consistent atomic words make the bounded revision check a coherent snapshot.
// Audio never waits for a writer and retains its last accepted state on collision.
class ParameterMailbox final {
public:
    static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    explicit ParameterMailbox(const Snapshot& s) noexcept {publish(s);}
    void publish(const Snapshot& s) noexcept {
        seq_.fetch_add(1);
        for(std::size_t i=0;i<s.size();++i)words_[i].store(std::bit_cast<std::uint32_t>(s[i]));
        seq_.fetch_add(1);
    }
    bool read(Snapshot& s,std::uint64_t& revision) const noexcept {
        const auto before=seq_.load();
        if((before&1u)||before==revision)return false;
        Snapshot next{};
        for(std::size_t i=0;i<next.size();++i)next[i]=std::bit_cast<float>(words_[i].load());
        if(seq_.load()!=before)return false;
        s=next;revision=before;return true;
    }
private:
    std::atomic<std::uint64_t> seq_{0};
    std::array<std::atomic<std::uint32_t>,index(Param::count)> words_{};
};
class EnginePort final : public ParameterPort {
public:
    EnginePort():mailbox_(model_.capture()){}
    float read(Param p) const noexcept override {return model_.read(p);}
    void write(Param p,float v) override {
        const auto before=model_.capture();model_.write(p,v);
        const auto after=model_.capture();if(before!=after)mailbox_.publish(after);
    }
    bool canRestore() const noexcept override {return true;}
    bool restore(const Snapshot& s) override {
        if(!model_.restore(s))return false;
        mailbox_.publish(s);return true;
    }
    const ParameterMailbox& mailbox()const noexcept{return mailbox_;}
private:
    PreviewPort model_;ParameterMailbox mailbox_;
};
}
