// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace armix::ui::meter {
// Canonical V51 portrait LED contract, from mixer-meter-display.css and
// displayMeterDbfs() in the approved WebView mixer. UI only; no audio work.
inline constexpr int laneWidth=10, inset=2, cellWidth=6, cellHeight=12, pitch=14;
inline constexpr double holdMs=850., releaseStepMs=120.;
inline constexpr std::array<float,8> rampPosition{0.f,.24f,.43f,.62f,.74f,.85f,.94f,1.f};
inline constexpr std::array<std::uint32_t,8> rampColour{0xff139b3d,0xff37d443,0xff68ed35,0xffcce732,0xfff1d82d,0xffffab22,0xfff87824,0xffe83e2e};
inline int steps(float db,int rows) noexcept {
    if(rows<=0||!std::isfinite(db))return 0;
    return std::clamp(int(std::lround(std::clamp((db+60.f)/60.f,0.f,1.f)*float(rows))),0,rows);
}
struct LaneState {
    int lit=0, peak=0;
    double holdUntil=0., lastRelease=0.;
    float peakDb=-120.f;
    // A missing mailbox frame is not a zero-amplitude measurement. Bound
    // the last valid sample to 100ms, then quench instead of freezing.
    float lastDb=-120.f;
    double lastFrame=-1.;
    bool observe(bool fresh,float db,double now,int rows) noexcept {
        if(fresh){lastDb=std::isfinite(db)?db:-120.f;lastFrame=now;}
        return update(lastFrame>=0.&&now-lastFrame<=100.?lastDb:-120.f,now,rows);
    }
    bool update(float db,double now,int rows) noexcept {
        const int prevLit=lit,prevPeak=peak;
        const float prevDb=peakDb;
        lit=steps(db,rows);
        if(lit>peak){
            peak=lit;holdUntil=now+holdMs;lastRelease=now;peakDb=db;
        }else if(now>holdUntil&&now-lastRelease>=releaseStepMs){
            const auto elapsed=std::min(double(rows),std::floor((now-std::max(holdUntil,lastRelease))/releaseStepMs));
            if(elapsed>0){
                peak=std::max(lit,peak-int(elapsed));lastRelease=now;
                peakDb=peak==lit&&lit>0?db:peak>0?(-60.f+60.f*float(peak)/float(rows)):-120.f;
            }
        }
        if(peak==lit&&lit>0&&std::isfinite(db))peakDb=std::max(peakDb,db);
        if(peak==0)peakDb=-120.f;
        return lit!=prevLit||peak!=prevPeak||peakDb!=prevDb;
    }
    int markerRow(int rows) const noexcept {return peak>0&&rows>0?std::min(rows-1,peak):-1;}
};
}
