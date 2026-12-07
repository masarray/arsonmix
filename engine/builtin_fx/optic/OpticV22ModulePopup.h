// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "OpticV22Art.h"
#include <functional>
namespace armix::builtin_fx::optic_v22 {
// Voice Changer 246x274 library: Figma flat metal + reflected mood light.
// Native ListBox owns keyboard and scrolling; no extra desktop window.
class ModulePopup final:public juce::Component,private juce::ListBoxModel {
 juce::StringArray names_,details_;
 juce::ListBox list_{"Voice Changer module library",nullptr};
 int module_=0,hovered_=-1;
 void setHovered(int row){
  if(row<0||row>=names_.size())row=-1;
  if(row==hovered_)return;
  const int previous=hovered_;hovered_=row;
  if(previous>=0)list_.repaintRow(previous);
  if(row>=0)list_.repaintRow(row);
 }
 void updateHover(juce::Point<int> p){
  const auto viewportWidth=list_.getWidth()-(list_.getVerticalScrollBar().isVisible()?list_.getViewport()->getScrollBarThickness():0);
  setHovered(p.x>=0&&p.x<viewportWidth&&p.y>=0&&p.y<list_.getHeight()?list_.getRowContainingPosition(p.x,p.y):-1);
 }
 void mouseMove(const juce::MouseEvent& e)override{updateHover(e.getEventRelativeTo(&list_).getPosition());}
 void mouseEnter(const juce::MouseEvent& e)override{mouseMove(e);}
 void mouseExit(const juce::MouseEvent&)override{setHovered(-1);}
 void listWasScrolled()override{if(isShowing()&&list_.isMouseOver(true))updateHover(list_.getMouseXYRelative());else setHovered(-1);}
 void visibilityChanged()override{if(!isVisible())setHovered(-1);}
 std::function<void(int)> choose_;
 std::function<void()> dismiss_;
 int getNumRows()override{return names_.size();}
 void paintListBoxItem(int row,juce::Graphics& g,int w,int h,bool selected)override{
  if(row<0||row>=names_.size())return;
  const auto i=size_t(module_);
  // Row center is the face center (30px within the 33px pitch).
  libraryRow(g,{0,0,w,h},libraryMood[i],selected,row==hovered_);
  if(!selected){g.setColour(rgb(0x405164));g.fillEllipse(6.f,float(h-3)*.5f-2.f,4.f,4.f);}
  const int top=(h-3-26)/2;
  label(g,names_[row],{24,top,w-27,15},13,selected?accent[i]:0xeaf3fc);
  label(g,details_[row],{24,top+15,w-27,11},10,0x9aaec5);
 }
 void listBoxItemClicked(int row,const juce::MouseEvent&)override{commit(row);}
 void returnKeyPressed(int row)override{commit(row);}
 void commit(int row){if(row>=0&&row<names_.size()&&choose_)choose_(row);}
public:
 ModulePopup(){
  setWantsKeyboardFocus(true);addAndMakeVisible(list_);list_.setModel(this);list_.setRowHeight(33);list_.setOutlineThickness(0);list_.setMultipleSelectionEnabled(false);
  list_.setColour(juce::ListBox::backgroundColourId,juce::Colours::transparentBlack);
  list_.getViewport()->setScrollBarThickness(5);
  list_.getVerticalScrollBar().setColour(juce::ScrollBar::thumbColourId,rgb(0x405164));list_.getVerticalScrollBar().setAutoHide(true);
  list_.setBounds(9,50,228,198);list_.addMouseListener(this,true);
 }
 ~ModulePopup()override{list_.removeMouseListener(this);list_.setModel(nullptr);}
 void open(int module,juce::StringArray names,juce::StringArray details,int selected,std::function<void(int)> choose,std::function<void()> dismiss){
  setHovered(-1);module_=module;names_=std::move(names);details_=std::move(details);choose_=std::move(choose);dismiss_=std::move(dismiss);
  list_.updateContent();list_.selectRow(selected);if(selected>=0)list_.scrollToEnsureRowIsOnscreen(selected);repaint();
 }
 void focusList(){if(isShowing())list_.grabKeyboardFocus();}
 bool keyPressed(const juce::KeyPress& k)override{if(k==juce::KeyPress::escapeKey){if(dismiss_)dismiss_();return true;}return false;}
 void paint(juce::Graphics& g)override{
  libraryPanel(g,getLocalBounds().toFloat());
  const char* title[]{"CHARACTER LIBRARY","EFFECT LIBRARY","SPACE LIBRARY"};
  const char* hint[]{"Choose a voice","Choose a texture","Choose a space"};
  label(g,title[module_],{14,11,218,18},11,accent[size_t(module_)]);
  label(g,hint[module_],{14,28,218,19},12,0x9aaec5);
  label(g,"Esc / Cancel",{14,249,108,19},11,0x9aaec5);
  label(g,"Enter / Select",{133,249,104,19},11,accent[size_t(module_)],juce::Justification::centredRight);
 }
};
class PopupDismiss final:public juce::Component {
public:
 std::function<void()> dismiss;
 void mouseDown(const juce::MouseEvent&)override{if(dismiss)dismiss();}
};
}
