// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

namespace armix::native_mixer {
// Pure presentation state: pointer wins while inside a cell, then keyboard
// focus resumes. Neither path owns an audio intent or an engine receipt.
struct PatchAxisCell {
    int row=-1,column=-1;
    bool valid()const noexcept{return row>=0&&column>=2;}
    bool operator==(const PatchAxisCell&)const=default;
};
class PatchAxisFocus final {
public:
    std::function<void()> repaint;
    PatchAxisCell active()const noexcept{return pointer.valid()?pointer:keyboard;}
    bool rowLit(int row)const noexcept{return active().row==row;}
    bool columnLit(int col)const noexcept{return active().column==col;}
    bool cellLit(PatchAxisCell cell)const noexcept{return cell.valid()&&active()==cell;}
    bool cellAxesLit(PatchAxisCell cell)const noexcept{return cell.valid()&&(rowLit(cell.row)||columnLit(cell.column));}
    void pointerAt(PatchAxisCell cell){update(pointer,cell);}
    void keyboardAt(PatchAxisCell cell){update(keyboard,cell);}
    void pointerLeft(PatchAxisCell cell){if(pointer==cell)update(pointer,{});}
    void keyboardLeft(PatchAxisCell cell){if(keyboard==cell)update(keyboard,{});}
    void abandon(PatchAxisCell cell){pointerLeft(cell);keyboardLeft(cell);}
    void clear(){const auto old=active();pointer={};keyboard={};if(old.valid()&&repaint)repaint();}
private:
    PatchAxisCell pointer,keyboard;
    void update(PatchAxisCell& slot,PatchAxisCell cell){
        if(slot==cell)return;
        const auto old=active();slot=cell;
        if(old!=active()&&repaint)repaint();
    }
};
class PatchAxisKey:public juce::TextButton {
public:
    void bindAxis(PatchAxisFocus& target,int row,int column){
        const PatchAxisCell next{row,column};
        if(&target==axis&&next==cell)return;
        if(axis)axis->abandon(cell);
        axis=&target;cell=next;
        if(isMouseOver())axis->pointerAt(cell);
        if(hasKeyboardFocus(false))axis->keyboardAt(cell);
    }
    void mouseEnter(const juce::MouseEvent& e)override{juce::TextButton::mouseEnter(e);if(axis)axis->pointerAt(cell);}
    void mouseExit(const juce::MouseEvent& e)override{juce::TextButton::mouseExit(e);if(axis)axis->pointerLeft(cell);}
    void focusGained(FocusChangeType cause)override{juce::TextButton::focusGained(cause);if(axis)axis->keyboardAt(cell);}
    void focusLost(FocusChangeType cause)override{juce::TextButton::focusLost(cause);if(axis)axis->keyboardLeft(cell);}
    void visibilityChanged()override{juce::TextButton::visibilityChanged();if(axis&&!isShowing())axis->abandon(cell);}
protected:
    void paintAxes(juce::Graphics& g)const{
        if(!axis||!axis->cellAxesLit(cell))return;
        const auto box=getLocalBounds().toFloat().reduced(3.f,3.f);
        const bool exact=axis->cellLit(cell);
        g.setColour(juce::Colour(0xff78d8ef).withAlpha(exact?.8f:.32f));
        g.drawRoundedRectangle(box.reduced(.65f),3.4f,exact?1.5f:1.f);
        if(exact){
            g.setColour(juce::Colour(0x285bd7ff));
            g.fillRoundedRectangle(box.reduced(2.4f),3.f);
        }
    }
private:
    PatchAxisFocus* axis=nullptr;
    PatchAxisCell cell;
};
inline void drawPatchAxisHeader(juce::Graphics& g,juce::Component& owner,
                               juce::TableListBox& table,const PatchAxisFocus& state){
    auto& header=table.getHeader();
    const int column=header.getIndexOfColumnId(state.active().column,true);
    if(column<0)return;
    auto band=owner.getLocalArea(&header,header.getColumnPosition(column))
        .getIntersection(owner.getLocalArea(&table,table.getLocalBounds()));
    if(band.isEmpty())return;
    g.setColour(juce::Colour(0x2378d8ef));g.fillRect(band);
    g.setColour(juce::Colour(0xff76d8ed));g.fillRect(band.removeFromBottom(2));
}
}
