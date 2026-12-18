// SPDX-License-Identifier: AGPL-3.0-only
#include "NativeWireLayer.h"
#include <iostream>
#include <cstdlib>
using namespace armix::native_mixer;
static void check(bool ok,const char* msg){if(!ok){std::cerr<<msg<<"\n";std::exit(1);}}
int runWirePanelProbe(int argc,char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    NativeWireLayer layer;layer.setBounds(0,0,400,115);
    WireVisual a{1,10,20,false,{{30,18},{230,18},72},juce::Colour(0xff63b8d3)};
    WireVisual b{2,30,10,false,{{375,18},{30,18},72},juce::Colour(0xff8fc280)};
    WireVisual main{3,10,99,true,{{30,18},{390,18},72},juce::Colour(0xffcc9373)};
    WireVisual other{4,20,30,false,{{230,18},{375,18},72},juce::Colour(0xffcc9373)};
    std::array edges{a,b,main,other};
    check(layer.setProjection(edges,10,true)&&layer.visibleCount()==2,"selected edge filter");
    check(!layer.beginAcceptedImpact(3)&&!layer.animationActive(),"MAIN not animated");
    check(layer.setProjection(edges,10,true,true)&&layer.visibleCount()==1,"outgoing only");
    check(layer.setProjection(edges,10,false)&&layer.visibleCount()==0&&!layer.animationActive(),"collapsed wires");
    std::array duplicated{a,a};
    check(!layer.setProjection(duplicated,10,true)&&layer.visibleCount()==0,"duplicate EdgeId rejected");
    check(layer.setProjection(edges,10,true)&&layer.visibleCount()==2,"accepted wire projection");
    check(layer.setDraft({{30,18},{190,95},72},a.colour)&&layer.draftVisible()&&layer.visibleCount()==2,"draft independent of accepted edge count");
    check(layer.edgeAt({190,95})==0,"draft not selectable as accepted edge");
    check(layer.incomingPlugAt({230,18})==1&&layer.incomingPlugAt({30,18})==2,
          "visible IN plug resolves the exact edge without reusing the OUT hit zone");
    auto parallel=a;parallel.edge=15;
    std::array overlaps{a,parallel};
    check(layer.setProjection(overlaps,10,true)&&layer.incomingPlugAt({230,18})==0,
          "two leads on an IN socket require explicit edge selection");
    layer.setSelectedEdge(15);
    check(layer.incomingPlugAt({230,18})==15,"selected lead owns the shared plug gesture");
    int grabbed=0,moved=0,released=0;
    layer.onBeginUnplug=[&](auto edge){check(edge==15,"grab preserves EdgeId");++grabbed;return true;};
    layer.onUnplug=[&](auto edge,auto,bool final){check(edge==15,"drag preserves EdgeId");if(final)++released;else ++moved;};
    const auto mouse=juce::Desktop::getInstance().getMainMouseSource();
    const auto time=juce::Time::getCurrentTime();
    const juce::Point<float> origin(230,18);
    const auto event=[&](juce::Point<float> at,bool down,bool dragged){
        return juce::MouseEvent(mouse,at,down?juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier):juce::ModifierKeys{},
            0,0,0,0,0,&layer,&layer,time,origin,time,1,dragged);
    };
    layer.mouseDown(event(origin,true,false));
    layer.mouseDrag(event({233,18},true,true));
    check(grabbed==1&&moved==0,"connected lead stays put below arming threshold");
    layer.mouseDrag(event({260,80},true,true));
    layer.mouseUp(event({260,80},false,true));
    check(moved==1&&released==1&&layer.visibleCount()==2,"gesture leaves accepted edges untouched until host ACK");
    layer.setSelectedEdge(0);
    check(layer.setProjection(edges,10,true),"restore original WIRE fixture");
    layer.clearDraft();check(!layer.draftVisible(),"draft cancel");
    check(layer.setDraft(a.geometry,a.colour),"draft restored");
    check(layer.setProjection(edges,10,false)&&!layer.draftVisible(),"fold cancels draft");
    check(layer.setProjection(edges,10,true)&&layer.visibleCount()==2,"accepted projection survives draft");
    juce::Image image(juce::Image::ARGB,400,345,true);
    juce::Graphics g(image);
    g.fillAll(juce::Colour(0xff292c2f));
    {juce::Graphics::ScopedSaveState saved(g);g.reduceClipRegion(0,0,400,115);layer.paint(g);}
    {juce::Graphics::ScopedSaveState saved(g);g.setOrigin(0,115);g.reduceClipRegion(0,0,400,115);
      juce::Path p;setWirePath(p,wireImpact(a.geometry,240));strokeWire(g,p,a.colour,true);}
    {juce::Graphics::ScopedSaveState saved(g);g.setOrigin(0,230);g.reduceClipRegion(0,0,400,115);
      juce::Path p;auto frame=wireRetract(a.geometry.out,a.geometry.in,110);setWirePath(p,frame.points);strokeWire(g,p,a.colour,true,true);
      const auto end=frame.points.back();g.setColour(a.colour);g.fillEllipse(float(end.x-frame.plugRadius),float(end.y-frame.plugRadius),float(2*frame.plugRadius),float(2*frame.plugRadius));}
    if(argc>1){auto f=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1]));check(!f.exists()||f.deleteFile(),"stale render");juce::FileOutputStream stream(f);check(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(image,stream),"write WIRE render");}
    std::cout<<"PASS: native JUCE WIRE path rendering, selected/MAIN/fold/duplicate edge isolation; static, impact and retract frame\n";return 0;
}
