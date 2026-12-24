// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../ChannelInstrumentIcons.h"
#include "../EmbeddedInterLookAndFeel.h"
#include "MixerHardwareGeometry.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include "NativeMixerArtworkBinary.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <stdexcept>

namespace armix::native_mixer {
// One cache per native mixer view owner. Construct on the message thread.
// PNG decode, cell extraction and SVG parsing happen once, never in paint.
class HardwareArtwork final {
public:
    HardwareArtwork()
        : keys(load(NativeMixerArtworkBinary::keys_png,NativeMixerArtworkBinary::keys_pngSize)),
          pfl(load(NativeMixerArtworkBinary::pfl_png,NativeMixerArtworkBinary::pfl_pngSize)),
          silver(load(NativeMixerArtworkBinary::silver_png,NativeMixerArtworkBinary::silver_pngSize)),
          rose(load(NativeMixerArtworkBinary::rose_png,NativeMixerArtworkBinary::rose_pngSize)),
          pan(load(NativeMixerArtworkBinary::pan_png,NativeMixerArtworkBinary::pan_pngSize)),
          gain(load(NativeMixerArtworkBinary::gain_png,NativeMixerArtworkBinary::gain_pngSize)),
          grain(sharedConsoleGrain()),
          rackHeader(load(NativeMixerArtworkBinary::rack_header_png,NativeMixerArtworkBinary::rack_header_pngSize)),
          rackWell(load(NativeMixerArtworkBinary::rack_well_png,NativeMixerArtworkBinary::rack_well_pngSize)),
          rackRowOn(load(NativeMixerArtworkBinary::rack_row_on_png,NativeMixerArtworkBinary::rack_row_on_pngSize)),
          rackRowOff(load(NativeMixerArtworkBinary::rack_row_off_png,NativeMixerArtworkBinary::rack_row_off_pngSize)),
          rackAdd(load(NativeMixerArtworkBinary::rack_add_png,NativeMixerArtworkBinary::rack_add_pngSize)),
          route(svg(NativeMixerArtworkBinary::route_svg,NativeMixerArtworkBinary::route_svgSize)),
          fx(svg(NativeMixerArtworkBinary::fx_svg,NativeMixerArtworkBinary::fx_svgSize)),
          phase(svg(NativeMixerArtworkBinary::phase_svg,NativeMixerArtworkBinary::phase_svgSize)),
          rail_route(svg(NativeMixerArtworkBinary::rail_route_svg,NativeMixerArtworkBinary::rail_route_svgSize)),
          rail_fx(svg(NativeMixerArtworkBinary::rail_fx_svg,NativeMixerArtworkBinary::rail_fx_svgSize)),
          rail_wire(svg(NativeMixerArtworkBinary::rail_wire_svg,NativeMixerArtworkBinary::rail_wire_svgSize)),
          wire_out(svg(NativeMixerArtworkBinary::wire_out_svg,NativeMixerArtworkBinary::wire_out_svgSize)),
          wire_in(svg(NativeMixerArtworkBinary::wire_in_svg,NativeMixerArtworkBinary::wire_in_svgSize)),
          wire_in_dot(svg(NativeMixerArtworkBinary::wire_in_dot_svg,NativeMixerArtworkBinary::wire_in_dot_svgSize)),
          wireLevelMask(svg(NativeMixerArtworkBinary::wire_level_webview_svg,NativeMixerArtworkBinary::wire_level_webview_svgSize)->getOutlineAsPath()) {
        (void)sharedFaderShadow();
        (void)sharedSatinBrushedGrain();
        remoteRailRoute=etchedRailGlyph(*rail_route);remoteRailFx=etchedRailGlyph(*rail_fx);remoteRailWire=etchedRailGlyph(*rail_wire);
        if (keys.getWidth()!=228 || keys.getHeight()!=90 || pfl.getWidth()!=114 || pfl.getHeight()!=30)
            throw std::runtime_error("Invalid hardware atlas dimensions");
        for (int row=0;row<3;++row)
            for(int col=0;col<4;++col)
                keyCells[static_cast<size_t>(row*4+col)]=keys.getClippedImage({col*57,row*30,57,30}).createCopy();
        for(int col=0;col<2;++col)
            pflCells[static_cast<size_t>(col)]=pfl.getClippedImage({col*57,0,57,30}).createCopy();
    }
    HardwareArtwork(const HardwareArtwork&)=delete;
    HardwareArtwork& operator=(const HardwareArtwork&)=delete;
    const juce::Image& face(KeyKind kind, KeyFace state) const {
        const auto c=cell(kind,state);
        if(!c) throw std::invalid_argument("Invalid hardware key face");
        return c->pflAtlas ? pflCells[static_cast<size_t>(c->column)]
                           : keyCells[static_cast<size_t>(c->row*4+c->column)];
    }
    const juce::Image& cap(bool main) const noexcept {return main?rose:silver;}
    void drawFaderCap(juce::Graphics& g,juce::Point<float> centre,bool main)const{
        // A static shared mask for the WebView 20px cast and 4px contact
        // shadows. Drag only translates the mask and original cap.
        const auto bounds=juce::Rectangle<float>(27,54).withCentre(centre);
        g.setOpacity(1.f);
        const auto& shadow=sharedFaderShadow();
        g.drawImageAt(shadow,juce::roundToInt(bounds.getX())-12,juce::roundToInt(bounds.getY()));
        drawImage(g,cap(main),bounds);
    }
    const juce::Image& panCap() const noexcept {return pan;}
    const juce::Image& gainKnob() const noexcept {return gain;}
    // Per-view material only; role/authorization lives in NativeMixerBank.
    // Local and remote surfaces own independent artwork and cache their decks.
    void setSilverSkin(bool enabled) noexcept { silverSkin_=enabled; }
    bool silverSkin()const noexcept{return silverSkin_;}
    void drawRemoteBody(juce::Graphics& g,juce::Rectangle<int> b,juce::Point<int> grainOrigin={})const{
        if(b.isEmpty())return;
        paintSatinMetal(g,b.toFloat(),MetalFace::chassis,true,grainOrigin);
    }
    void drawLocalBody(juce::Graphics& g,juce::Rectangle<int> b,juce::Point<int> grainOrigin={})const{
        if(!b.isEmpty())paintSatinMetal(g,b.toFloat(),MetalFace::chassis,false,grainOrigin);
    }
    void drawChassisMaterial(juce::Graphics& g,juce::Rectangle<int> b,juce::Point<int> grainOrigin={})const{
        if(silverSkin_)drawRemoteBody(g,b,grainOrigin);else drawLocalBody(g,b,grainOrigin);
    }
    // Shipped WebView --armix-chassis: one unbroken grain/tint on each
    // strip. Individual controls seat into the plate; they do not repaint
    // the entire plate with a new dark gradient on every row.
    void drawConsoleChassis(juce::Graphics& g,juce::Rectangle<int> b,juce::Point<int> grainOrigin={})const{
        if(b.isEmpty())return;
        drawChassisMaterial(g,b,grainOrigin);
        g.setColour(juce::Colour(silverSkin_?0xff797b7d:0xff1d1e1f));
        g.drawVerticalLine(b.getRight()-1,float(b.getY()),float(b.getBottom()));
    }
    // Same original tile, base and translucent tint stops as approved satin fader deck.
    // Reuse its decoded grain for the cached fader deck and strip control plates.
    void drawFaderMetal(juce::Graphics& g,juce::Rectangle<int> bounds,bool continuousControls=false) const {
        g.setColour(juce::Colour(0xff282b2e));g.fillRect(bounds);
        // Panels in the control bank share the strip's fixed tile origin:
        // moving section boundaries can't accidentally phase-shift its grain.
        g.setTiledImageFill(grain,continuousControls?0:bounds.getX(),continuousControls?0:bounds.getY(),1.0f);g.fillRect(bounds);
        juce::ColourGradient tint(juce::Colour(continuousControls?0xcd232629:0xe0232629),0,float(bounds.getY()),
                                  juce::Colour(continuousControls?0xc826292c:0xdd26292c),0,float(bounds.getBottom()),false);
        const auto mid=juce::Colour(continuousControls?0xc4292c2f:0xd9292c2f);
        tint.addColour(0.14,mid);
        tint.addColour(0.90,mid);
        g.setGradientFill(tint);g.fillRect(bounds);
        g.setColour(juce::Colour(0x99060708));g.drawHorizontalLine(bounds.getY(),float(bounds.getX()),float(bounds.getRight()));
    }
    // Assembled WebView --armix-fader-seat: the entire deck sits below
    // the switch socket, independently of the smaller fader travel pocket.
    // Painted into the cached deck; no blur or repaint work on meter ticks.
    void drawFaderDeck(juce::Graphics& g,juce::Rectangle<int> b,juce::Point<int> grainOrigin={})const{
        if(b.isEmpty())return;
        paintSatinMetal(g,b.toFloat(),MetalFace::seat,silverSkin_,grainOrigin);
        g.setColour(juce::Colour(0xff101214));
        g.fillRect(b.removeFromTop(1));
        if(b.isEmpty())return;
        g.setColour(juce::Colour(0x2472777b));
        g.fillRect(b.removeFromBottom(1));
        if(b.isEmpty())return;
        g.drawVerticalLine(b.getRight()-1,float(b.getY()),float(b.getBottom()));
        const auto ceiling=b.withHeight(std::min(8,b.getHeight())).toFloat();
        juce::ColourGradient top(juce::Colour(0xd0060708),ceiling.getTopLeft(),
                                  juce::Colour(0x00060708),ceiling.getBottomLeft(),false);
        top.addColour(.25,juce::Colour(0x72060708));
        top.addColour(.50,juce::Colour(0x2d060708));
        top.addColour(.75,juce::Colour(0x0e060708));
        g.setGradientFill(top);g.fillRect(ceiling);
        const auto wall=b.withWidth(std::min(5,b.getWidth())).toFloat();
        juce::ColourGradient side(juce::Colour(0xb2090b0c),wall.getTopLeft(),
                                   juce::Colour(0x00090b0c),wall.getTopRight(),false);
        side.addColour(.40,juce::Colour(0x50090b0c));
        side.addColour(.70,juce::Colour(0x1e090b0c));
        g.setGradientFill(side);g.fillRect(wall);
    }
    // WebView --armix-panel and --armix-inset. The switch strip shares
    // the chassis grain, with a shallow seat instead of a solid white edge.
    void drawSwitchSocket(juce::Graphics& g,juce::Rectangle<int> b,juce::Point<int> grainOrigin={}) const {
        if(b.isEmpty())return;
        paintSatinMetal(g,b.toFloat(),MetalFace::chassis,silverSkin_,grainOrigin);
        // Shallow mechanical seat: only neutral shadow, no other paint colour.
        g.setColour(juce::Colour(0x10000000));g.fillRect(b);
        rackEdges(g,b,0x66000000,0x66000000,0x27ffffff,0x28ffffff);
        if(b.getHeight()>2){
            g.setColour(juce::Colour(0x22ffffff));
            g.drawHorizontalLine(b.getBottom()-2,float(b.getX()+1),float(b.getRight()-1));
        }
    }
    // WebView --armix-wire-pocket / --armix-fader-seat measured from
    // the approved console: a machined recess below a mounted metal lip.
    void drawWireMount(juce::Graphics& g,juce::Rectangle<int> row,juce::Rectangle<int> tray,juce::Point<int> grainOrigin={}) const {
        if(row.isEmpty()||tray.isEmpty())return;
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(row);
        if(auto pocket=row.withTop(tray.getBottom());!pocket.isEmpty()){
            g.setColour(juce::Colour(0xff212426));g.fillRect(pocket);
            g.setTiledImageFill(grain,pocket.getX(),pocket.getY(),1.f);g.fillRect(pocket);
            juce::ColourGradient stain(juce::Colour(0xdf16191b),0,float(pocket.getY()),
                                       juce::Colour(0xd9222528),0,float(pocket.getBottom()),false);
            stain.addColour(.2,juce::Colour(0xcf222528));stain.addColour(.9,juce::Colour(0xcd24272a));
            g.setGradientFill(stain);g.fillRect(pocket);
            rackEdges(g,pocket,0xff17191b,0xff17191b,0xff17191b,0xff4c5053);
            // Figma WIRE tray 217:9601 / contact penumbra 225:7245.
            // A short optical lip and inset seat are independent of cable painting.
            const auto contact=pocket.withHeight(std::min(11,pocket.getHeight())).toFloat();
            juce::ColourGradient penumbra(juce::Colour(0x45000000),contact.getTopLeft(),
                                          juce::Colour(0x00000000),contact.getBottomLeft(),false);
            penumbra.addColour(.23,juce::Colour(0x47000000));
            penumbra.addColour(.52,juce::Colour(0x2b000000));
            penumbra.addColour(.8,juce::Colour(0x0f000000));
            g.setGradientFill(penumbra);g.fillRect(contact);
            auto shadow=pocket.removeFromTop(std::min(5,pocket.getHeight())).toFloat();
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xbf060708),shadow.getTopLeft(),
                 juce::Colour(0x00060708),shadow.getBottomLeft(),false));g.fillRect(shadow);
            auto side=pocket.removeFromLeft(std::min(4,pocket.getWidth())).toFloat();
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xa6090b0c),side.getTopLeft(),
                 juce::Colour(0x00090b0c),side.getTopRight(),false));g.fillRect(side);
        }
        paintSatinMetal(g,tray.toFloat(),MetalFace::chassis,silverSkin_,grainOrigin);
        rackEdges(g,tray,0x30ffffff,0x24000000,0x24000000,0x88000000);
    }
    // Assembled /preview/ FX rack v2: original 256x128 grain under the
    // same translucent material stops. Paint surfaces only; hitboxes stay
    // with the strip, and no SVG/PNG decode or surface allocation happens here.
    void drawInputFormat(juce::Graphics& g,juce::Rectangle<int> r,bool stereo)const{
        static const auto sprites=[]{
            const auto image=load(NativeMixerArtworkBinary::formathardware25x152x1_png,
                                  NativeMixerArtworkBinary::formathardware25x152x1_pngSize);
            if(image.getWidth()!=50||image.getHeight()!=15)
                throw std::runtime_error("Invalid M/ST atlas dimensions");
            return std::array{image.getClippedImage({0,0,25,15}).createCopy(),
                              image.getClippedImage({25,0,25,15}).createCopy()};
        }();
        const auto face=r.withSizeKeepingCentre(25,15);
        g.setOpacity(1.f);g.drawImageAt(sprites[stereo?1:0],face.getX(),face.getY());
    }
    // Original WebView 15px polarity glyph inside the 17px micro key.
    void drawPhase(juce::Graphics& g,juce::Rectangle<int> r,bool enabled,bool active,
                   bool hovered=false,bool down=false,bool focused=false)const{
        if(r.isEmpty()||!phase)return;
        const auto b=r.toFloat().withSizeKeepingCentre(17.f,17.f);
        const auto base=juce::Colour(active?0xff403328:0xff323638);
        juce::ColourGradient tint(base.brighter(hovered?.21f:.10f),b.getTopLeft(),
            base.darker(down?.52f:.28f),b.getBottomLeft(),false);
        g.setGradientFill(tint);g.fillRoundedRectangle(b,2.f);
        g.setColour(juce::Colour(0xff16191b));g.drawRoundedRectangle(b.reduced(.5f),1.5f,1.f);
        const auto glyph=b.withSizeKeepingCentre(15.f,15.f);
        if(active||focused){
            const auto light=juce::Colour(active?0xffffbe62:0xffa6d6e5);
            g.setGradientFill(juce::ColourGradient(light.withAlpha(active?.59f:.38f),b.getCentre(),
                light.withAlpha(0.f),juce::Point<float>{b.getRight(),b.getCentreY()},true));
            g.fillRoundedRectangle(b.reduced(1.f),1.5f);
        }
        // Preserve transparent padding in the original 14px viewBox.
        phase->draw(g,enabled?(active?1.f:.85f):.37f,
            juce::AffineTransform::scale(15.f/14.f).translated(glyph.getX(),glyph.getY()));
    }
    void drawRackPlate(juce::Graphics& g,juce::Rectangle<int> b)const{
        drawRackSurface(g,rackHeader,b);
    }
    void drawRackWell(juce::Graphics& g,juce::Rectangle<int> b)const{
        drawRackSurface(g,rackWell,b,true);
    }
    // GAIN lives inside the same continuous metal face, independent of
    // the selected chassis skin. Use neutral optical relief only: no
    // secondary grain, opaque plate, outline, or blur in each strip paint.
    static void drawGainWell(juce::Graphics& g,juce::Rectangle<int> b){
        if(b.isEmpty())return;
        static const auto ramp=[](const auto& levels,bool vertical,bool light){
            const int n=int(levels.size());
            juce::Image im(juce::Image::ARGB,vertical?1:n,vertical?n:1,true);
            const auto shade=juce::uint8(light?255:0);
            for(int i=0;i<n;++i)
                im.setPixelAt(vertical?0:i,vertical?i:0,
                    juce::Colour(shade,shade,shade,juce::uint8(levels[std::size_t(i)])));
            return im;
        };
        static const auto top=ramp(std::array{152,112,78,51,31,17,7,0},true,false);
        static const auto left=ramp(std::array{116,78,47,25,11,0},false,false);
        static const auto right=ramp(std::array{0,7,22},false,true);
        static const auto bottom=ramp(std::array{0,9,30},true,true);
        juce::Graphics::ScopedSaveState state(g);
        g.setColour(juce::Colour(0x16000000));g.fillRect(b);
        g.setOpacity(1.f);
        g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
        const auto draw=[&](const juce::Image& im,juce::Rectangle<int> r){
            if(!r.isEmpty())g.drawImage(im,r.getX(),r.getY(),r.getWidth(),r.getHeight(),
                                       0,0,im.getWidth(),im.getHeight());
        };
        draw(right,b.withLeft(b.getRight()-std::min(right.getWidth(),b.getWidth())));
        draw(bottom,b.withTop(b.getBottom()-std::min(bottom.getHeight(),b.getHeight())));
        draw(top,b.withHeight(std::min(top.getHeight(),b.getHeight())));
        draw(left,b.withWidth(std::min(left.getWidth(),b.getWidth())));
    }
    void drawRackSlot(juce::Graphics& g,juce::Rectangle<int> b,bool effective)const{
        drawRackSurface(g,effective?rackRowOn:rackRowOff,b);
    }
    void drawRackAdd(juce::Graphics& g,juce::Rectangle<int> b)const{
        drawRackSurface(g,rackAdd,b);
    }
    // Shared console metal for first-party utility cards and SVG menu shells.
    // juce::Image shares the decoded pixels; no per-window decode or blur.
    static const juce::Image& sharedConsoleGrain(){
        static const auto grainImage=load(NativeMixerArtworkBinary::grain_png,NativeMixerArtworkBinary::grain_pngSize);
        return grainImage;
    }
    static void drawPopupChassis(juce::Graphics& g,juce::Rectangle<int> b){
        if(b.isEmpty())return;
        juce::Graphics::ScopedSaveState state(g);
        g.setColour(juce::Colour(0xff282b2e));g.fillRect(b);
        g.setTiledImageFill(sharedConsoleGrain(),b.getX(),b.getY(),1.f);g.fillRect(b);
        juce::ColourGradient tint(juce::Colour(0xe0232629),0,float(b.getY()),juce::Colour(0xdd26292c),0,float(b.getBottom()),false);
        tint.addColour(.14,juce::Colour(0xd9292c2f));tint.addColour(.90,juce::Colour(0xd9292c2f));
        g.setGradientFill(tint);g.fillRect(b);
    }
    // Same approved grain tile, elevated chassis and recessed utility well.
    // Uses the already-decoded artwork; no secondary image cache/blur surfaces.
    void drawUtilityMetal(juce::Graphics& g,juce::Rectangle<int> b,bool inset=false)const{
        if(b.isEmpty())return;
        juce::Graphics::ScopedSaveState state(g);
        if(!inset){drawPopupChassis(g,b);return;}
        juce::ColourGradient tint(juce::Colour(0xff22272b),0,float(b.getY()),
            juce::Colour(0xff303539),0,float(b.getBottom()),false);
        tint.addColour(.19,juce::Colour(0xff2b3034));
        g.setGradientFill(tint);g.fillRect(b);
        g.setTiledImageFill(grain,b.getX(),b.getY(),.24f);g.fillRect(b);
        g.setColour(juce::Colour(0xff151a1d));g.drawRoundedRectangle(b.toFloat().reduced(.5f),4.f,1.f);
        g.setColour(juce::Colour(0x55000000));g.drawHorizontalLine(b.getY()+1,float(b.getX()+4),float(b.getRight()-4));
    }
    void drawFaderPocket(juce::Graphics& g,juce::Rectangle<float> bounds,juce::Point<int> grainOrigin={}) const {
        juce::Graphics::ScopedSaveState saved(g);
        juce::Path mask;mask.addRoundedRectangle(bounds,3.0f);
        g.reduceClipRegion(mask);
        paintSatinMetal(g,bounds,MetalFace::pocket,silverSkin_,grainOrigin);
        // Directional inset contact shadows and a grazing reflection on the
        // opposing lip. This is baked into the existing static fader deck;
        // no blur image, extra allocation or work on meter/drag updates.
        const float wall=std::min(4.f,bounds.getWidth()*.18f);
        const auto left=bounds.withWidth(wall);
        const auto top=bounds.withHeight(std::min(6.f,bounds.getHeight()));
        const auto right=bounds.withLeft(bounds.getRight()-wall);
        const auto bottom=bounds.withTop(bounds.getBottom()-std::min(3.f,bounds.getHeight()));
        juce::ColourGradient leftShade(juce::Colour(0xb8000000),left.getTopLeft(),
            juce::Colour(0x00000000),left.getTopRight(),false);
        leftShade.addColour(.35,juce::Colour(0x72000000));
        g.setGradientFill(leftShade);g.fillRect(left);
        juce::ColourGradient topShade(juce::Colour(0xc6000000),top.getTopLeft(),
            juce::Colour(0x00000000),top.getBottomLeft(),false);
        topShade.addColour(.3,juce::Colour(0x76000000));
        g.setGradientFill(topShade);g.fillRect(top);
        juce::ColourGradient rightLip(juce::Colour(0x00000000),right.getTopLeft(),
            juce::Colour(0x368e959a),right.getTopRight(),false);
        g.setGradientFill(rightLip);g.fillRect(right);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0x00000000),bottom.getTopLeft(),
            juce::Colour(0x50878f95),bottom.getBottomLeft(),false));g.fillRect(bottom);
        g.setColour(juce::Colour(0x9c080a0c));g.drawRoundedRectangle(bounds.reduced(.5f),3,1);
        g.setColour(juce::Colour(0xff51565a));
        g.drawHorizontalLine(int(bounds.getBottom())-1,bounds.getX()+3,bounds.getRight()-3);
    }
    void drawRail(juce::Graphics& g,bool effects,juce::Rectangle<float> bounds)const{
        (effects?fx:route)->drawWithin(g,bounds,juce::RectanglePlacement::centred,1.f);
    }
    void drawSectionGlyph(juce::Graphics& g, int section, juce::Point<float> centre) const {
        const auto* glyph=silverSkin_?(section==2?remoteRailWire.get():section==1?remoteRailFx.get():remoteRailRoute.get()):
            (section==2?rail_wire.get():section==1?rail_fx.get():rail_route.get());
        drawExactGlyph(g,glyph,centre,16.f);
    }
    void drawWireFaces(juce::Graphics& g,juce::Point<float> out,juce::Point<float> in,
                       juce::Point<float> level,juce::Colour fill,float angle)const{
        drawExactGlyph(g,wire_out.get(),out,12.f);
        drawExactGlyph(g,wire_in.get(),in,28.f);
        drawExactGlyph(g,wire_in_dot.get(),in,9.f);
        g.setColour(fill);
        g.fillPath(wireLevelMask,juce::AffineTransform::translation(-400.f,-400.f)
            .scaled(20.f/800.f).rotated(angle).translated(level.x,level.y));
    }
    static void drawImage(juce::Graphics& g,const juce::Image& image,juce::Rectangle<float> b) {
        g.drawImage(image,b,juce::RectanglePlacement::stretchToFit);
    }
    void drawKey(juce::Graphics& g,KeyKind kind,KeyFace state,Rect bounds) const {
        const auto b=keyFaceBounds(bounds);
        drawImage(g,face(kind,state),{b.x,b.y,b.w,b.h});
    }
