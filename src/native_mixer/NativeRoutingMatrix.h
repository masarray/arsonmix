// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMixerBank.h"
#include "NativeCrosspointMatrix.h"
#include "NativePhysicalPinMatrix.h"
#include "NativePanelLook.h"

namespace armix::native_mixer {
// Modeless, virtualised route overview. Reuses the bank's exact same menu,
// admission and ACK/readback paths. No independent device/graph dispatcher.
class NativeRoutingMatrix final:public juce::Component,private juce::TableListBoxModel,private juce::Timer {
public:
    explicit NativeRoutingMatrix(NativeMixerBank& owner):bank(owner),crosspoints(owner),physicalPins(owner){
        setOpaque(true);setLookAndFeel(&look);
        addAndMakeVisible(close);
        close.setColour(juce::TextButton::buttonColourId,juce::Colour(0xff334249));
        close.setColour(juce::TextButton::textColourOffId,juce::Colour(0xffe0e9ed));
        close.onClick=[this]{hide();};
        addAndMakeVisible(view);view.setColour(juce::TextButton::buttonColourId,juce::Colour(0xff334249));
        addChildComponent(crosspoints);addChildComponent(physicalPins);
        addAndMakeVisible(pinView);pinView.setColour(juce::TextButton::buttonColourId,juce::Colour(0xff334249));
        addAndMakeVisible(overview);overview.onClick=[this]{setView(0);};
        view.onClick=[this]{setView(1);};pinView.onClick=[this]{setView(2);};
        panelTab(overview,true);
        addAndMakeVisible(table);
        table.setModel(this);
        table.setRowHeight(27);
        table.setHeaderHeight(26);
        table.setColour(juce::ListBox::backgroundColourId,juce::Colour(0xff10171b));
        table.getHeader().addColumn("CHANNEL / ROLE",1,180,120,400);
        table.getHeader().addColumn("IN",2,170,80,500);
        table.getHeader().addColumn("OUT",3,150,80,400);
        table.getHeader().addColumn("EXT / PHYSICAL",4,160,100,400);
    }
    ~NativeRoutingMatrix()override{stopTimer();table.setModel(nullptr);setLookAndFeel(nullptr);}
    void open(){setVisible(true);toFront(false);refresh();startTimerHz(4);}
    void hide(){stopTimer();setVisible(false);}
    void refresh(){
        if(!isShowing())return;
        if(crossMode){crosspoints.refresh();return;}
        if(pinMode){physicalPins.refresh();return;}
        auto next=bank.routingRows();
        if(next==rows)return;
        rows=std::move(next);table.updateContent();table.repaint();
    }
    void visibilityChanged()override{if(!isShowing())stopTimer();}
    void resized()override{
        auto area=getLocalBounds().reduced(8,0);
        auto bar=area.removeFromTop(40);close.setBounds(bar.removeFromRight(68).reduced(2,7));
        pinView.setBounds(bar.removeFromRight(116).reduced(3,7));view.setBounds(bar.removeFromRight(116).reduced(3,7));overview.setBounds(bar.removeFromRight(116).reduced(3,7));
        area.removeFromTop(2);area.removeFromBottom(36);table.setBounds(area);crosspoints.setBounds(area);physicalPins.setBounds(area);
        const auto width=juce::jmax(0,table.getWidth()-18);
        auto& hdr=table.getHeader();hdr.setColumnWidth(1,width*24/100);hdr.setColumnWidth(2,width*26/100);hdr.setColumnWidth(3,width*23/100);hdr.setColumnWidth(4,width-width*24/100-width*26/100-width*23/100);
    }
    void paint(juce::Graphics& g)override{
        bank.routingArtwork().drawFaderMetal(g,getLocalBounds());
        g.setColour(juce::Colour(0xff66747b));g.drawRect(getLocalBounds());
        g.setColour(juce::Colour(0xffdce7eb));g.setFont(juce::FontOptions(13.f,juce::Font::bold));
        g.drawText("ROUTING MATRIX",getLocalBounds().reduced(14,0).removeFromTop(40),juce::Justification::centredLeft);
        g.setColour(juce::Colour(0xffa9bdc5));g.setFont(juce::FontOptions(11.f));
        g.drawText(crossMode?"Accepted crosspoints · switch PRIMARY / SEND mode before editing":pinMode?"Verified hardware only · explicit destination confirmation":"Accepted routes only · MAIN / MONITOR remap in PIN MATRIX",
            getLocalBounds().reduced(14,0).removeFromBottom(36),juce::Justification::centredLeft,true);
    }
private:
    NativePanelLook look;
    NativeMixerBank& bank;
    std::vector<RoutingMatrixRow> rows;
    juce::TextButton close{"CLOSE"},overview{"OVERVIEW"},view{"CROSSPOINTS"},pinView{"PIN MATRIX"};
    NativeCrosspointMatrix crosspoints;NativePhysicalPinMatrix physicalPins;bool crossMode=false,pinMode=false;
    void setView(int mode){
        crossMode=mode==1;pinMode=mode==2;table.setVisible(mode==0);crosspoints.setVisible(crossMode);physicalPins.setVisible(pinMode);
        panelTab(overview,mode==0);panelTab(view,crossMode);panelTab(pinView,pinMode);refresh();repaint();
    }
    juce::TableListBox table;
    void timerCallback()override{refresh();}
    int getNumRows()override{return int(rows.size());}
    void paintRowBackground(juce::Graphics& g,int row,int width,int height,bool selected)override{
        g.setColour(juce::Colour(selected?0xff273a43:row%2?0xff20292e:0xff192126));g.fillRect(0,0,width,height);
        g.setColour(juce::Colour(0xff354149));g.drawHorizontalLine(height-1,0,float(width));
    }
    void paintCell(juce::Graphics& g,int row,int column,int width,int height,bool)override{
        if(column!=1||row<0||std::size_t(row)>=rows.size())return;
        const auto& v=rows[std::size_t(row)];
        g.setColour(juce::Colour(0xffdce7eb));g.setFont(juce::FontOptions(11.f));
        g.drawText(v.name+" / "+v.role,5,0,width-10,height,juce::Justification::centredLeft,true);
    }
    juce::Component* refreshComponentForCell(int row,int column,bool,juce::Component* existing)override{
        if(column<2||column>4||row<0||std::size_t(row)>=rows.size()){delete existing;return nullptr;}
        auto* button=static_cast<juce::TextButton*>(existing);
        if(!button){
            button=new juce::TextButton();
            button->setColour(juce::TextButton::buttonColourId,juce::Colour(0xff11181b));
            button->setColour(juce::TextButton::textColourOffId,juce::Colour(0xffcce3ea));
            button->setWantsKeyboardFocus(true);
        }
        const auto& v=rows[std::size_t(row)];
        button->setButtonText(column==2?v.input:column==3?v.output:v.external);
        button->setEnabled(column==2?v.canInput:column==3?v.canOutput:v.canExternal);
        button->setTitle(v.name+(column==2?" input":column==3?" internal output":" external output"));
        button->onClick=[safe=juce::Component::SafePointer<NativeRoutingMatrix>(this),
                         anchor=juce::Component::SafePointer<juce::Component>(button),id=v.id,column]{
            if(safe&&safe->isShowing()&&anchor)safe->bank.openRoutingCell(id,column,*anchor);
        };
        return button;
    }
};
}
