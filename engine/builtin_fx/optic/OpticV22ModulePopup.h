// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "OpticV22Art.h"
#include <functional>
namespace armix::builtin_fx::optic_v22 {
// Original 246x274 optical library from the three approved selector frames.
// Native ListBox owns keyboard and scrolling; no extra desktop window.
class ModulePopup final:public juce::Component,private juce::ListBoxModel {
 juce::StringArray names_,details_;
 juce::ListBox list_{"OPTIC module library",nullptr};
 int module_=0;
 std::function<void(int)> choose_;
 std::function<void()> dismiss_;
 int getNumRows()override{return names_.size();}
 void paintListBoxItem(int row,juce::Graphics& g,int w,int h,bool selected)override{
  if(row<0||row>=names_.size())return;
  auto i=size_t(module_);auto rect=juce::Rectangle<float>(0,0,float(w),float(h-3));
  if(selected){g.setColour(rgb(accent[i]).withAlpha(.09f));g.fillRoundedRectangle(rect.expanded(.4f),6);surface(g,rect,6,0x334451,0x18232f);}
  else{g.setColour(rgb(0x111a25));g.fillRoundedRectangle(rect,6);}
  const auto& art=Art::get();
  if(selected)art.put(g,Art::Id(Art::popup_lamp_character+module_),6,7);
  else art.put(g,Art::popup_lamp_off,10,11);
  label(g,names_[row],{24,3,w-27,16},13,selected?accent[i]:0xeaf3fc);
  label(g,details_[row],{24,17,w-27,12},10,0x9aaec5);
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
  list_.setBounds(9,50,228,198);
 }
 ~ModulePopup()override{list_.setModel(nullptr);}
 void open(int module,juce::StringArray names,juce::StringArray details,int selected,std::function<void(int)> choose,std::function<void()> dismiss){
  module_=module;names_=std::move(names);details_=std::move(details);choose_=std::move(choose);dismiss_=std::move(dismiss);
  list_.updateContent();list_.selectRow(selected);if(selected>=0)list_.scrollToEnsureRowIsOnscreen(selected);repaint();
 }
 void focusList(){if(isShowing())list_.grabKeyboardFocus();}
 bool keyPressed(const juce::KeyPress& k)override{if(k==juce::KeyPress::escapeKey){if(dismiss_)dismiss_();return true;}return false;}
 void paint(juce::Graphics& g)override{
  auto& a=Art::get();a.put(g,Art::popup_bezel,0,0);a.put(g,Art::popup_glass,3,3);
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