private:
    static const juce::Image& sharedFaderShadow(){
        static const auto shadow=[] {
            juce::Image image(juce::Image::ARGB,51,90,true);
            const auto coverage=[](float p,float a,float b,float sigma){
                const float s=sigma*1.41421356f;
                return .5f*(std::erf((b-p)/s)-std::erf((a-p)/s));
            };
            for(int y=0;y<image.getHeight();++y){
                const float castY=coverage(y+.5f,21.f,73.f,5.f)*.80f;
                const float contactY=coverage(y+.5f,8.f,54.f,1.5f)*.67f;
                for(int x=0;x<image.getWidth();++x){
                    const float px=x-11.5f;
                    const float cast=castY*coverage(px,1.f,26.f,5.f);
                    const float contact=contactY*coverage(px,4.f,23.f,1.5f);
                    image.setPixelAt(x,y,juce::Colours::black.withAlpha(cast+contact*(1.f-cast)));
                }
            }
            return image;
        }();
        return shadow;
    }
    static void drawExactGlyph(juce::Graphics& g,const juce::Drawable* glyph,juce::Point<float> c,float size){
        if(glyph)glyph->drawWithin(g,juce::Rectangle<float>(size,size).withCentre(c),
                                  juce::RectanglePlacement::centred,1.f);
    }
    enum class MetalFace {chassis,seat,pocket};
    // Original, deterministic anisotropic scratch texture. Long horizontal
    // strokes, no isotropic speckle, no copied reference pixels. Construct
    // once on artwork construction; both mixer material views share the tile.
    static const juce::Image& sharedSatinBrushedGrain(){
        static const auto tile=[]{
            constexpr int w=256,h=320;
            juce::Image image(juce::Image::ARGB,w,h,true);
            juce::Image::BitmapData pixels(image,juce::Image::BitmapData::writeOnly);
            std::uint32_t state=0x57a19b2du;
            const auto noise=[&](int span){
                state^=state<<13;state^=state>>17;state^=state<<5;
                return int(state%std::uint32_t(span*2+1))-span;
            };
            for(int y=0;y<h;++y){
                const int strand=noise(22);
                std::array<int,5> streak{};
                for(auto& v:streak)v=noise(8);
                for(int x=0;x<w;++x){
                    const int zone=x/64,offset=x%64;
                    const float frac=float(offset)/64.f;
                    const float eased=frac*frac*(3.f-2.f*frac);
                    const int shift=juce::roundToInt(float(streak[std::size_t(zone)])+
                        eased*float(streak[std::size_t(zone+1)]-streak[std::size_t(zone)]));
                    const int grainValue=std::clamp(strand+shift,-28,28);
                    const auto a=juce::uint8(std::abs(grainValue));
                    const auto rgb=juce::uint8(grainValue>=0?255:0);
                    pixels.setPixelColour(x,y,juce::Colour::fromRGBA(rgb,rgb,rgb,a));
                }
            }
            return image;
        }();
        return tile;
    }
    static std::unique_ptr<juce::Drawable> etchedRailGlyph(const juce::Drawable& source){
        auto copy=source.createCopy();
        if(copy&&!copy->replaceColour(juce::Colour(0xffcadae2),juce::Colour(0xff293032))){
            copy->replaceColour(juce::Colour(0xf0cadae2),juce::Colour(0xf0293032));
            copy->replaceColour(juce::Colour(0xc2cadae2),juce::Colour(0xc2293032));
        }
        return copy;
    }
    static void paintSatinMetal(juce::Graphics& g,juce::Rectangle<float> b,MetalFace face,bool remote,
                                juce::Point<int> grainOrigin={}){
        if(b.isEmpty())return;
        juce::Graphics::ScopedSaveState state(g);
        // A single continuous metal base per skin. Only neutral shadow
        // distinguishes the recessed deck and pocket from the exposed body;
        // separate vertical gradients used to introduce obvious patchwork.
        g.setColour(juce::Colour(remote?0xffa6a8aa:0xff303132));g.fillRect(b);
        // A very broad neutral satin reflection is in bank space (the same
        // origin as the brush), so independently painted children never
        // restart the reflection or create alternating coloured patches.
        const float globalTop=float(grainOrigin.y);
        juce::ColourGradient sheen(juce::Colour(0x08ffffff),0,globalTop,
                                  juce::Colour(0x09000000),0,globalTop+1024.f,false);
        sheen.addColour(.38,juce::Colour(0x03ffffff));sheen.addColour(.64,juce::Colour(0x00000000));
        g.setGradientFill(sheen);g.fillRect(b);
        g.setTiledImageFill(sharedSatinBrushedGrain(),grainOrigin.x,grainOrigin.y,remote?1.f:.32f);g.fillRect(b);
        if(face!=MetalFace::chassis){
            const auto shadow=face==MetalFace::seat?(remote?0x22000000u:0x30000000u):
                (remote?0x69000000u:0x7a000000u);
            g.setColour(juce::Colour(shadow));g.fillRect(b);
        }
    }
    void paintRackMaterial(juce::Graphics& g,juce::Rectangle<int> b,std::uint32_t base,
                           std::uint32_t top,std::uint32_t bottom,
                           std::optional<juce::Colour> middle={})const{
        juce::Graphics::ScopedSaveState state(g);
        g.setColour(juce::Colour(base));g.fillRect(b);
        g.setTiledImageFill(grain,b.getX(),b.getY(),1.f);g.fillRect(b);
        if(top==bottom){g.setColour(juce::Colour(top));}
        else{
            juce::ColourGradient tint(juce::Colour(top),0,float(b.getY()),
                juce::Colour(bottom),0,float(b.getBottom()),false);
            if(middle)tint.addColour(.4,*middle);
            g.setGradientFill(tint);
        }
        g.fillRect(b);
    }
    static void rackEdges(juce::Graphics& g,juce::Rectangle<int> b,
                          std::uint32_t top,std::uint32_t left,
                          std::uint32_t right,std::uint32_t bottom){
        g.setColour(juce::Colour(left));
        g.drawVerticalLine(b.getX(),float(b.getY()),float(b.getBottom()));
        g.setColour(juce::Colour(right));
        g.drawVerticalLine(b.getRight()-1,float(b.getY()),float(b.getBottom()));
        g.setColour(juce::Colour(top));
        g.drawHorizontalLine(b.getY(),float(b.getX()),float(b.getRight()));
        g.setColour(juce::Colour(bottom));
        g.drawHorizontalLine(b.getBottom()-1,float(b.getX()),float(b.getRight()));
    }
    // Original Figma layers are exported without labels or controls.
    // Scale only the interior; maintain the original bevel/shadow at each DPI.
    static void drawRackSurface(juce::Graphics& g,const juce::Image& im,juce::Rectangle<int> b,
                                bool naturalGrain=false){
        if(b.isEmpty())return;
        const int sw=im.getWidth(),sh=im.getHeight();
        // Keep the untouched raster at the Figma reference dimensions.
        // When only one axis changes, do not split the other: its texels
        // already line up, and drawing adjacent scaled tiles can add seams.
        if(sw==b.getWidth()&&sh==b.getHeight()){
            g.drawImageAt(im,b.getX(),b.getY());
            return;
        }
        const int x=sw==b.getWidth()?0:juce::jmin(5,sw/3,b.getWidth()/3);
        const int y=sh==b.getHeight()?0:juce::jmin(5,sh/3,b.getHeight()/3);
        const std::array sx{0,x,sw-x,sw},sy{0,y,sh-y,sh};
        const std::array dx{b.getX(),b.getX()+x,b.getRight()-x,b.getRight()},
                         dy{b.getY(),b.getY()+y,b.getBottom()-y,b.getBottom()};
        for(std::size_t i=0;i<3;++i)for(std::size_t j=0;j<3;++j){
            const int dw=dx[i+1]-dx[i],dh=dy[j+1]-dy[j];
            if(!dw||!dh)continue;
            const int iw=sx[i+1]-sx[i],ih=sy[j+1]-sy[j];
            if(!naturalGrain){
                g.drawImage(im,dx[i],dy[j],dw,dh,sx[i],sy[j],iw,ih);
                continue;
            }
            // Resizing the Figma well with filtering averages away its
            // low-contrast texture at compact sizes. Crop or repeat the
            // existing texels instead, keeping the inset edges anchored.
            const int ox=std::max(0,(iw-dw)/2),oy=std::max(0,(ih-dh)/2);
            for(int yy=0;yy<dh;yy+=ih)
                for(int xx=0;xx<dw;xx+=iw){
                    const int w=std::min(iw,dw-xx),h=std::min(ih,dh-yy);
                    g.drawImage(im,dx[i]+xx,dy[j]+yy,w,h,sx[i]+ox,sy[j]+oy,w,h);
                }
        }
    }
    static juce::Image load(const void* bytes,int size) {
        auto image=juce::ImageFileFormat::loadFrom(bytes,static_cast<size_t>(size));
        if(!image.isValid()) throw std::runtime_error("Invalid original hardware PNG");
        return image;
    }
    static std::unique_ptr<juce::Drawable> svg(const char* bytes,int size) {
        auto xml=juce::parseXML(juce::String::fromUTF8(bytes,size));
        auto drawable=xml?juce::Drawable::createFromSVG(*xml):nullptr;
        if(!drawable) throw std::runtime_error("Invalid source rail SVG");
        return drawable;
    }
    bool silverSkin_=false;
    const juce::Image keys,pfl,silver,rose,pan,gain,grain,rackHeader,rackWell,rackRowOn,rackRowOff,rackAdd;
    std::array<juce::Image,12> keyCells;
    std::array<juce::Image,2> pflCells;
    const std::unique_ptr<juce::Drawable> route,fx,phase;
    const std::unique_ptr<juce::Drawable> rail_route,rail_fx,rail_wire,wire_out,wire_in,wire_in_dot;
    std::unique_ptr<juce::Drawable> remoteRailRoute,remoteRailFx,remoteRailWire;
    const juce::Path wireLevelMask;
};

