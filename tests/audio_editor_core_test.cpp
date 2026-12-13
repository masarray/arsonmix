// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/audio_editor/EditorProject.h"
#include "../engine/audio_editor/CaptureIngress.h"
#include "../engine/audio_editor/WorkspacePlacement.h"
#include "../engine/audio_editor/ClipPixels.h"
#include "../engine/audio_editor/Wav24Writer.h"
#include "../engine/audio_editor/ProgressivePeaks.h"
#include "../engine/audio_editor/RecordingFileSink.h"
#include "../engine/audio_editor/RecorderService.h"
#include "../engine/audio_editor/LogicalMainTap.h"
#include "../engine/audio_editor/ProjectStore.h"
#include "../engine/audio_editor/EditorService.h"
#include "../engine/audio_editor/MainAuditionMix.h"
#include <sstream>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
using namespace armix::editor;
#define CHECK(x) do{if(!(x)){std::cerr<<"FAIL "<<__LINE__<<": "<<#x<<'\n';std::abort();}}while(false)
static bool fixtureRead(Id id,Frame at,int n,float* l,float* r){
    if(id!=1&&id!=2)return false;
    for(int i=0;i<n;++i){l[i]=float(at+i+1)*0.01f;r[i]=-l[i];}return true;
}
int main(){
    const Frame tenSeconds=480000;
    CHECK(recordPlayRange(tenSeconds,468000,{},48000).begin==0);
    CHECK(recordPlayRange(tenSeconds,467999,{},48000).begin==467999);
    CHECK(recordPlayRange(tenSeconds,tenSeconds,{},48000).begin==0);
    CHECK(recordPlayRange(4800,4400,{},48000).begin==4400);
    CHECK(recordPlayRange(4800,4600,{},48000).begin==0);
    const auto selectionAtEnd=recordPlayRange(tenSeconds,tenSeconds,{479900,480000},48000);
    CHECK(selectionAtEnd.begin==479900&&selectionAtEnd.end==tenSeconds);
    CHECK(!recordPlayRange(0,0,{},48000).valid());
    {
        const Clip c{1,100,{{1,0,200,1,{}}}};
        auto b=clipPixels(c,{0,400},400);CHECK(b&&b->x==100&&b->width==200);
        b=clipPixels(c,{150,250},120);CHECK(b&&b->x==0&&b->width==120);
        b=clipPixels(c,{200,400},100);CHECK(b&&b->x==0&&b->width==50);
        CHECK(!clipPixels(c,{0,100},100));CHECK(!clipPixels(c,{300,400},100));
        CHECK(!clipPixels(c,{0,400},0));CHECK(!clipPixels(c,{20,20},100));
        const Clip tiny{2,399,{{1,0,1,1,{}}}};
        b=clipPixels(tiny,{0,400},10);CHECK(b&&b->x==9&&b->width==1);
        const Clip far{3,maxFrame-10,{{1,0,10,1,{}}}};
        b=clipPixels(far,{maxFrame-20,maxFrame},200);CHECK(b&&b->x==100&&b->width==100);
    }
    float logicalL[2]{.25f,.5f},logicalR[2]{-.125f,.25f},tapL[2]{},tapR[2]{};
    copyDisarmedLogicalMain(logicalL,logicalR,tapL,tapR,2,2.f,false,false);
    CHECK(tapL[0]==.5f&&tapR[0]==-.25f&&tapL[1]==1.f);
    copyDisarmedLogicalMain(logicalL,logicalR,tapL,tapR,2,1.f,false,true);
    CHECK(tapL[0]==.0625f&&tapL[0]==tapR[0]&&tapL[1]==.375f);
    copyDisarmedLogicalMain(logicalL,logicalR,tapL,tapR,2,1.f,true,false);
    CHECK(tapL[0]==0&&tapR[1]==0);
    MainAuditionMix preview;std::array<float,128> ml{},mr{},plv{},prv{};
    ml.fill(.1f);mr.fill(-.1f);plv.fill(.8f);prv.fill(-.8f);
    preview.apply(1,1,ml.data(),mr.data(),128,plv.data(),prv.data(),128);
    CHECK(std::abs(ml[63]-.3f)<1e-6f&&std::abs(mr[63]+.3f)<1e-6f);
    ml.fill(.98f);mr.fill(-.6f);
    preview.apply(1,1,ml.data(),mr.data(),128,plv.data(),prv.data(),128);
    CHECK(ml[63]<=1.f&&std::abs(mr[63]+.62f)<1e-6f);
    ml.fill(.1f);mr.fill(-.1f);preview.apply(1,1,ml.data(),mr.data(),128,nullptr,nullptr,0);
    CHECK(ml[63]==.1f&&mr[63]==-.1f&&!preview.active());
    preview.apply(1,1,ml.data(),mr.data(),128,plv.data(),prv.data(),128);
    ml.fill(.1f);mr.fill(-.1f);preview.apply(2,1,ml.data(),mr.data(),128,nullptr,nullptr,0);
    CHECK(ml[0]==.1f&&mr[0]==-.1f&&!preview.active());
    preview.apply(2,0,ml.data(),mr.data(),128,plv.data(),prv.data(),128);
    CHECK(ml[0]==.1f&&mr[0]==-.1f);
    Project p(48000);CHECK(p.registerAsset(1,100,48000));CHECK(!p.registerAsset(1,101,48000));
    CHECK(!p.registerAsset(2,100,44100));CHECK(p.registerAsset(2,100,48000));
    CHECK(p.append(1,0,0,12));CHECK(p.append(2,16,10,8));
    CHECK(!p.append(1,10,0,3));CHECK(!p.append(1,100,99,2));
    CHECK(p.split(5));CHECK(p.state().clips.size()==3);
    CHECK(p.join({0,24}));CHECK(p.state().clips.size()==1);CHECK(p.state().clips[0].spans.size()==4);
    std::array<float,24> l{},r{};
    CHECK(render(p.state(),0,24,l.data(),r.data(),fixtureRead));
    CHECK(std::abs(l[0]-.01f)<1e-6f&&l[12]==0&&l[15]==0&&std::abs(l[16]-.11f)<1e-6f);
    CHECK(r[16]==-l[16]);CHECK(p.undo());CHECK(p.undo());CHECK(p.state().clips.size()==2);
    CHECK(p.cut({4,8},true));CHECK(p.clipboard().length==4&&p.state().length()==20);
    CHECK(p.paste(4,true));CHECK(p.state().length()==24);
    CHECK(render(p.state(),0,24,l.data(),r.data(),fixtureRead));CHECK(std::abs(l[7]-.08f)<1e-6f);
    CHECK(p.copy({10,18}));CHECK(!p.paste(2,false));
    CHECK(p.erase({2,6},false));CHECK(render(p.state(),0,24,l.data(),r.data(),fixtureRead));
    CHECK(l[2]==0&&l[5]==0&&std::abs(l[6]-.07f)<1e-6f);
    CHECK(p.undo());CHECK(p.redo());CHECK(!p.canRedo());
    CHECK(p.silence({6,9}));CHECK(render(p.state(),0,24,l.data(),r.data(),fixtureRead));CHECK(l[6]==0&&l[8]==0);
    Project f(48000);CHECK(f.registerAsset(1,100,48000));CHECK(f.append(1,0,0,10));
    CHECK(f.fade({0,10},true));CHECK(f.fade({0,10},false));
    CHECK(render(f.state(),0,10,l.data(),r.data(),fixtureRead));auto before=l;
    CHECK(f.split(3));CHECK(render(f.state(),0,10,l.data(),r.data(),fixtureRead));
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
    w.open();CHECK(w.desired==Placement::full);
    CHECK((w.geometry(1920,1012,34,76,372).editor==Rect{0,76,1920,936}));
    w.select(Placement::dockRight);
    auto g=w.geometry(1920,1012,34,76,372);
    CHECK(g.editor.y==76&&g.mixer.y==76&&g.editor.w==1195&&g.mixer.w==717&&g.editor.h==936&&g.splitter.w==8);
    w.select(Placement::dockLeft);g=w.geometry(1920,1012,34,76,372);
    CHECK(g.editor.x==0&&g.mixer.x==1203&&g.mixer.h==936);
    for(const int width:{940,1187,1280,1366,1920}){
        for(const auto side:{Placement::dockLeft,Placement::dockRight}){
            w.select(side);const auto compact=w.geometry(width,650,34,76,372);
            CHECK(compact.effective==side&&compact.editor.w>=560&&compact.mixer.w>=372);
            CHECK(compact.editor.w+compact.mixer.w+compact.splitter.w==width);
            CHECK(compact.editor.h==574&&compact.splitter.w==8);
        }
    }
    w.select(Placement::dockLeft);
    CHECK(w.geometry(900,720,34,76,372).effective==Placement::full&&w.desired==Placement::dockLeft);
    CHECK((w.geometry(900,720,34,76,372).editor==Rect{0,76,900,644}));
    CHECK(w.geometry(1280,480,34,76,372).effective==Placement::full);
    w.drag(1920,100,372);CHECK(w.geometry(1920,1012,34,76,372).editor.w==560);
    w.hide();w.open();CHECK(w.desired==Placement::dockLeft);w.select(Placement::floating);
    CHECK(!w.geometry(1920,1012,34,76,372).displacesBrowser);
    std::ostringstream file(std::ios::binary|std::ios::out);
    Wav24Writer writer(file,48000);CHECK(writer.good());
    CHECK(exportSelection(p.state(),{0,24},writer,fixtureRead,[]{return false;}));
    const auto bytes=file.str();CHECK(bytes.size()==44+24*6);
    CHECK(bytes.substr(0,4)=="RIFF"&&bytes.substr(8,4)=="WAVE"&&bytes.substr(36,4)=="data");
    auto u8=[&](std::size_t i){return static_cast<unsigned char>(bytes[i]);};
    CHECK(u8(40)==144&&u8(41)==0&&u8(24)==128&&u8(25)==187);
    CHECK(u8(56)==0&&u8(57)==0&&u8(58)==0); // removed range is silence
    CHECK(writer.frames()==24);
    std::ostringstream extrema(std::ios::binary|std::ios::out);
    Wav24Writer e(extrema,44100);float el[2]{-1.f,1.25f},er[2]{1.f,-1.25f};
    CHECK(e.append(el,er,2)==Wav24Writer::Result::ok);
    CHECK(e.clippedSamples()==2&&e.checkpoint()&&e.finalize());
    const auto ex=extrema.str();CHECK(static_cast<unsigned char>(ex[46])==128);
    CHECK(static_cast<unsigned char>(ex[47])==255&&static_cast<unsigned char>(ex[49])==127);
    ProgressivePeaks<4> peaks(1);float pl[8]{.1f,.2f,.3f,-.9f,.5f,.6f,.7f,.8f};
    float pr[8]{-.1f,-.2f,-.3f,.95f,-.5f,-.6f,-.7f,-.8f};
    CHECK(peaks.append(pl,pr,8));const auto view=peaks.snapshot();
    CHECK(view.frames==8&&view.framesPerBin==2&&view.bins.size()==4);
    CHECK(view.bins[1].minL==-.9f&&view.bins[1].maxR==.95f);
    // Real disk roundtrip: capture ingress -> worker file rotation -> source
    // registration -> edit -> export from a verified on-disk PCM24 asset.
    const auto stamp=std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root=std::filesystem::temp_directory_path()/("armix-editor-test-"+std::to_string(stamp));
    CHECK(std::filesystem::create_directory(root));
    {
        RecordingFileSink sink;CHECK(sink.begin(root,1));
        CaptureIngress<8,4> ingress;CHECK(ingress.open(1));
        float xl[4]{.125f,.25f,.375f,.5f},xr[4]{-.125f,-.25f,-.375f,-.5f};
        CHECK(ingress.push(1,10,48000,xl,xr,4));
        CHECK(ingress.push(1,11,44100,xl,xr,4));ingress.close();
        while(const auto* b=ingress.front()){CHECK(sink.append(*b));ingress.consume();}
        CHECK(ingress.closedAndDrained()&&sink.finish()&&sink.sealed().size()==2);
        CHECK(sink.sealed()[0].rate==48000&&sink.sealed()[1].rate==44100);
        CHECK(sink.sealed()[0].frames==4&&sink.sealed()[1].frames==4);
        OwnedWav24Reader source(sink.sealed()[0].file);
        CHECK(source.valid()&&source.frames()==4&&source.rate()==48000);
        Project captured(48000);CHECK(captured.registerAsset(1,source.frames(),source.rate()));
        CHECK(captured.append(1,0,0,source.frames()));CHECK(captured.erase({1,3},true));
        CHECK(captured.join({0,2}));CHECK(captured.state().length()==2);
        auto diskRead=[&](Id id,Frame at,int n,float* a,float* b){return id==1&&source.read(at,n,a,b);};
        CHECK(render(captured.state(),0,2,l.data(),r.data(),diskRead));
        CHECK(l[0]==.125f&&l[1]==.5f&&r[1]==-.5f);
        const auto out=root/"edited.wav";
        {
            std::ofstream stream(out,std::ios::binary);
            Wav24Writer edited(stream,48000);CHECK(exportSelection(captured.state(),{0,2},edited,diskRead,[]{return false;}));
            stream.close();CHECK(!stream.fail());
        }
        OwnedWav24Reader edited(out);CHECK(edited.valid()&&edited.frames()==2);
        CHECK(edited.read(0,2,l.data(),r.data())&&l[1]==.5f&&r[0]==-.125f);
        CHECK(source.frames()==4); // original take unchanged
        ProjectStore store(48000);CHECK(store.create(root/"project"));
        CHECK(store.adopt(sink.sealed()[0].file,true));
        ProjectStore mixed(48000);CHECK(mixed.create(root/"mixed"));
        CHECK(mixed.adopt(sink.sealed()[1].file,true));
        CHECK(mixed.project().state().length()==5);
        StereoRateConverter converter(48000,16000);
        CHECK(converter.outputLength(48000)==16000);
        auto constant=[](Frame,int n,float* a,float* b){std::fill_n(a,n,.25f);std::fill_n(b,n,-.5f);return true;};
        CHECK(converter.read(48000,0,24,l.data(),r.data(),constant));
        for(int i=0;i<24;++i)CHECK(std::abs(l[i]-.25f)<1e-6f&&std::abs(r[i]+.5f)<1e-6f);
        // 12 kHz input at 48k must not alias into the 16k output passband.
        auto tone=[](Frame at,int n,float* a,float* b){
            for(int i=0;i<n;++i){a[i]=float(std::sin(2*std::numbers::pi*.25*double(at+i)));b[i]=-a[i];}return true;
        };
        CHECK(converter.read(48000,100,24,l.data(),r.data(),tone));
        for(int i=0;i<24;++i)CHECK(std::abs(l[i])<.002f&&std::abs(r[i])<.002f);
        CHECK(!mixed.importDecoded(48000,100,constant,[]{return true;}));
        CHECK(mixed.project().state().length()==5);
        CHECK(store.project().erase({1,3},true));CHECK(store.project().join({0,2}));
        auto frozen=store.project().state();auto rd=store.reader();
        auto gain=peakGain(frozen,{0,2},.75,rd,[]{return false;});
        CHECK(gain&&*gain==1.5);
        CHECK(store.project().gain({0,2},*gain,frozen.revision));
        CHECK(!store.project().gain({0,2},*gain,frozen.revision));
        auto peaks=viewportPeaks(store.project().state(),{0,2},2,rd,[]{return false;});
        CHECK(peaks&&(*peaks)[1].maxL==.75f&&(*peaks)[1].minR==-.75f);
        CHECK(!viewportPeaks(store.project().state(),{0,2},2,rd,[]{return true;}));
        CHECK(store.save());
        ProjectStore reopened(44100);CHECK(reopened.open(root/"project"));
        CHECK(reopened.project().rate()==48000&&reopened.project().state().length()==2);
        auto rr=reopened.reader();
        CHECK(render(reopened.project().state(),0,2,l.data(),r.data(),rr)&&l[1]==.75f);
        CHECK(reopened.project().split(1));
        CHECK(reopened.project().state().clips[0].id!=reopened.project().state().clips[1].id);
        CHECK(!reopened.open(root/"missing")&&reopened.project().state().length()==2);
    }
    {
        RecorderService svc;
        auto waitFor=[&](auto&& pred){
            const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(4);
            while(std::chrono::steady_clock::now()<end){
                if(pred())return true;
                std::this_thread::sleep_for(std::chrono::milliseconds(3));
            }
            return false;
        };
        CHECK(svc.record(root)==1);CHECK(svc.record(root)==0);
        CHECK(waitFor([&]{return svc.ticket()!=0;}));const auto first=svc.ticket();
        float rl[4]{.125f,.25f,.375f,.5f},rr[4]{-.125f,-.25f,-.375f,-.5f};
        CHECK(svc.publish(first,20,48000,rl,rr,4));
        CHECK(waitFor([&]{return svc.snapshot().phase==CapturePhase::recording;}));
        svc.pause();CHECK(!svc.ticket());
        CHECK(waitFor([&]{return svc.snapshot().phase==CapturePhase::paused;}));
        CHECK(!svc.publish(first,20,48000,rl,rr,4));
        svc.record(root);CHECK(waitFor([&]{return svc.ticket()!=0;}));const auto second=svc.ticket();
        CHECK(second>first&&svc.publish(second,20,48000,rl,rr,4));
        svc.unavailable(second);CHECK(svc.publish(second,20,48000,rl,rr,4));
        svc.stop();CHECK(!svc.ticket());
        CHECK(waitFor([&]{const auto x=svc.snapshot();return x.phase==CapturePhase::ready&&x.sealed.size()==2;}));
        const auto done=svc.snapshot();CHECK(done.framesWritten==12&&done.discardedFrames==0);
        CHECK(done.sealed[0].frames==8&&done.sealed[1].frames==4);
        CHECK(done.session==1&&done.error.empty());
        svc.record(root);
        CHECK(waitFor([&]{return svc.ticket()!=0;}));
        const auto completed=svc.takeCompleted();
        CHECK(completed.size()==2&&completed[0].frames==8&&completed[1].frames==4);
        CHECK(svc.takeCompleted().empty());
        svc.stop();
        CHECK(waitFor([&]{return !svc.ticket()&&svc.snapshot().desired==CaptureIntent::stopped;}));
    }
    {
        // Same admitted MAIN PCM may be consumed by Record and an explicit
        // SoundPad take. Stopping the pad never stops or steals Record.
        RecorderService record,pad;
        const auto waitFor=[](auto test){
            for(int i=0;i<1000;++i){
                if(test())return true;
                std::this_thread::sleep_for(std::chrono::milliseconds(3));
            }
            return false;
        };
        CHECK(record.record(root/"record-main")==1&&pad.record(root/"record-pad")==1);
        CHECK(waitFor([&]{return record.ticket()&&pad.ticket();}));
        const auto recordTicket=record.ticket(),padTicket=pad.ticket();
        const float left[4]{.25f,.125f,.375f,.5f},right[4]{-.25f,-.125f,-.375f,-.5f};
        CHECK(record.publish(recordTicket,27,48000,left,right,4));
        CHECK(pad.publish(padTicket,27,48000,left,right,4));
        pad.stop();
        CHECK(record.ticket()==recordTicket&&!pad.publish(padTicket,27,48000,left,right,4));
        CHECK(record.publish(recordTicket,27,48000,left,right,4));
        record.stop();
        CHECK(waitFor([&]{return record.snapshot().phase==CapturePhase::ready&&
            record.snapshot().framesWritten==8&&pad.snapshot().phase==CapturePhase::ready&&pad.snapshot().framesWritten==4;}));
        const auto r=record.takeCompleted(),p=pad.takeCompleted();
        CHECK(r.size()==1&&p.size()==1&&r[0].frames==8&&p[0].frames==4&&r[0].file!=p[0].file);
    }
    {
        RecorderService recorder;PreviewTransport preview;preview.deviceRate(48000);
        EditorService service(recorder,preview,root/"sessions");
        auto waitFor=[&](auto&& pred){
            const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(5);
            while(std::chrono::steady_clock::now()<end){
                if(pred())return true;
                std::this_thread::sleep_for(std::chrono::milliseconds(3));
            }
            return false;
        };
        service.record();CHECK(waitFor([&]{return recorder.ticket()!=0;}));
        float x[8]{.125f,.25f,.375f,.5f,.625f,.75f,.5f,.25f};
        CHECK(recorder.publish(recorder.ticket(),7,48000,x,x,8));
        service.stopCapture();
        CHECK(waitFor([&]{auto v=service.view();return v&&v->timeline.length()==8&&!v->dirty;}));
        EditorCommand cut;cut.op=EditorOp::erase;cut.id=1;cut.range={2,4};
        CHECK(service.submit(cut));
        CHECK(waitFor([&]{auto v=service.view();return v&&v->ack==1&&v->ok&&v->timeline.length()==6;}));
        EditorCommand view;view.op=EditorOp::viewport;view.id=2;view.range={0,6};view.columns=6;
        CHECK(service.submit(view));CHECK(waitFor([&]{auto v=service.view();return v&&v->wave&&v->wave->bins.size()==6&&v->overview==v->wave;}));
        const auto fullOverview=service.view()->overview;
        view.id=22;view.range={1,4};view.columns=3;
        CHECK(service.submit(view));CHECK(waitFor([&]{auto v=service.view();return v&&v->ack==22&&v->wave&&v->wave->range.begin==1&&v->overview==fullOverview;}));
        EditorCommand play;play.op=EditorOp::play;play.id=3;play.range={0,6};
        CHECK(service.submit(play));
        CHECK(waitFor([&]{auto v=service.view();return v&&v->ack==3&&v->ok;}));
        CHECK(preview.pull(l.data(),r.data(),6,48000,false)==0);
        CHECK(waitFor([&]{return preview.pull(l.data(),r.data(),6,48000,true)==6;}));
        CHECK(l[0]==.125f&&l[2]==.625f&&r[5]==.25f);
        CHECK(preview.status().phase==PreviewTransport::Phase::stopped);
        const auto eof=preview.status().cursor;CHECK(eof==6);
        play.id=30;play.range=recordPlayRange(6,eof,{},48000);CHECK(service.submit(play));
        CHECK(waitFor([&]{auto v=service.view();return v&&v->ack==30&&v->ok;}));
        CHECK(waitFor([&]{return preview.pull(l.data(),r.data(),6,48000,true)==6;}));
        CHECK(l[0]==.125f&&r[5]==.25f);
        service.stopPreview();CHECK(preview.pull(l.data(),r.data(),6,48000,true)==0);
        preview.setMonitorGain(0.f);play.id=31;CHECK(service.submit(play));
        CHECK(waitFor([&]{auto v=service.view();return v&&v->ack==31&&v->ok;}));
        CHECK(waitFor([&]{return preview.pull(l.data(),r.data(),6,48000,true)==6;}));
        for(int i=0;i<6;++i)CHECK(l[i]==0.f&&r[i]==0.f);
        preview.setMonitorGain(.5f);play.id=32;CHECK(service.submit(play));
        CHECK(waitFor([&]{auto v=service.view();return v&&v->ack==32&&v->ok;}));
        CHECK(waitFor([&]{return preview.pull(l.data(),r.data(),6,48000,true)==6;}));
        CHECK(l[0]==.0625f&&l[2]==.3125f&&r[5]==.125f);
        service.stopPreview();preview.setMonitorGain(0.f);
        EditorCommand out;out.op=EditorOp::exportAudio;out.id=4;out.range={0,6};out.path=root/"service-export.wav";
        CHECK(service.submit(out));CHECK(waitFor([&]{auto v=service.view();return v&&v->ack==4&&v->ok;}));
        OwnedWav24Reader exported(out.path);CHECK(exported.valid()&&exported.frames()==6);
    }
    {
        // Deliberately hold a non-RT decoder to reproduce Play queued behind
        // file work followed by immediate Stop. No stale audition may start.
        RecorderService recorder;PreviewTransport preview;preview.deviceRate(48000);
        std::atomic<bool> entered{false},release{false};
        EditorService service(recorder,preview,root/"intent-sessions",48000,
            [&](ProjectStore&,const fs::path&,const EditorService::Cancel& cancel){
                entered.store(true);
                while(!release.load()&&!cancel())std::this_thread::sleep_for(std::chrono::milliseconds(1));
                return false;
            });
        auto waitFor=[&](auto&& pred){
            const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
            while(std::chrono::steady_clock::now()<deadline){
                if(pred())return true;
                std::this_thread::sleep_for(std::chrono::milliseconds(3));
            }
            return false;
        };
        service.record();CHECK(waitFor([&]{return recorder.ticket()!=0;}));
        float x[4]{.125f,.25f,.375f,.5f};
        CHECK(recorder.publish(recorder.ticket(),1,48000,x,x,4));service.stopCapture();
        CHECK(waitFor([&]{auto v=service.view();return v&&v->timeline.length()==4;}));
        EditorCommand imp;imp.op=EditorOp::importAudio;imp.id=1;imp.path=root/"blocked.wav";
        CHECK(service.submit(imp));CHECK(waitFor([&]{return entered.load();}));
        EditorCommand play;play.op=EditorOp::play;play.id=2;play.range={0,4};
        CHECK(service.submit(play));service.stopPreview();release.store(true);
        CHECK(waitFor([&]{auto v=service.view();return v&&v->ack==2;}));
        CHECK(!preview.requested()&&preview.pull(l.data(),r.data(),4,48000,true)==0);
    }
    {
        ProjectStore recovery(48000);CHECK(recovery.create(root/"recovery"));
        RecordingFileSink sink;CHECK(sink.begin(recovery.root()/"takes",1));
        CaptureIngress<4,4> q;CHECK(q.open(1));float x[4]{.125f,.25f,.5f,.75f};
        CHECK(q.push(1,1,48000,x,x,4));CHECK(sink.append(*q.front()));q.consume();
        CHECK(sink.recentPeak().maxL==.75f&&sink.peaks().snapshot().frames==4);
        CHECK(sink.finish());
        ProjectStore reopened(48000);CHECK(reopened.open(recovery.root()));
        CHECK(reopened.recoverSealed([]{return false;}));CHECK(reopened.project().state().length()==4);
        CHECK(reopened.save());
        ProjectStore again(48000);CHECK(again.open(recovery.root()));
        CHECK(again.recoverSealed([]{return false;}));CHECK(again.project().state().length()==4);
        CHECK(again.project().erase({0,4},true));CHECK(again.save());
        CHECK(reopened.open(recovery.root()));CHECK(reopened.recoverSealed([]{return false;}));
        CHECK(reopened.project().state().length()==0);
    }
    {
        const auto sessionRoot=root/"restart";
        CHECK(fs::create_directory(sessionRoot));
        ProjectStore store(48000);CHECK(store.create(sessionRoot/"Session-1"));
        RecordingFileSink sink;CHECK(sink.begin(store.root()/"takes",1));
        CaptureIngress<4,4> q;CHECK(q.open(1));float x[4]{.125f,.25f,.5f,.75f};
        CHECK(q.push(1,1,48000,x,x,4));CHECK(sink.append(*q.front()));q.consume();CHECK(sink.finish());
        // Simulate process exit after file seal but before manifest admission.
        RecorderService recorder;PreviewTransport preview;
        EditorService service(recorder,preview,sessionRoot);
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
        bool ready=false;
        while(std::chrono::steady_clock::now()<deadline){
            const auto v=service.view();
            if(v&&v->timeline.length()==4&&!v->dirty){ready=true;break;}
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        CHECK(ready);
        ProjectStore verify(48000);CHECK(verify.open(store.root()));
        CHECK(verify.recoverSealed([]{return false;}));CHECK(verify.project().state().length()==4);
    }
    {
        ProjectStore store(48000);CHECK(store.create(root/"partial-recovery"));
        const auto take=store.root()/"takes"/"Take-1";
        CHECK(fs::create_directories(take));
        const auto partial=take/"Part-1.wav.partial",final=take/"Part-1.wav";
        float x[4]{.125f,.25f,.5f,.75f};
        {std::ofstream out(partial,std::ios::binary);Wav24Writer writer(out,48000);
         CHECK(writer.append(x,x,4)==Wav24Writer::Result::ok);CHECK(writer.checkpoint());
         CHECK(writer.append(x,x,4)==Wav24Writer::Result::ok);}
        const auto originalSize=fs::file_size(partial);
        CHECK(originalSize==44+8*6);
        CHECK(store.recoverSealed([]{return false;}));CHECK(!fs::exists(final));
        CHECK(!OwnedWav24Reader::recoverCheckpoint(partial,final,[]{return true;}));CHECK(!fs::exists(final));
        CHECK(store.recoverSealed([]{return false;},true));
        CHECK(store.project().state().length()==4&&fs::file_size(partial)==originalSize);
        OwnedWav24Reader reader(final);CHECK(reader.valid()&&reader.frames()==4);
        CHECK(reader.read(0,4,l.data(),r.data())&&l[3]==.75f);
        CHECK(store.save());
        ProjectStore reopened(48000);CHECK(reopened.open(store.root()));
        CHECK(reopened.recoverSealed([]{return false;},true));CHECK(reopened.project().state().length()==4);
        CHECK(reopened.project().erase({0,4},true));CHECK(reopened.save());
        CHECK(store.open(reopened.root()));CHECK(store.recoverSealed([]{return false;},true));
        CHECK(store.project().state().length()==0);
        const auto broken=take/"Part-2.wav.partial";
        {std::ofstream out(broken,std::ios::binary);Wav24Writer writer(out,48000);
         CHECK(writer.append(x,x,4)==Wav24Writer::Result::ok);CHECK(writer.checkpoint());}
        fs::resize_file(broken,44+6);
        CHECK(!store.recoverSealed([]{return false;},true));
        CHECK(!fs::exists(take/"Part-2.wav")&&fs::file_size(broken)==50);
        const auto zero=take/"Part-3.wav.partial";
        {std::ofstream out(zero,std::ios::binary);Wav24Writer writer(out,48000);
         CHECK(writer.append(x,x,4)==Wav24Writer::Result::ok);}
        CHECK(!OwnedWav24Reader::recoverCheckpoint(zero,take/"Part-3.wav",[]{return false;}));
        CHECK(fs::exists(zero)&&!fs::exists(take/"Part-3.wav"));
    }
    CHECK(std::filesystem::remove_all(root)>0);
    std::cout<<"Audio Editor timeline PCM, capture prefix, real disk WAV24 record/edit/export, real peaks and workspace geometry PASS\n";
}
