// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/bender/EditorViewModel.h"
#include <cstdio>
#include <cstdlib>
#include <new>
#include <vector>
using namespace arsonmix::bender;
static bool rt=false;static unsigned allocations=0;
void* operator new(std::size_t n){if(rt)++allocations;if(void* p=std::malloc(n))return p;throw std::bad_alloc();}
void operator delete(void* p)noexcept{std::free(p);}void operator delete(void* p,std::size_t)noexcept{std::free(p);}
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);return 1;}}while(false)
static constexpr int fs=48000;
static double amplitude(const std::vector<float>& x,double f,int a,int b){double re=0,im=0;for(int i=a;i<b;++i){const double t=6.283185307179586*f*i/fs;re+=x[i]*std::cos(t);im+=x[i]*std::sin(t);}return 2*std::hypot(re,im)/(b-a);}
static bool render(NativeCore& c,std::vector<float>& l,std::vector<float>* r,int block){for(int i=0;i<int(l.size());i+=block){rt=true;const bool ok=c.render(l.data()+i,r?r->data()+i:nullptr,std::min(block,int(l.size())-i));rt=false;if(!ok)return false;}return true;}
int main(){
    NativeCore c;CHECK(!c.prepare(32000,64));CHECK(!c.prepare(fs,0));CHECK(c.prepare(fs,512));CHECK(c.quiescent());
    std::vector<float> in(fs),right(fs);for(int i=0;i<fs;++i){in[i]=.15f*std::sin(float(6.283185307179586*200*i/fs));right[i]=in[i]+.03f*std::sin(float(6.283185307179586*317*i/fs));}
    auto l=in,r=right;CHECK(render(c,l,&r,64));CHECK(l==in&&r==right);
    EditorViewModel vm(c);auto s=vm.state();s.link=true;s.voice.pitch=3;s.voice.formant=1;CHECK(vm.submit(s));CHECK(vm.pending());vm.setVoice(0,12);CHECK(vm.state().voice.pitch==12&&vm.state().voice.formant==10);vm.setVoice(1,-12);CHECK(vm.state().voice.pitch==-10&&vm.state().voice.formant==-12);vm.beginFine();vm.fine(50);CHECK(vm.state().voice.formant==-11.5f&&vm.state().voice.pitch==-9.5f);vm.fine(80);CHECK(std::abs(vm.state().voice.formant+11.2f)<1e-5f);vm.endFine();
    CHECK(vm.recall(1));CHECK(vm.presetIndex()==1);CHECK(vm.swapAB()&&vm.presetIndex()==0);CHECK(vm.swapAB()&&vm.presetIndex()==1);
    // Manual tempo uses one menu table and one checked CONTROL transaction.
    for(int i=0;i<int(EditorViewModel::manualTempos.size());++i){
        const auto before=vm.state();CHECK(vm.setManualTempo(i));
        auto expected=before;expected.tempo=float(EditorViewModel::manualTempos[std::size_t(i)]);
        CHECK(encodeWords(vm.state())==encodeWords(expected));c.consume();CHECK(c.quiescent());
    }
    const auto tempoRevision=c.port.revision();CHECK(!vm.setManualTempo(-1));CHECK(!vm.setManualTempo(int(EditorViewModel::manualTempos.size())));CHECK(c.port.revision()==tempoRevision);
    s=preset(0);s.voice.pitch=7;CHECK(vm.submit(s));CHECK(!c.quiescent());c.consume();CHECK(c.quiescent());
    CHECK(c.prepare(fs,512));l=in;r=right;CHECK(render(c,l,&r,64));CHECK(l==r);const double shifted=amplitude(l,200*std::exp2(7./12),24000,48000),original=amplitude(l,200,24000,48000),side=amplitude(l,317,24000,48000);std::printf("Stereo fully wet coherent, original/target %.6f side/target %.6f\n",original/shifted,side/shifted);
    CHECK(shifted>.03&&original<.03*shifted&&side<.03*shifted);
    s=preset(0);s.voice.pitch=7;s.voice.mix=0;CHECK(vm.submit(s));CHECK(c.prepare(fs,512));l=in;r=right;CHECK(render(c,l,&r,64));CHECK(l==in&&r==right);
    // All four sources and all three destinations are wired through one snapshot.
    s=preset(7);s.voice.pitch=3;s.motion[0].rate=4;s.motion[0].smooth=.05f;s.motion[1].enabled=true;s.motion[1].sequence=true;s.motion[1].sync=true;s.motion[1].beats=.5f;s.motion[1].count=4;s.motion[1].steps={-.5f,1.f,-1.f,.25f};s.amEnabled=s.ptEnabled=true;s.routes[0]={2,1,0};s.routes[1]={3,-2,.1f};s.routes[2]={.5f,1,-.2f};s.routes[3]={1,2,.1f};CHECK(vm.submit(s));
    const auto encoded=c.port.encode();NativeCore d;CHECK(d.port.decode(encoded.data(),encoded.size()));CHECK(encodeWords(s)==encodeWords(d.port.requested()));auto bad=encoded;bad[0]='X';CHECK(!d.port.decode(bad.data(),bad.size()));bad=encoded;bad[4]=0;bad[5]=0;bad[6]=0xc0;bad[7]=0x7f;CHECK(!d.port.decode(bad.data(),bad.size()));CHECK(encodeWords(s)==encodeWords(d.port.requested()));
    // Same prepare order and WASAPI rate/quantum as the reported FIELD.
    NativeCore wasapi;
    CHECK(wasapi.prepare(48000,480));
    CHECK(wasapi.port.decode(encoded.data(),encoded.size()));
    wasapi.consume();
    CHECK(wasapi.quiescent()&&wasapi.port.encode()==encoded);
    CHECK(c.prepare(fs,512)&&d.prepare(fs,512));c.enableTelemetry(true);d.enableTelemetry(false);const auto revC=c.telemetryRevision(),revD=d.telemetryRevision();l=in;r=right;auto l2=l,r2=r;CHECK(render(c,l,&r,64));CHECK(render(d,l2,&r2,127));CHECK(l==l2&&r==r2);CHECK(l!=in);CHECK(c.detectedHz()>0&&std::isfinite(c.sourceValue(0)));CHECK(d.detectedHz()==0);
    // Real phase publication follows the audio quantum and existing 30 Hz
    // cadence, does not run when disabled and cannot change PCM.
    constexpr unsigned telemetryPeriod=fs/30;
    CHECK(c.telemetryRevision()-revC==in.size()/telemetryPeriod);
    CHECK(d.telemetryRevision()==revD);
    const auto lastSample=(in.size()/telemetryPeriod)*telemetryPeriod-1;
    for(unsigned i=0;i<2;++i){
        const auto& m=s.motion[i];const float rate=m.sync?s.tempo/(60.f*m.beats):m.rate;
        const float expectedRaw=float(lastSample/32)*rate*32.f/fs;
        const float raw=vm.motionPhase(i);CHECK(std::isfinite(raw));
        const float expected=expectedRaw-std::floor(expectedRaw),actual=raw-std::floor(raw);
        const float delta=std::abs(expected-actual);
        CHECK(std::min(delta,1.f-delta)<.005f);
    }
    std::printf("FLUX phase telemetry cadence and real phase readback PASS\n");
    // Modulation is not just a moving display: each source changes rendered PCM.
    for(unsigned source=0;source<4;++source){auto only=s;for(unsigned j=0;j<4;++j)if(j!=source)only.routes[j]={};CHECK(c.port.submit(only));CHECK(c.prepare(fs,512));l=in;CHECK(render(c,l,nullptr,64));auto off=only;off.routes[source]={};CHECK(d.port.submit(off));CHECK(d.prepare(fs,512));l2=in;CHECK(render(d,l2,nullptr,64));CHECK(l!=l2);}
    // Warm Vocal, host callback larger/smaller than the prepare hint.
    // Before this fix, valid oversized blocks were rejected and the JUCE
    // wrapper cleared the complete block. No buffer needs resizing here.
    s=preset(1);CHECK(c.port.submit(s)&&d.port.submit(s));
    CHECK(c.prepare(fs,64)&&d.prepare(fs,1));
    l=in;l2=in;CHECK(render(c,l,nullptr,1024));CHECK(render(d,l2,nullptr,7));
    CHECK(l==l2);CHECK(l!=in);
    std::printf("Warm Vocal variable/oversized block partition PASS\n");
    CHECK(allocations==0);CHECK(c.storageBytes()<128*1024);CHECK(c.latency()==0);std::printf("Native core state/ACK, stereo identity, coherent wet, A/B/link/fine, four source PCM and partition/telemetry invariance PASS; storage %zu B, allocations %u\n",c.storageBytes(),allocations);
    return 0;
}
