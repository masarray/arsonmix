// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "EditorViewModel.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

namespace rappson {
using namespace juce;
inline String uiText(std::string_view s){return String::fromUTF8(s.data(),static_cast<int>(s.size()));}
class FxPad final : public Component {
public:
    explicit FxPad(EditorViewModel& model):vm(model){
        setName("FX XY pad");setComponentID("fx.xy");setWantsKeyboardFocus(true);
        setMouseCursor(MouseCursor::CrosshairCursor);
    }
    std::function<void()> changed;
    void sync(){
        const auto selected=dragging?target:static_cast<unsigned>(vm.value(Param::fxSelected));
        const auto a=vm.value(offset(Param::fxX0,selected)),b=vm.value(offset(Param::fxY0,selected));
        if(selected!=shown||a!=x||b!=y){shown=selected;x=a;y=b;repaint();}
    }
    unsigned selectedForDisplay() const noexcept {return dragging?target:static_cast<unsigned>(vm.value(Param::fxSelected));}
    void beginDrag(){
        if(dragging||!isEnabled())return;
        target=static_cast<unsigned>(vm.value(Param::fxSelected));dragging=true;
        vm.begin(offset(Param::fxX0,target));vm.begin(offset(Param::fxY0,target));
    }
    void dragTo(float nx,float ny){
        if(!dragging)return;
        const auto px=offset(Param::fxX0,target),py=offset(Param::fxY0,target);
        const auto a=range(px),b=range(py);
        vm.edit(px,a.lo+std::clamp(nx,0.f,1.f)*(a.hi-a.lo));
        vm.edit(py,b.lo+std::clamp(ny,0.f,1.f)*(b.hi-b.lo));
        if(changed)changed();sync();
    }
    void endDrag(){
        if(!dragging)return;
        dragging=false;vm.end(offset(Param::fxX0,target));vm.end(offset(Param::fxY0,target));
        if(changed)changed();sync();
    }
    void mouseDown(const MouseEvent& e) override {if(!isEnabled())return;grabKeyboardFocus();beginDrag();update(e.position);}
    void mouseDrag(const MouseEvent& e) override {update(e.position);}
    void mouseUp(const MouseEvent&) override {endDrag();}
    void visibilityChanged() override {if(!isVisible())endDrag();}
    void enablementChanged() override {if(!isEnabled())endDrag();repaint();}
    void focusLost(FocusChangeType) override {endDrag();}
    bool keyPressed(const KeyPress& key) override {
        if(!isEnabled())return false;
        float dx=0,dy=0;
        if(key.getKeyCode()==KeyPress::leftKey)dx=-1;
        else if(key.getKeyCode()==KeyPress::rightKey)dx=1;
        else if(key.getKeyCode()==KeyPress::upKey)dy=1;
        else if(key.getKeyCode()==KeyPress::downKey)dy=-1;
        else return false;
        beginDrag();const auto a=offset(Param::fxX0,target),b=offset(Param::fxY0,target);
        vm.edit(a,vm.value(a)+dx*range(a).step);vm.edit(b,vm.value(b)+dy*range(b).step);endDrag();return true;
    }
    void paint(Graphics& g) override {
        auto b=getLocalBounds().toFloat().reduced(1);
        g.setGradientFill(ColourGradient(Colour(0xff142b35),b.getCentreX(),b.getY(),Colour(0xff0b1821),b.getCentreX(),b.getBottom(),false));g.fillRoundedRectangle(b,5);
        const auto r=area();
        if(!isEnabled()){g.setColour(Colour(0xff788a96));g.setFont(11.f);g.drawText("SELECT AN ACTIVE FX",getLocalBounds(),Justification::centred);return;}
        g.setColour(Colour(0xff8da4b1).withAlpha(.24f));
        g.drawLine(r.getCentreX(),r.getY(),r.getCentreX(),r.getBottom(),.8f);
        g.drawLine(r.getX(),r.getCentreY(),r.getRight(),r.getCentreY(),.8f);
        const auto nx=normalized(offset(Param::fxX0,shown),x),ny=normalized(offset(Param::fxY0,shown),y);
        const float px=r.getX()+nx*r.getWidth(),py=r.getBottom()-ny*r.getHeight();
        for(float radius:{13.f,8.f,3.8f}){
            g.setColour(Colour(0xffb9f5f0).withAlpha(radius>10?.07f:radius>5?.19f:1.f));
            g.fillEllipse(px-radius,py-radius,2*radius,2*radius);
        }
        if(hasKeyboardFocus(true)){g.setColour(Colour(0xffb9f5f0).withAlpha(.55f));g.drawRoundedRectangle(b,5,1);}
    }
private:
    juce::Rectangle<float> area() const {return getLocalBounds().toFloat().reduced(11,8);}
    void update(juce::Point<float> p){const auto r=area();dragTo((p.x-r.getX())/r.getWidth(),(r.getBottom()-p.y)/r.getHeight());}
    EditorViewModel& vm;unsigned target=0,shown=0;float x=0,y=100;bool dragging=false;
};
class FxDragHandle final : public Component {
public:
    FxDragHandle(){setName("Reorder creative effect");setWantsKeyboardFocus(true);setMouseCursor(MouseCursor::DraggingHandCursor);}
    std::function<void(int)> preview,move;
    std::function<void(int)> relativeMove;
    std::function<void(juce::Point<int>,bool)> ghost;
    void paint(Graphics& g) override {
        g.setColour(Colour(0xffa6b6c0).withAlpha(isMouseOverOrDragging()?.95f:.55f));
        for(int row=0;row<3;++row)for(int col=0;col<2;++col)g.fillEllipse(3.f+col*4.f,7.f+row*4.f,2.f,2.f);
    }
    void cancelDrag(){dragging=false;if(ghost)ghost({},false);if(preview)preview(-1);}
    void mouseDown(const MouseEvent&) override {grabKeyboardFocus();cancelDrag();}
    void visibilityChanged() override {if(!isVisible())cancelDrag();}
    void focusLost(FocusChangeType) override {cancelDrag();}
    void mouseDrag(const MouseEvent& e) override {
        if(e.getDistanceFromDragStart()<5&&!dragging)return;
        dragging=true;
        if(ghost)ghost(e.getOffsetFromDragStart(),true);
        if(preview)preview(destination(e));
    }
    void mouseUp(const MouseEvent& e) override {
        const auto to=dragging?destination(e):-1;
        cancelDrag();
        if(to>=0&&move)move(to);
    }
    bool keyPressed(const KeyPress& k) override {
        if(k.getKeyCode()==KeyPress::leftKey||k.getKeyCode()==KeyPress::rightKey){if(relativeMove)relativeMove(k.getKeyCode()==KeyPress::leftKey?-1:1);return true;}return false;
    }
private:
    int destination(const MouseEvent& e) const {
        if(auto* p=getParentComponent()){
            auto pt=e.getEventRelativeTo(p).position;
            if(pt.y>=320&&pt.y<=375&&pt.x>=373&&pt.x<849)return std::clamp(static_cast<int>((pt.x-373)/119),0,3);
        }
        return -1;
    }
    bool dragging=false;
};
}
