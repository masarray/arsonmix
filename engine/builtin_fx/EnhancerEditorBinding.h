// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "enhancer/Parameters.h"
#include <cstdint>
#include "../../src/NativeBuiltInFxBypassOverlay.h"
#include <functional>
namespace armix::builtin_fx {
class EnhancerEditorBinding {
public:
    using Parameters=enhancer::Parameters;
    using Reply=std::function<void(bool)>;
    struct Host {
        std::function<bool()> canEdit;
        std::function<bool(Parameters,std::uint64_t,Reply)> submit;
        std::function<armix::ui::BuiltInFxBypass()> bypass;
        std::function<void()> toggle;
        bool detached=false;
    };
    virtual ~EnhancerEditorBinding()=default;
    virtual void bindHost(Host)=0;
    virtual void setHostVisible(bool)=0;
};
}