// Native button emits intent only. Accepted projection is the only setter
// of the hardware face; no optimistic toggle, duplicate graph or fake ACK.
// Caller owns channel identity/revision, pending lifetime and command routing.
// Channel identity and raster geometry are the same for regular and dedicated strips.
struct ChannelIdentityFace {
    juce::String name, icon, badge;
    juce::Colour accent{0xff50a7bb};
    bool operator==(const ChannelIdentityFace&) const = default;
};
inline ChannelIdentityFace channelIdentityFace(const juce::String& name,const juce::String& icon,
                                                const juce::String& role,const juce::String& colour,
                                                unsigned ordinal=0){
    const auto badge=role=="MAIN"?juce::String("MASTER"):role=="MONITOR"?juce::String("MONITOR"):
        ordinal?"CH "+juce::String(ordinal).paddedLeft('0',2):
        role=="GROUP"?juce::String("BUS"):role=="FX_RETURN"?juce::String("FX"):juce::String("CH");
    return {name,icon,badge,
            colour.isNotEmpty()?juce::Colour::fromString("ff"+colour.substring(1)):
                juce::Colour(role=="MAIN"?0xff9c6276:0xff50a7bb)};
}
// WebView Beta.2 mixer-chrome-material.css and Figma 37:3995 / 37:4191.
inline void paintChannelIdentityPlate(juce::Graphics& g,juce::Rectangle<int> r,juce::Colour accent,
                                      bool footer,bool selected=false){
    if(r.isEmpty())return;
    const int seam=footer?3:2;
    juce::Graphics::ScopedSaveState scoped(g);
    if(footer){
        juce::Path silhouette;silhouette.addRoundedRectangle(r.toFloat(),1.f);
        g.reduceClipRegion(silhouette);
    }
    if(footer&&selected){g.setColour(juce::Colour(0xff344850));g.fillRect(r);}
    else{
        const auto top=accent.interpolatedWith(juce::Colour(footer?0xff1c3540:0xff1f3946),footer?.26f:.22f);
        const auto bottom=accent.interpolatedWith(juce::Colour(footer?0xff091820:0xff07131b),footer?.49f:.44f);
        g.setGradientFill(juce::ColourGradient(top,0,float(r.getY()),bottom,0,float(r.getBottom()),false));
        g.fillRect(r);
    }
    g.setColour(juce::Colour(footer?0x3dffffff:0x36ffffff));
    g.fillRect(r.withHeight(1));
    g.setColour(juce::Colour(footer?0x66000000:0x88000000));
    g.fillRect(r.withTop(r.getBottom()-seam-1).withHeight(1));
    g.setColour(accent);g.fillRect(r.withTop(r.getBottom()-seam));
}
// Alpha masks are decoded/clipped once, on the GUI thread. The mixer then
// uses the same tint and geometry in the picker and both channel captions.
inline constexpr int instrumentIconCell=48, instrumentIconColumns=7, instrumentIconRows=3;
static_assert(appearance::instrumentIcons.size()<=instrumentIconColumns*instrumentIconRows);
inline const auto& instrumentIconPngCells(){
    static const auto cells=[]{
        std::array<juce::Image,appearance::instrumentIcons.size()> out;
        const auto atlas=juce::ImageCache::getFromMemory(NativeMixerArtworkBinary::instrument_icons_png,
                                                       NativeMixerArtworkBinary::instrument_icons_pngSize);
        if(!atlas.isValid()||atlas.getWidth()!=instrumentIconColumns*instrumentIconCell||
           atlas.getHeight()!=instrumentIconRows*instrumentIconCell)return out;
        for(std::size_t i=0;i<out.size();++i)
            out[i]=atlas.getClippedImage({int(i%instrumentIconColumns)*instrumentIconCell,
                                         int(i/instrumentIconColumns)*instrumentIconCell,
                                         instrumentIconCell,instrumentIconCell});
        return out;
    }();
    return cells;
}
inline bool paintInstrumentIcon(juce::Graphics& g,const juce::String& id,
                                juce::Rectangle<int> box,float pixels=15.f){
    if(!id.startsWith("inst:"))return false;
    const auto i=appearance::findInstrumentIcon(id.toRawUTF8());
    if(i>=appearance::instrumentIcons.size()||box.isEmpty())return false;
    const auto size=std::min(pixels,float(std::min(box.getWidth(),box.getHeight())));
    if(size<=0.f)return false;
    const auto& mask=instrumentIconPngCells()[i];
    if(mask.isValid()){
        g.drawImage(mask,box.toFloat().withSizeKeepingCentre(size,size),juce::RectanglePlacement::centred,true);
        return true;
    }
    // Keep an exact vector fallback if an embedded resource cannot decode.
    static const auto paths=[]{
        std::array<juce::Path,appearance::instrumentIcons.size()> out;
        for(std::size_t index=0;index<out.size();++index)
            out[index]=juce::Drawable::parseSVGPath(appearance::instrumentIcons[index].svgPath);
        return out;
    }();
    const float zoom=size/24.f;
    const auto center=box.toFloat().getCentre();
    g.strokePath(paths[i],juce::PathStrokeType(1.65f*zoom,juce::PathStrokeType::curved,
                juce::PathStrokeType::rounded),juce::AffineTransform::scale(zoom).translated(
                    center.x-12.f*zoom,center.y-12.f*zoom));
    return true;
}
// Legacy Unicode values remain readable on the wire, but OS emoji font
// availability must not decide whether a channel's glyph is visible.
inline bool paintChannelIdentityGlyph(juce::Graphics& g,const juce::String& id,
                                      juce::Rectangle<int> box,float pixels){
    if(box.isEmpty())return false;
    if(paintInstrumentIcon(g,id,box,pixels))return true;
    const std::string_view symbol(id.toRawUTF8());
    if(symbol=="\xF0\x9F\x8E\x99")return paintInstrumentIcon(g,"inst:mic",box,pixels);
    if(symbol=="\xF0\x9F\x8E\xB8")return paintInstrumentIcon(g,"inst:acoustic-guitar",box,pixels);
    if(symbol=="\xF0\x9F\x8E\xB9")return paintInstrumentIcon(g,"inst:keyboard",box,pixels);
    if(symbol=="\xF0\x9F\xA5\x81")return paintInstrumentIcon(g,"inst:snare",box,pixels);
    static const std::array paths{
        juce::Drawable::parseSVGPath("M10 17 V5 L18 3 V8 L10 10 M10 17 C10 13 3 14 3 18 C3 22 10 21 10 17 Z"),
        juce::Drawable::parseSVGPath("M9 17 V6 L20 3 V14 M9 10 L20 7 M9 17 C9 13 3 14 3 18 C3 22 9 21 9 17 Z M20 14 C20 10 14 11 14 15 C14 19 20 18 20 14 Z"),
        juce::Drawable::parseSVGPath("M9 17 V6 L20 3 V14 M9 10 L20 7 M9 13 L20 10 M9 17 C9 13 3 14 3 18 C3 22 9 21 9 17 Z M20 14 C20 10 14 11 14 15 C14 19 20 18 20 14 Z"),
        juce::Drawable::parseSVGPath("M4 15 V12 C4 2 20 2 20 12 V15 M4 14 H7 V20 H4 Z M17 14 H20 V20 H17 Z"),
        juce::Drawable::parseSVGPath("M5 3 V21 M12 3 V21 M19 3 V21 M2 8 H8 M9 16 H15 M16 10 H22"),
        juce::Drawable::parseSVGPath("M12 3 A9 9 0 1 0 12 21 A9 9 0 1 0 12 3 M12 9 A3 3 0 1 0 12 15 A3 3 0 1 0 12 9"),
        juce::Drawable::parseSVGPath("M12 3 A9 9 0 1 0 12 21 A9 9 0 1 0 12 3 M12 6 A6 6 0 1 0 12 18 A6 6 0 1 0 12 6"),
        juce::Drawable::parseSVGPath("M4 4 H20 V20 H4 Z M12 4 V20 M4 12 H20")
    };
    static constexpr std::array<std::string_view,8> keys{
        "\xE2\x99\xA9","\xE2\x99\xAB","\xE2\x99\xAC","\xF0\x9F\x8E\xA7",
        "\xE2\x96\xA5","\xE2\x97\x89","\xE2\x97\x8E","\xE2\x8A\x9E"};
    const auto i=std::find(keys.begin(),keys.end(),symbol);
    if(i==keys.end()&&!symbol.empty())return false;
    const auto& path=paths[i==keys.end()?0:std::size_t(i-keys.begin())];
    const float zoom=std::min(pixels,float(std::min(box.getWidth(),box.getHeight())))/24.f;
    const auto center=box.toFloat().getCentre();
    g.strokePath(path,juce::PathStrokeType(1.65f*zoom,juce::PathStrokeType::curved,
                juce::PathStrokeType::rounded),juce::AffineTransform::scale(zoom).translated(
                    center.x-12.f*zoom,center.y-12.f*zoom));
    return true;
}
inline void paintIdentityCaption(juce::Graphics& g,const juce::String& text,juce::Rectangle<int> box,
                                 juce::Justification justify,juce::Colour colour){
    g.setColour(juce::Colour(0x99000000));
    g.drawFittedText(text,box.translated(0,1),justify,1,1.f);
    g.setColour(colour);g.drawFittedText(text,box,justify,1,1.f);
}
inline void paintChannelIdentityHeader(juce::Graphics& g,juce::Rectangle<int> r,const ChannelIdentityFace& face){
    paintChannelIdentityPlate(g,r,face.accent,false);
    auto text=r.withTrimmedBottom(2).reduced(6,0);
    const auto icon=text.removeFromRight(19).withSizeKeepingCentre(19,22);
    text.removeFromRight(5);
    const auto badge=text.removeFromLeft(face.badge=="MASTER"?45:face.badge=="MONITOR"?52:32);
    text.removeFromLeft(5);
    static const auto badgeFont=armix::ui::EmbeddedInterLookAndFeel::cssSize(10.f,true);
    g.setFont(badgeFont);
    paintIdentityCaption(g,face.badge,badge,juce::Justification::centredLeft,juce::Colour(0xe3f3f9fb));
    static const auto nameFont=armix::ui::EmbeddedInterLookAndFeel::cssSize(12.5f,true);
    g.setFont(nameFont);
    paintIdentityCaption(g,face.name,text,juce::Justification::centred,juce::Colour(0xfff3f9fb));
    // Stable vector glyphs for supported IDs; font fallback only for unknown symbols.
    static const auto symbolFont=juce::Font(juce::FontOptions("Segoe UI Symbol","Regular",14.f).withPointHeight(14.f));
    g.setFont(symbolFont);g.setColour(juce::Colours::white);
    if(!paintChannelIdentityGlyph(g,face.icon,icon,14.f))
        g.drawFittedText(face.icon,icon,juce::Justification::centred,1);
}
inline void paintChannelIdentityFooter(juce::Graphics& g,juce::Rectangle<int> r,const ChannelIdentityFace& face,
                                       bool inBank=false,bool selected=false){
    const auto plate=r.withTrimmedBottom(2).reduced(2,0).withTrimmedTop(inBank?0:12);
    paintChannelIdentityPlate(g,plate,face.accent,true,selected);
    auto caption=plate.withTrimmedTop(1).withTrimmedBottom(3);
    const auto icon=caption.removeFromRight(23).withWidth(21);
    static const auto nameFont=armix::ui::EmbeddedInterLookAndFeel::cssSize(12.5f,true);
    g.setFont(nameFont);
    paintIdentityCaption(g,face.name,caption.withTrimmedLeft(6).withTrimmedRight(2),
                         juce::Justification::centred,juce::Colour(0xfff6fbff));
    static const auto symbolFont=juce::Font(juce::FontOptions("Segoe UI Symbol","Regular",15.f).withPointHeight(15.f));
    g.setColour(juce::Colours::white);g.setFont(symbolFont);
    if(!paintChannelIdentityGlyph(g,face.icon,icon,15.f))
        g.drawFittedText(face.icon,icon,juce::Justification::centred,1);
}

