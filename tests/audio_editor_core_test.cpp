// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/audio_editor/EditorProject.h"
#include "../engine/audio_editor/CaptureIngress.h"
#include "../engine/audio_editor/WorkspacePlacement.h"
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
using namespace armix::editor;
#define CHECK(x) do{if(!(x)){std::cerr<<"FAIL "<<__LINE__<<": "<<#x<<'\n';std::abort();}}while(false)
static bool read(Id id,Frame at,int n,float* l,float* r){
    if(id!=1&&id!=2)return false;
    for(int i=0;i<n;++i){l[i]=float(at+i+1)*0.01f;r[i]=-l[i];}return true;
}
int main(){
    Project p(48000);CHECK(p.registerAsset(1,100,48000));CHECK(!p.registerAsset(1,101,48000));
    CHECK(!p.registerAsset(2,100,44100));CHECK(p.registerAsset(2,100,48000));
    CHECK(p.append(1,0,0,12));CHECK(p.append(2,16,10,8));
    CHECK(!p.append(1,10,0,3));CHECK(!p.append(1,100,99,2));
    CHECK(p.split(5));CHECK(p.state().clips.size()==3);
    CHECK(p.join({0,24}));CHECK(p.state().clips.size()==1);CHECK(p.state().clips[0].spans.size()==4);
    std::array<float,24> l{},r{};
    CHECK(render(p.state(),0,24,l.data(),r.data(),read));
    CHECK(std::abs(l[0]-.01f)<1e-6f&&l[12]==0&&l[15]==0&&std::abs(l[16]-.11f)<1e-6f);
    CHECK(r[16]==-l[16]);CHECK(p.undo());CHECK(p.undo());CHECK(p.state().clips.size()==2);
    CHECK(p.cut({4,8},true));CHECK(p.clipboard().length==4&&p.state().length()==20);
    CHECK(p.paste(4,true));CHECK(p.state().length()==24);
    CHECK(render(p.state(),0,24,l.data(),r.data(),read));CHECK(std::abs(l[7]-.08f)<1e-6f);
    CHECK(p.copy({10,18}));CHECK(!p.paste(2,false));
    CHECK(p.erase({2,6},false));CHECK(render(p.state(),0,24,l.data(),r.data(),read));
    CHECK(l[2]==0&&l[5]==0&&std::abs(l[6]-.07f)<1e-6f);
    CHECK(p.undo());CHECK(p.redo());CHECK(!p.canRedo());
    CHECK(p.silence({6,9}));CHECK(render(p.state(),0,24,l.data(),r.data(),read));CHECK(l[6]==0&&l[8]==0);
    Project f(48000);CHECK(f.registerAsset(1,100,48000));CHECK(f.append(1,0,0,10));
    CHECK(f.fade({0,10},true));CHECK(f.fade({0,10},false));
    CHECK(render(f.state(),0,10,l.data(),r.data(),read));auto before=l;
    CHECK(f.split(3));CHECK(render(f.state(),0,10,l.data(),r.data(),read));
    for(int i=0;i<10;++i)CHECK(std::abs(l[i]-before[i])<1e-7f);
    CHECK(f.gain({0,10},2,f.state().revision));CHECK(!f.gain({0,10},2,0));
    auto id=f.state().clips.front().id;CHECK(f.trim(id,{1,3}));CHECK(f.move(id,12));CHECK(!f.move(id,4));
    CHECK(!render(f.state(),0,10,l.data(),r.data(),[](Id,Frame,int,float*,float*){return false;}));
    for(int i=0;i<10;++i)CHECK(l[i]==0&&r[i]==0);
    CaptureIngress<3,4> q;CHECK(q.open(1));float a[8]{1,2,3,4,5,6,7,8};
    CHECK(q.push(1,9,48000,a,a,8));CHECK(q.front()->frames==4&&q.front()->left[3]==4);
    CHECK(!q.push(1,9,48000,a,a,8));CHECK(q.failedTicket()==1&&!q.requested());
    q.consume();CHECK(q.front()->left[0]==5&&q.front()->sequence==1);q.consume();
    CHECK(q.closedAndDrained());CHECK(q.open(2));CHECK(!q.push(1,9,48000,a,a,4));
    CHECK(q.push(2,10,44100,a,a,4));q.close();CHECK(!q.closedAndDrained());
    CHECK(q.front()->ticket==2&&q.front()->epoch==10&&q.front()->rate==44100);q.consume();
    CHECK(q.closedAndDrained());CHECK(!q.open(2));
    WorkspacePlacement w;CHECK(w.geometry(1920,1012,34,76,372).effective==Placement::hidden);
    w.open();CHECK(w.desired==Placement::full);w.select(Placement::dockRight);
    auto g=w.geometry(1920,1012,34,76,372);
    CHECK(g.editor.w==1195&&g.mixer.w==717&&g.editor.h==936&&g.splitter.w==8);
    w.select(Placement::dockLeft);g=w.geometry(1920,1012,34,76,372);
    CHECK(g.editor.x==0&&g.mixer.x==1203&&g.mixer.h==936);
    CHECK(w.geometry(1280,720,34,76,372).effective==Placement::full&&w.desired==Placement::dockLeft);
    w.drag(1920,100,372);CHECK(w.geometry(1920,1012,34,76,372).editor.w==960);
    w.hide();w.open();CHECK(w.desired==Placement::dockLeft);w.select(Placement::floating);
    CHECK(!w.geometry(1920,1012,34,76,372).displacesBrowser);
    std::cout<<"Audio Editor timeline PCM, capture prefix and workspace geometry PASS\n";
}
