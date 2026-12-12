// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <cstdint>
#include <limits>
namespace armix::native_mixer {
// Port of approved V31/V67 cable geometry and V66/V67 elastic reel.
// Presentation only: host supplies accepted EdgeId geometry, no graph mutations.
struct WirePoint {double x=0,y=0;friend bool operator==(const WirePoint&,const WirePoint&)=default;};
inline bool validPoint(WirePoint p) noexcept {return std::isfinite(p.x)&&std::isfinite(p.y);}
// Approved WebView Smart Wire (V23): nearest eligible visible input,
// acquire within 22px and retain the lit target out to 24px. Shared by
// preview and release; no inference of a target from the whole channel bay.
struct WireMagnet {
    std::uint64_t id=0;
    WirePoint centre{};
    double distance2=std::numeric_limits<double>::infinity();
    void offer(std::uint64_t candidate,WirePoint socket,WirePoint pointer,std::uint64_t held) noexcept {
        if(!candidate||!validPoint(socket)||!validPoint(pointer))return;
        const double dx=socket.x-pointer.x,dy=socket.y-pointer.y;
        const double d=dx*dx+dy*dy,limit=candidate==held?24.:22.;
        if(d>limit*limit||d>=distance2)return;
        id=candidate;centre=socket;distance2=d;
    }
};
inline bool wireDragArmed(WirePoint start,WirePoint pointer) noexcept {
    if(!validPoint(start)||!validPoint(pointer))return false;
    const double dx=pointer.x-start.x,dy=pointer.y-start.y;
    return dx*dx+dy*dy>=25.;
}
struct WireGeometry {WirePoint out,in;double limit=72;};
struct WireCubic {WirePoint a,b,c,d;};
using WireSamples=std::array<WirePoint,65>;
inline constexpr double impactDurationMs=680,retractDurationMs=330;
inline double unit(double v) noexcept {return std::clamp(v,0.0,1.0);}
inline double smooth(double v) noexcept {return v*v*(3-2*v);}
inline WireCubic wireCubic(WireGeometry g) noexcept {
    const auto span=std::abs(g.in.x-g.out.x);
    const auto ceiling=std::clamp(std::isfinite(g.limit)&&g.limit!=0?g.limit:72.0,12.0,100.0);
    const auto sag=std::max(10.0,std::min(ceiling,std::min(ceiling-5,28+std::sqrt(span)*1.55)));
    const auto c=sag*4/3;
    return {g.out,{g.out.x,g.out.y+c},{g.in.x,g.in.y+c},g.in};
}
inline WirePoint cubicAt(WireCubic c,double t) noexcept {
    const auto v=1-t;
    return {v*v*v*c.a.x+3*v*v*t*c.b.x+3*v*t*t*c.c.x+t*t*t*c.d.x,
            v*v*v*c.a.y+3*v*v*t*c.b.y+3*v*t*t*c.c.y+t*t*t*c.d.y};
}
inline WireSamples wireImpact(WireGeometry g,double elapsed) noexcept {
    constexpr auto pi=std::numbers::pi_v<double>;
    const auto c=wireCubic(g);
    const auto span=std::abs(g.in.x-g.out.x),chord=std::hypot(g.in.x-g.out.x,g.in.y-g.out.y);
    const auto mix=smooth(unit((chord-95)/300));
    const auto travel=360+160*mix,width=.65-.29*mix;
    const auto u=unit(elapsed/travel),front=1-std::pow(1-u,1.45);
    const auto settle=unit((elapsed-travel)/160),fade=std::pow(1-settle,2);
    const auto energy=std::max(.78,.27+.73*mix)*std::min(1.0,chord/120);
    const auto amplitude=std::min(22.0,std::max(14.0,std::sqrt(span)*1.6))*energy*fade;
    WireSamples points{};
    for(std::size_t i=0;i<points.size();++i){
        const auto t=double(i)/64,distance=1-t,passed=front-distance;
        const auto tether=std::min({1.0,t/.025,(1-t)/.025});
        const auto wave=passed>0?-amplitude*std::sin(2*pi*passed/width)*std::exp(-2.1*passed-2.9*distance)*tether:0;
        points[i]=cubicAt(c,t);points[i].y+=wave;
    }
    points.front()=g.out;points.back()=g.in;
    return points;
}
// An IN catch is visual feedback, not a connection. Start at the exact
// jack, send one capped ripple up the jacket and settle while held.
inline constexpr double snapRippleDurationMs=235;
inline WireSamples wireSnapRipple(WireGeometry g,double elapsed) noexcept {
    constexpr auto pi=std::numbers::pi_v<double>;
    const auto c=wireCubic(g);
    const double u=unit(elapsed/snapRippleDurationMs),front=1.2*u;
    const double strength=std::min(7.,std::hypot(g.in.x-g.out.x,g.in.y-g.out.y)*.033);
    WireSamples points{};
    for(std::size_t i=0;i<points.size();++i){
        const auto t=double(i)/64.;
        points[i]=cubicAt(c,t);
        const auto passed=front-(1-t);
        if(passed>0&&passed<.42){
            const auto tether=std::sin(pi*t);
            points[i].y-=strength*(1-u)*(1-u)*tether*std::sin(2*pi*passed/.42);
        }
    }
    points.front()=g.out;points.back()=g.in;
    return points;
}
struct RetractFrame {WireSamples points{};double plugRadius=0;};
inline RetractFrame wireRetract(WirePoint out,WirePoint release,double elapsed) noexcept {
    constexpr auto pi=std::numbers::pi_v<double>;
    const auto p=unit(elapsed/retractDurationMs),remaining=std::pow(1-p,2.65);
    const auto dx=(release.x-out.x)*remaining,dy=(release.y-out.y)*remaining;
    const auto chord=std::hypot(release.x-out.x,release.y-out.y);
    const auto mix=smooth(unit((chord-90)/270));
    const auto front=1.42*(1-std::pow(1-std::min(1.0,p/.40),1.35));
    const auto catchUp=unit((front-.78)/.30),width=.59-.24*mix;
    const auto sag=std::min(44.0,std::max(10.0,std::sqrt(chord)*2.1))*std::pow(remaining,.78);
    const auto energy=std::max(.80,.46+.54*mix);
    const auto amplitude=std::min(32.0,std::max(14.0,std::sqrt(chord)*1.5))*energy*std::pow(remaining,.29)*std::min(1.0,p/.07)*std::min(1.0,chord*remaining/55);
    const auto lag=std::max(0.0,p-.19),recoil=amplitude*.13*catchUp*std::sin(2*pi*lag/.26);
    const auto norm=std::max(1.0,std::hypot(dx,dy)),nx=-dy/norm,ny=dx/norm,tx=dx/norm,ty=dy/norm;
    RetractFrame result;
    for(std::size_t i=0;i<result.points.size();++i){
        const auto t=double(i)/64,passed=front-t;
        const auto travelling=passed>0?-std::sin(2*pi*passed/width)*std::exp(-.77*passed-.35*t):0;
        const auto tipSwing=1.15*catchUp*std::sin(2*pi*lag/.26)*std::exp(-1.25*lag)*std::pow(t,1.65);
        const auto wave=amplitude*std::min(1.0,t/.04)*(travelling+tipSwing),surge=recoil*t*t;
        result.points[i]={out.x+dx*t+nx*wave+tx*surge,out.y+dy*t+sag*std::sin(pi*t)+ny*wave+ty*surge};
    }
    result.points.front()=out;
    result.plugRadius=5.8*std::pow(remaining,.48);
    return result;
}
}
