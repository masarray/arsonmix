// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

namespace armix::native_mixer {
// Message-thread only. Bounded FIFO for narration, not commands or device prompts.
template<class Message>
class AssistantSpeechQueue final {
public:
    bool push(Message message, std::uint32_t now,std::uint32_t ttl=30'000u,std::size_t capacity=4) {
        prune(now);
        for (std::size_t i=0;i<size_;++i)
            if (entries_[i]->message==message) return true;
        if (size_>=capacity||size_==entries_.size()) return false;
        entries_[size_++].emplace(Entry{std::move(message),now,ttl});
        return true;
    }
    std::optional<Message> pop(std::uint32_t now) {
        prune(now);
        if (!size_) return {};
        auto result=std::move(entries_[0]->message);
        removeFront();
        return result;
    }
    template<class Predicate> void discardIf(Predicate discard) {
        std::size_t kept=0;
        for(std::size_t i=0;i<size_;++i) {
            if(discard(entries_[i]->message)) continue;
            if(kept!=i) entries_[kept]=std::move(entries_[i]);
            ++kept;
        }
        while(size_>kept) entries_[--size_].reset();
    }
    bool empty() const noexcept { return size_==0; }
    void clear() noexcept {
        while (size_) entries_[--size_].reset();
    }
    static std::uint32_t readTime(int characters) noexcept {
        return static_cast<std::uint32_t>(characters<100?5000:characters>225?10000:1000+40*characters);
    }
private:
    struct Entry { Message message; std::uint32_t time,ttl; };
    void removeFront() {
        for (std::size_t i=1;i<size_;++i) entries_[i-1]=std::move(entries_[i]);
        entries_[--size_].reset();
    }
    void prune(std::uint32_t now) {
        std::size_t kept=0;
        for(std::size_t i=0;i<size_;++i){
            if(now-entries_[i]->time>=entries_[i]->ttl)continue;
            if(kept!=i)entries_[kept]=std::move(entries_[i]);
            ++kept;
        }
        while(size_>kept)entries_[--size_].reset();
    }
    std::array<std::optional<Entry>,18> entries_{};
    std::size_t size_=0;
};
}