class HardwareKey final : public juce::Button {
public:
    HardwareKey(const HardwareArtwork& assets,KeyKind kind,juce::String label)
        : juce::Button(label),artwork(assets),type(kind),
          accepted(kind==KeyKind::tap?KeyFace::pre:KeyFace::off) {
        setTitle(label);
        setClickingTogglesState(false);
        setWantsKeyboardFocus(true);
        if(isStripToggle())setMouseClickGrabsKeyboardFocus(false);
    }
    void mouseDown(const juce::MouseEvent& e) override {if(!e.mods.isPopupMenu())juce::Button::mouseDown(e);}
    void mouseDrag(const juce::MouseEvent& e) override {if(!e.mods.isPopupMenu())juce::Button::mouseDrag(e);}
    bool setAcceptedFace(KeyFace next) {
        if(!cell(type,next)) return false;
        if(next==accepted) return true;
        accepted=next;
        if(type!=KeyKind::tap)
            setToggleState(next==KeyFace::on,juce::dontSendNotification);
        repaint();
        return true;
    }
    KeyFace acceptedFace() const noexcept {return accepted;}
    // Keep a neutral physical key steady through a transient missing cue
    // receipt; actual JUCE enablement and command admission remain separate.
    void setIntentAvailable(bool available,bool holdRestingFace=false) {
        const bool nextHold=!available&&holdRestingFace&&(isEnabled()||holdRestingFace_);
        if(nextHold!=holdRestingFace_){holdRestingFace_=nextHold;repaint();}
        setEnabled(available);
    }
protected:
    void paintButton(juce::Graphics& g,bool hovered,bool pressed) override {
        g.setOpacity((isEnabled()||holdRestingFace_)?1.0f:0.75f);
        const auto r=getLocalBounds().toFloat();
        const Rect hit{r.getX(),r.getY(),r.getWidth(),r.getHeight()};
        artwork.drawKey(g,type,accepted,hit);
        g.setOpacity(1.0f);

        // Hardware face and hitbox are intentionally different sizes on MAIN.
        // Light belongs on the cap's inner face, not on the surrounding panel.
        const auto face=keyFaceBounds(hit);
        const auto lens=juce::Rectangle<float>{face.x,face.y,face.w,face.h}.reduced(5.f,4.f);
        if(isEnabled()&&!lens.isEmpty()){
            if(pressed){
                g.setColour(juce::Colour(0x25000000));
                g.fillRoundedRectangle(lens,3.f);
            }else if(hovered){
                g.setGradientFill(juce::ColourGradient(juce::Colour(0x32f2f9fc),lens.getX(),lens.getY(),
                    juce::Colour(0x00f2f9fc),lens.getX(),lens.getBottom(),false));
                g.fillRoundedRectangle(lens,3.f);
            }
            if(hasKeyboardFocus(false)){
                if(isStripToggle()){
                    // Keyboard-only pilot mark. Preserve the original metal
                    // cap and its independent red/yellow/blue latch lights.
                    const juce::Rectangle<float> mark(lens.getCentreX()-4.f,lens.getY()+1.f,8.f,2.f);
                    g.setColour(juce::Colour(0xff06424f));
                    g.fillRoundedRectangle(mark.expanded(1.f,.5f),1.5f);
                    g.setColour(juce::Colour(0xffaefdff));
                    g.fillRoundedRectangle(mark,1.f);
                }else{
                    g.setColour(juce::Colour(0x8787d1d9));
                    g.drawRoundedRectangle(lens,3.f,1.f);
                }
            }
        }
    }
private:
    bool isStripToggle()const noexcept{
        return type==KeyKind::mute||type==KeyKind::solo||type==KeyKind::pfl;
    }
    const HardwareArtwork& artwork; // cache outlives all controls
    const KeyKind type;
    KeyFace accepted;
    bool holdRestingFace_=false;
};
}
