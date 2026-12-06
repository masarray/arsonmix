// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "DynamicEqCore.h"
#include <complex>

namespace armix::builtin_fx::dynamic_eq {
// CONTROL/UI only: exact frozen-time complex response of the actual TPT
// coefficient snapshot. Includes independent wet ramps and parallel global
// bypass. Never reconstruct a live response from requested GUI values.
inline std::complex<double> bandResponse(const BandReadback& b,double rate,double hz) noexcept {
    using C=std::complex<double>;
    if(!Core::validRate(rate)||!std::isfinite(hz)||b.wet==0.)return {1.,0.};
    const auto& c=b.response;
    C h{c.m0,0.};
    if(hz<rate*.5){
        const double r=std::tan(pi*std::max(0.,hz)/rate)/c.g;
        const C den{1.-r*r,c.k*r};
        h+=(C{c.m2,c.m1*r})/den;
    }
    return C{1.,0.}+b.wet*(h-C{1.,0.});
}
inline std::complex<double> responseAt(const Snapshot& s,double hz) noexcept {
    using C=std::complex<double>;
    if(s.fxWet==0.||!Core::validRate(s.sampleRate))return {1.,0.};
    C h{1.,0.};
    for(const auto& b:s.bands)if(b.wet!=0.)h*=bandResponse(b,s.sampleRate,hz);
    return C{1.,0.}+s.fxWet*(h-C{1.,0.});
}
inline double responseDb(const Snapshot& s,double hz) noexcept {
    return 20.*std::log10(std::max(1.e-12,std::abs(responseAt(s,hz))));
}
} // namespace armix::builtin_fx::dynamic_eq
