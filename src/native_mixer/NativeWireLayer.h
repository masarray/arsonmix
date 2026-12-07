// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "WireMotionModel.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace armix::native_mixer {
// A projected edge is an accepted graph identity, not an audio or route owner.
// OFF/zero-level sends remain projected edges; only accepted removal deletes them.
struct WireVisual {
    std::uint64_t edge=0,source=0,destination=0;
    bool destinationIsMain=false;
    WireGeometry geometry;
    juce::Colour colour{0xff87dbff};
};
inline bool visibleWire(const WireVisual& w,std::uint64_t selected,bool outgoingOnly) noexcept {
    return selected&&w.edge&&w.source&&w.destination&&w.source!=w.destination&&!w.destinationIsMain
        &&validPoint(w.geometry.out)&&validPoint(w.geometry.in)&&std::isfinite(w.geometry.limit)
        &&(w.source==selected||(!outgoingOnly&&w.destination==selected));
}
inline bool sameWire(const WireVisual& a,const WireVisual& b) noexcept {
    return a.edge==b.edge&&a.source==b.source&&a.destination==b.destination
        &&a.destinationIsMain==b.destinationIsMain&&a.colour==b.colour
        &&a.geometry.out.x==b.geometry.out.x&&a.geometry.out.y==b.geometry.out.y
        &&a.geometry.in.x==b.geometry.in.x&&a.geometry.in.y==b.geometry.in.y&&a.geometry.limit==b.geometry.limit;
}
inline void setWirePath(juce::Path& path,WireCubic c) {
    path.clear();
    path.startNewSubPath(float(c.a.x),float(c.a.y));
    path.cubicTo(float(c.b.x),float(c.b.y),float(c.c.x),float(c.c.y),float(c.d.x),float(c.d.y));
}
inline void setWirePath(juce::Path& path,const WireSamples& samples) {
    path.clear();
    path.startNewSubPath(float(samples.front().x),float(samples.front().y));
    for(std::size_t i=1;i<samples.size();++i)path.lineTo(float(samples[i].x),float(samples[i].y));
}
inline void strokeWire(juce::Graphics& g,const juce::Path& p,juce::Colour colour,bool outgoing,bool retract=false) {
    const auto shadow=retract?juce::Colour(0x8007151a):outgoing?juce::Colour(0x9906151b):juce::Colour(0x85041017);
    const float shadowWidth=retract?5.4f:outgoing?6.0f:4.3f;
    const float jacketWidth=retract?3.45f:outgoing?2.3f:2.2f;
    g.setColour(shadow);
    g.strokePath(p,juce::PathStrokeType(shadowWidth,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
    g.setColour(colour.withAlpha(retract?.96f:outgoing?.93f:.83f));
    g.strokePath(p,juce::PathStrokeType(jacketWidth,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
}
// Visual-only layer; host owns canonical ACK/accepted-snapshot validation,
// wire jack geometry, selection, hit testing and actual routing intents.
// One short-lived timer, one transient path. No background oscillation.
class NativeWireLayer final:public juce::Component,private juce::Timer {
public:
    NativeWireLayer() {
        setInterceptsMouseClicks(true,false);
        motionPath.preallocateSpace(256);draftPath.preallocateSpace(64);
    }
    ~NativeWireLayer() override {stopTimer();}
    // Called by host on topology/selection/layout changes, not meter updates.
    bool setProjection(std::span<const WireVisual> accepted,std::uint64_t selected,bool expanded,bool outgoingOnly=false) {
        std::size_t count=0;
        bool same=selection==selected;
        if(expanded)for(const auto& w:accepted)if(visibleWire(w,selected,outgoingOnly)){
            if(count>=wires.size()||!sameWire(wires[count].visual,w))same=false;
            ++count;
        }
        if(same&&count==wires.size()&&expanded==open)return true;
        cancelMotion();clearDraft();
        selection=selected;open=expanded;
        std::vector<Cached> next;
        next.reserve(count);
        if(expanded)for(const auto& w:accepted)if(visibleWire(w,selected,outgoingOnly)){
            if(std::any_of(next.begin(),next.end(),[&](const auto& c){return c.visual.edge==w.edge;})){
                wires.clear();repaint();return false;
            }
            Cached c{w,{}};setWirePath(c.path,wireCubic(w.geometry));next.push_back(std::move(c));
        }
        wires=std::move(next);repaint();return true;
    }
    std::function<void(std::uint64_t)> onSelect,onMenu;
    bool draftVisible()const noexcept{return draftActive;}
    // Temporary pointer preview only; it does NOT participate in accepted
    // edge hit testing, visibility count, graph mutation or accepted motion.
    bool setDraft(WireGeometry geometry,juce::Colour colour,bool snapped=false){
        if(!open||!validPoint(geometry.out)||!validPoint(geometry.in)||!std::isfinite(geometry.limit)){clearDraft();return false;}
        const auto previous=draftBounds();draftActive=true;draftColour=colour;
        draftSocket=snapped?std::optional<WirePoint>(geometry.in):std::nullopt;
        setWirePath(draftPath,wireCubic(geometry));repaint(previous.getUnion(draftBounds()));return true;
    }
    void clearDraft(){if(!draftActive)return;const auto previous=draftBounds();draftActive=false;draftSocket.reset();draftPath.clear();repaint(previous);}
    std::optional<WireVisual> visualFor(std::uint64_t id)const{
        auto it=find(id);return it!=wires.end()?std::optional<WireVisual>(it->visual):std::nullopt;
    }
    std::uint64_t edgeAt(juce::Point<float> at)const noexcept {
        // Reserve the endpoint sockets. Only the middle 88% of the
        // accepted path participates in edge hit testing.
        double nearest=6.0;std::uint64_t id=0;
        for(const auto& c:wires){
            const auto curve=wireCubic(c.visual.geometry);
            auto previous=cubicAt(curve,.06);
            for(int i=1;i<=48;++i){
                const auto q=cubicAt(curve,.06+.88*i/48.);
                const auto dx=q.x-previous.x,dy=q.y-previous.y;
                const auto den=dx*dx+dy*dy;
                const auto t=den>0?std::clamp(((at.x-previous.x)*dx+(at.y-previous.y)*dy)/den,0.,1.):0.;
                const auto d=std::hypot(at.x-previous.x-t*dx,at.y-previous.y-t*dy);
                if(d<nearest){nearest=d;id=c.visual.edge;}
                previous=q;
            }
        }
        return id;
    }
    bool hitTest(int x,int y)override{return bool(edgeAt({float(x),float(y)}));}
    void mouseDown(const juce::MouseEvent& e)override{
        if(auto edge=edgeAt(e.position);edge){
            if(e.mods.isPopupMenu()&&onMenu)onMenu(edge);
            else if(e.mods.isLeftButtonDown()&&onSelect)onSelect(edge);
        }
    }
    std::size_t visibleCount() const noexcept {return wires.size();}
    bool animationActive() const noexcept {return mode!=Mode::none;}
    void setReducedMotion(bool reduced) {reducedMotion=reduced;if(reduced)cancelMotion();}
    // Only call after actual accepted CONNECT readback. Static path already exists.
    bool beginAcceptedImpact(std::uint64_t edge) {
        const auto it=find(edge);
        if(it==wires.end()||reducedMotion||!isShowing()||!open)return false;
        cancelMotion();
        active=it->visual;mode=Mode::impact;started=juce::Time::getMillisecondCounterHiRes();
        updateMotion(0);startTimerHz(60);return true;
    }
    // Only call after actual accepted REMOVE readback. Caller retains the previous
    // visual edge; a hidden edge is not itself evidence of accepted removal.
    bool beginAcceptedRetraction(WireVisual removed,WirePoint release) {
        if(reducedMotion||!isShowing()||!open||!visibleWire(removed,selection,false)
            ||!validPoint(release)||find(removed.edge)!=wires.end())return false;
        cancelMotion();active=removed;freeEnd=release;mode=Mode::retract;
        started=juce::Time::getMillisecondCounterHiRes();
        updateMotion(0);startTimerHz(60);return true;
    }
    void paint(juce::Graphics& g) override {
        const auto clip=g.getClipBounds();
        for(const auto& c:wires){
            if(mode==Mode::impact&&c.visual.edge==active.edge)continue;
            if(clip.intersects(c.path.getBounds().expanded(8).getSmallestIntegerContainer()))
                strokeWire(g,c.path,c.visual.colour,c.visual.source==selection);
        }
        if(draftActive){
            strokeWire(g,draftPath,draftColour.withMultipliedAlpha(.7f),true);
            if(draftSocket){
                const juce::Point<float> centre{float(draftSocket->x),float(draftSocket->y)};
                const auto ring=juce::Rectangle<float>(25.f,25.f).withCentre(centre);
                g.setColour(draftColour.withAlpha(.21f));g.drawEllipse(ring.expanded(1.5f),3.f);
                g.setColour(draftColour.brighter(.25f));g.drawEllipse(ring,1.5f);
            }
        }
        if(mode!=Mode::none){
            strokeWire(g,motionPath,active.colour,active.source==selection,mode==Mode::retract);
            if(mode==Mode::retract&&radius>0){
                g.setColour(active.colour);
                g.fillEllipse(float(tip.x-radius),float(tip.y-radius),float(radius*2),float(radius*2));
            }
        }
    }
    void visibilityChanged() override {if(!isShowing()){cancelMotion();clearDraft();}}
    void resized() override {cancelMotion();clearDraft();} // jack coordinates must be reprojected by host
private:
    enum class Mode {none,impact,retract};
    struct Cached {WireVisual visual;juce::Path path;};
    std::vector<Cached> wires;
    std::uint64_t selection=0;
    bool open=false,reducedMotion=false;
    Mode mode=Mode::none;
    WireVisual active;
    WirePoint freeEnd,tip;
    double radius=0,started=0;
    juce::Path motionPath,draftPath;
    bool draftActive=false;juce::Colour draftColour;
    std::optional<WirePoint> draftSocket;
    juce::Rectangle<int> draftBounds()const{
        if(!draftActive)return {};
        auto rect=draftPath.getBounds().expanded(9).getSmallestIntegerContainer();
        if(draftSocket)rect=rect.getUnion(juce::Rectangle<float>(32.f,32.f)
            .withCentre({float(draftSocket->x),float(draftSocket->y)}).getSmallestIntegerContainer());
        return rect;
    }
    std::vector<Cached>::const_iterator find(std::uint64_t edge) const {
        return std::find_if(wires.begin(),wires.end(),[&](const auto& c){return c.visual.edge==edge;});
    }
    juce::Rectangle<int> motionBounds() const {
        if(mode==Mode::none)return {};
        return motionPath.getBounds().expanded(9).getSmallestIntegerContainer();
    }
    void cancelMotion(){
        stopTimer();
        if(mode==Mode::none)return;
        const auto before=motionBounds();mode=Mode::none;radius=0;motionPath.clear();
        repaint(before);
    }
    void updateMotion(double elapsed){
        const auto before=motionBounds();
        if(mode==Mode::impact)setWirePath(motionPath,wireImpact(active.geometry,elapsed));
        else if(mode==Mode::retract){
            auto frame=wireRetract(active.geometry.out,freeEnd,elapsed);
            setWirePath(motionPath,frame.points);tip=frame.points.back();radius=frame.plugRadius;
        }
        repaint(before.getUnion(motionBounds()));
    }
    void timerCallback() override {
        if(!isShowing()||reducedMotion||mode==Mode::none){cancelMotion();return;}
        const double elapsed=juce::Time::getMillisecondCounterHiRes()-started;
        if(elapsed>=(mode==Mode::impact?impactDurationMs:retractDurationMs)){cancelMotion();return;}
        updateMotion(std::max(0.0,elapsed));
    }
};
}
