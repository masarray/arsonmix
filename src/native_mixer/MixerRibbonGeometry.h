// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
namespace armix::native_mixer {
// Desktop and compact toolbar spacing follow approved Windows WebView.
// Allow overflow instead of moving Add Audio after unrelated tools. The fixed
// STOP target is reserved separately by the host.
struct MixerRibbonSlot { int x{},width{}; };
// Match the approved Figma button proportions without changing the ribbon lane or tabs.
inline constexpr int mixerRibbonControlHeight=28,mixerRibbonControlY=5;
inline constexpr int mixerStatusBarHeight=20;
inline constexpr int mixerRibbonCaptionInset=9;
inline constexpr int minimumWideWorkflowAdvance=76;
constexpr bool showWideWorkflows(int availableHeaderWidth) noexcept {
    return availableHeaderWidth>=minimumWideWorkflowAdvance*9;
}
constexpr bool showCompactRecordTab(int availableHeaderWidth) noexcept {return availableHeaderWidth>=300;}
constexpr bool mixerRibbonUsesFigmaDesktop(int width) noexcept {return width>=1050;}
constexpr std::array<MixerRibbonSlot,13> mixerRibbonSlots(int width) noexcept {
    if(mixerRibbonUsesFigmaDesktop(width))return {{{13,28},{49,107},{164,28},{202,53},{257,76},{342,58},{408,66},
        {482,89},{579,105},{692,112},{812,62},{882,81},{}}};
    // Beta.2 puts SoundPad next to Plugins. Keep it inside the
    // compact viewport before the fixed STOP, with MIDI still reachable
    // by scrolling rather than squeezed between those two primary tools.
    return {{{13,28},{46,104},{155,28},{191,49},{242,70},{320,52},{377,57},
        {439,86},{530,75},{610,94},{782,49},{708,67},{}}};
}
constexpr bool mixerRibbonIsViewSegment(std::size_t i) noexcept {return i==3||i==4;}
constexpr int mixerRibbonButtonY(std::size_t i) noexcept {(void)i;return mixerRibbonControlY;}
constexpr int mixerRibbonButtonHeight(std::size_t i) noexcept {(void)i;return mixerRibbonControlHeight;}
static_assert(mixerRibbonSlots(626)[0].width==mixerRibbonButtonHeight(0)&&
              mixerRibbonSlots(1920)[2].width==mixerRibbonButtonHeight(2));
// Centre the combined ink group, not two independent left/right columns.
struct MixerRibbonInlineLayout { float iconX{},captionX{},captionWidth{}; };
constexpr MixerRibbonInlineLayout mixerRibbonInlineLayout(float width,float requestedCaptionWidth,
    float iconWidth,float gap,bool trailing) noexcept {
    const float available=std::max(0.f,width-2.f*mixerRibbonCaptionInset-iconWidth-gap);
    const float caption=std::clamp(requestedCaptionWidth,0.f,available);
    const float start=(width-iconWidth-gap-caption)*.5f;
    return trailing?MixerRibbonInlineLayout{start+caption+gap,start,caption}:
        MixerRibbonInlineLayout{start,start+iconWidth+gap,caption};
}
constexpr int mixerRibbonContentWidth(int viewportWidth,int geometryWidth=0) noexcept {
    int right=viewportWidth;
    for(const auto& s:mixerRibbonSlots(geometryWidth>0?geometryWidth:viewportWidth))
        if(s.width>0&&s.x+s.width+8>right)right=s.x+s.width+8;
    return right;
}
// Approved 813px WebView capture: the metal shaft starts 11px above
// the groove centre. The earlier JUCE raster measured only 9px above.
// Keep the original 18x40 image and align its cap independently of the
// shadow; the 2px correction is local to the painted sprite.
inline constexpr float panCapWidth=18.f,panCapHeight=40.f,panCapBodyCentreY=13.5f;
inline constexpr float panCapOpticalLift=3.f;
inline constexpr float panCapOffsetY=panCapHeight*.5f-panCapBodyCentreY-panCapOpticalLift;
}
