// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>

namespace armix::browser {
enum class DockSide { left, right };
enum class Placement { docked, floating };
struct Bounds {
    int x{},y{},w{},h{};
    constexpr bool operator==(const Bounds&) const = default;
};
struct WorkspaceGeometry {
    Bounds browser{},splitter{},mixer{};
    bool floating=false;
    constexpr bool operator==(const WorkspaceGeometry&) const = default;
};
// The WebView owns the ribbon; reserve its measured lower edge only for
// the docked pane and splitter. The mixer retains its existing viewport.
constexpr WorkspaceGeometry belowMixerRibbon(WorkspaceGeometry g,int ribbonBottom) noexcept {
    if(g.floating||g.browser.w<=0)return g;
    const int top=std::clamp(ribbonBottom,0,g.browser.h);
    g.browser.y+=top;g.browser.h-=top;
    g.splitter.y+=top;g.splitter.h-=top;
    return g;
}
// The Browser stays below the ribbon. The exposed part of the shell title
// row is draggable; only the right-hand dock displaces the WebView buttons.
struct ShellTitlebarGeometry {
    Bounds extension{};
    bool pinsWindowButtons=false;
};
constexpr ShellTitlebarGeometry shellTitlebar(WorkspaceGeometry g,int titleHeight) noexcept {
    if(g.floating||g.browser.w<=0||titleHeight<=0)return {};
    const bool right=g.browser.x>g.mixer.x;
    return {{std::min(g.browser.x,g.splitter.x),0,g.browser.w+g.splitter.w,
             std::min(g.mixer.h,titleHeight)},right};
}
// Single geometry authority for Browser navigation and input hit targets.
inline constexpr int browserToolbarControlHeight=28; // approved WebView ribbon control height
inline constexpr int browserToolbarHeight=browserToolbarControlHeight+8;
struct BrowserToolbarGeometry {
    std::array<Bounds,4> navigation{};
    Bounds address{},more{},dockLeft{},dockRight{},floating{},hide{},close{};
    bool expanded=false;
};
constexpr BrowserToolbarGeometry browserToolbarGeometry(int width,bool docked=true) noexcept {
    BrowserToolbarGeometry g{};
    g.expanded=width>=620;
    constexpr int y=4,h=browserToolbarControlHeight;
    int x=6;
    for(auto& b:g.navigation){b={x,y,30,h};x+=34;}
    x+=2;
    int right=std::max(0,width-6);
    const auto take=[&right](int w,int gap)constexpr{
        const Bounds b{right-w,y,w,h};right-=w+gap;return b;
    };
    // Floating windows use the existing caption buttons; docked panels need both commands.
    if(docked){g.close=take(30,4);g.hide=take(30,6);}
    if(g.expanded){
        g.floating=take(77,4);g.dockRight=take(63,4);g.dockLeft=take(63,6);
    }
    g.more=take(33,6);
    g.address={x,y,std::max(0,right-x),h};
    return g;
}
// Message-thread state only. Neither a browser session nor an audio route
// belongs to this model. Store the ratio of BROWSER width, not divider x.
struct BrowserWorkspaceLayout {
    static constexpr int divider=8, minBrowser=480, preferredMixer=544,
                         compactMixer=288, ratioScale=10000, defaultRatio=5000;
    DockSide side=DockSide::right;
    Placement placement=Placement::docked;
    int browserRatio=defaultRatio;
    bool visible=false; // host applies one-shot startup visibility after mixer readiness

    constexpr void toggle() noexcept {visible=!visible;}
    constexpr void hide() noexcept {visible=false;}
    constexpr void dock(DockSide target) noexcept {side=target;placement=Placement::docked;visible=true;}
    constexpr void undock() noexcept {placement=Placement::floating;visible=true;}
    constexpr void dockBack() noexcept {dock(side);}
    constexpr void resetSplit() noexcept {browserRatio=defaultRatio;}
    constexpr void restoreRatio(int value) noexcept {
        browserRatio=value>=0&&value<=ratioScale?value:defaultRatio;
    }
    constexpr WorkspaceGeometry geometry(int width,int height) const noexcept {
        width=std::max(0,width);height=std::max(0,height);
        WorkspaceGeometry g{};g.mixer={0,0,width,height};
        if(!visible)return g;
        if(placement==Placement::floating||!fits(width)){g.floating=true;return g;}
        const int available=width-divider;
        const int bw=clampBrowser(available,scaled(available,browserRatio));
        const int mw=available-bw;
        if(side==DockSide::left){g.browser={0,0,bw,height};g.splitter={bw,0,divider,height};g.mixer={bw+divider,0,mw,height};}
        else{g.mixer={0,0,mw,height};g.splitter={mw,0,divider,height};g.browser={mw+divider,0,bw,height};}
        return g;
    }
    // Divider leading edge in workspace coordinates. Pointer capture and
    // the initial grab offset are owned by the view; preview is pure.
    constexpr int ratioForDivider(int width,int dividerX) const noexcept {
        if(!fits(width))return browserRatio;
        const int available=width-divider;
        const int x=std::clamp(dividerX,0,available);
        const int bw=clampBrowser(available,side==DockSide::left?x:available-x);
        return static_cast<int>((std::int64_t(bw)*ratioScale+available/2)/available);
    }
private:
    static constexpr bool fits(int width) noexcept {return width>=minBrowser+compactMixer+divider;}
    static constexpr int scaled(int width,int ratio) noexcept {
        return static_cast<int>((std::int64_t(width)*std::clamp(ratio,0,ratioScale)+ratioScale/2)/ratioScale);
    }
    static constexpr int clampBrowser(int available,int requested) noexcept {
        // A 50:50 split must be possible at normal laptop widths while both panes fit.
        const int preferred=std::clamp(available/2,compactMixer,preferredMixer);
        const int minMixer=std::clamp(available-minBrowser,compactMixer,preferred);
        return std::clamp(requested,minBrowser,available-minMixer);
    }
};
} // namespace armix::browser
