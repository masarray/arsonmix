// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "GuitarFactoryTones.h"

// CONTROL-only audition transaction. The processor's existing A/B banks
// remain the committed store; the callback only consumes prepared Programs.
namespace armix::guitarfx {
enum class AuditionEdit : std::uint8_t {
    normal, preview, compareOriginal, compareCandidate, keep, cancel, undo
};
class AuditionTransaction final {
public:
    constexpr bool active() const noexcept {return active_;}
    constexpr bool originalSelected() const noexcept {return originalSelected_;}
    constexpr bool ending() const noexcept {return ending_;}
    constexpr std::uint8_t bank() const noexcept {return bank_;}
    constexpr bool canUndo(std::uint8_t bank) const noexcept {
        return !active_&&undoValid_&&undoBank_==bank;
    }
    constexpr bool begin(std::uint8_t bank,const Program& committed) noexcept {
        if(active_||bank>1||validate(committed)!=ProgramError::none)return false;
        bank_=bank;original_=candidate_=committed;
        active_=true;originalSelected_=false;ending_=false;return true;
    }
    constexpr const Program* target(AuditionEdit edit,std::uint8_t bank) const noexcept {
        if(edit==AuditionEdit::undo)return canUndo(bank)?&undo_:nullptr;
        if(!active_||ending_||bank!=bank_)return nullptr;
        switch(edit){
            case AuditionEdit::compareOriginal:case AuditionEdit::cancel:return &original_;
            case AuditionEdit::compareCandidate:case AuditionEdit::keep:return &candidate_;
            default:return nullptr;
        }
    }
    constexpr void queued(AuditionEdit edit) noexcept {
        if(edit==AuditionEdit::keep||edit==AuditionEdit::cancel)ending_=true;
    }
    // Returns whether the acknowledged program should replace the durable bank.
    // Compare/cancel/preview never mutate the committed A/B programs.
    constexpr bool reduce(AuditionEdit edit,std::uint8_t bank,const Program& program,
                          bool applied,const Program& committed) noexcept {
        if(edit==AuditionEdit::normal){
            if(applied&&undoValid_&&undoBank_==bank&&!sameTone(program,committed))undoValid_=false;
            return applied;
        }
        if(edit==AuditionEdit::undo){
            if(applied&&canUndo(bank)){undoValid_=false;return true;}
            return false;
        }
        if(!active_||bank!=bank_)return false;
        if(edit==AuditionEdit::keep||edit==AuditionEdit::cancel)ending_=false;
        if(!applied)return false;
        switch(edit){
            case AuditionEdit::preview:candidate_=program;originalSelected_=false;break;
            case AuditionEdit::compareOriginal:originalSelected_=true;break;
            case AuditionEdit::compareCandidate:originalSelected_=false;break;
            case AuditionEdit::keep:
                if(!sameTone(program,original_)){undo_=original_;undoBank_=bank;undoValid_=true;}
                resetTransient();return true;
            case AuditionEdit::cancel:resetTransient();break;
            default:break;
        }
        return false;
    }
    constexpr void resetTransient() noexcept {active_=ending_=originalSelected_=false;}
private:
    Program original_{},candidate_{},undo_{};
    std::uint8_t bank_=0,undoBank_=0;
    bool active_=false,originalSelected_=false,ending_=false,undoValid_=false;
};
} // namespace armix::guitarfx
