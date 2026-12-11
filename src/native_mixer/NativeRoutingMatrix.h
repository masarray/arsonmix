// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMixerBank.h"
#include "NativeCrosspointMatrix.h"
#include "NativePhysicalPinMatrix.h"
#include "NativePanelLook.h"
#include "../ArSonFloatingCloseButton.h"

namespace armix::native_mixer {
// Modeless, virtualised route overview. Reuses the bank's exact same menu,
// admission and ACK/readback paths. No independent device/graph dispatcher.
class NativeRoutingMatrix final:public juce::Component,private juce::TableListBoxModel,private juce::Timer {
public:
    explicit NativeRoutingMatrix(NativeMixerBank& owner):bank(owner),crosspoints(owner),physicalPins(owner){
        setOpaque(true);setLookAndFeel(&look);
        addAndMakeVisible(close);
        close.onClick=[this]{hide();};
        addAndMakeVisible(view);view.setColour(juce::TextButton::buttonColourId,juce::Colour(0xff334249));
        addChildComponent(crosspoints);addChildComponent(physicalPins);
        addAndMakeVisible(pinView);pinView.setColour(juce::TextButton::buttonColourId,juce::Colour(0xff334249));
        for(auto* b:{&overview,&view,&pinView})panelSilicone(*b);
        addAndMakeVisible(overview);overview.onClick=[this]{setView(0);};
        view.onClick=[this]{setView(1);};pinView.onClick=[this]{setView(2);};
        panelTab(view,true);
        addAndMakeVisible(table);
        table.setModel(this);
        table.setRowHeight(34);
        table.setHeaderHeight(32);
        table.setColour(juce::ListBox::backgroundColourId,juce::Colour(0xff303539));
        table.getHeader().addColumn("CHANNEL / ROLE",1,180,120,400);
        table.getHeader().addColumn("IN",2,170,80,500);
        table.getHeader().addColumn("OUT",3,150,80,400);
        table.getHeader().addColumn("EXT / PHYSICAL",4,160,100,400);
        setView(1);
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
        auto bar=area.removeFromTop(39);close.setBounds(bar.removeFromRight(26).withSizeKeepingCentre(24,24));
        auto tabs=area.removeFromTop(34);
        const auto tabWidth=std::min(148,tabs.getWidth()/3);
        view.setBounds(tabs.removeFromLeft(tabWidth).reduced(3,3));
        pinView.setBounds(tabs.removeFromLeft(tabWidth).reduced(3,3));
        overview.setBounds(tabs.removeFromLeft(tabWidth).reduced(3,3));
        area.removeFromTop(4);area.removeFromBottom(29);table.setBounds(area);crosspoints.setBounds(area);physicalPins.setBounds(area);
        const auto width=juce::jmax(0,table.getWidth()-18);
        auto& hdr=table.getHeader();hdr.setColumnWidth(1,width*24/100);hdr.setColumnWidth(2,width*26/100);hdr.setColumnWidth(3,width*23/100);hdr.setColumnWidth(4,width-width*24/100-width*26/100-width*23/100);
    }
    void paint(juce::Graphics& g)override{
        const auto a=getLocalBounds();
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff243747),0,0,juce::Colour(0xff111923),0,float(a.getHeight()),false));
        g.fillRect(a);
        g.setColour(juce::Colour(0xff537389));g.drawRect(a,1);
        g.setColour(juce::Colour(0xff5ad5e8));g.fillRect(1,1,std::max(0,getWidth()-2),2);
        g.setColour(juce::Colour(0xffe9f5ff));g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(17.f,true));
        g.drawFittedText("Routing Matrix",a.reduced(14,0).removeFromTop(39).withTrimmedRight(30),juce::Justification::centredLeft,1,.9f);
        g.setColour(juce::Colour(0xffb0c6d8));g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f));
        const auto footer=crossMode?"Source rows to destination columns | Changes show after engine confirmation":
            pinMode?"Hardware patch only | MAIN and headphones assignments are confirmed separately":
                "Channel summary | Open Signal routing for crosspoints";
        g.drawFittedText(footer,a.reduced(12,0).removeFromBottom(29),juce::Justification::centredLeft,1,.86f);
    }
private:
    NativePanelLook look;
    armix::ui::FloatingCloseButton close{"Close Routing Matrix"};
    NativeMixerBank& bank;
    std::vector<RoutingMatrixRow> rows;
    juce::TextButton overview{"Overview"},view{"Signal routing"},pinView{"Hardware patch"};
    NativeCrosspointMatrix crosspoints;NativePhysicalPinMatrix physicalPins;bool crossMode=false,pinMode=false;
    void setView(int mode){
        crossMode=mode==1;pinMode=mode==2;table.setVisible(mode==0);crosspoints.setVisible(crossMode);physicalPins.setVisible(pinMode);
        panelTab(overview,mode==0);panelTab(view,crossMode);panelTab(pinView,pinMode);refresh();repaint();
    }
    juce::TableListBox table;
    void timerCallback()override{refresh();}
    int getNumRows()override{return int(rows.size());}
    void paintRowBackground(juce::Graphics& g,int row,int width,int height,bool selected)override{
        g.setColour(juce::Colour(selected?0xff273a43:row%2?0xff2b3034:0xff30363a));g.fillRect(0,0,width,height);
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
            button=new juce::TextButton();panelLcd(*button,true);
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
