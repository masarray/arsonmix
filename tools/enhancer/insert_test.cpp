// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/builtin_fx/enhancer/Insert.h"
#include <array>
#include <cstdio>
#include <cstdlib>
using namespace armix::builtin_fx::enhancer;
static void check(bool b,const char* s){if(!b){std::fprintf(stderr,"FAIL %s\n",s);std::exit(1);}}
int main(){
 for(double fs:{44100.,48000.,88200.,96000.,192000.}){
  Insert i;check(i.prepare(fs,2,19),"prepare");
  StateCodec::Bytes orig{},saved{},roundtrip{};
  check(i.save(orig),"default capture");
  Parameters p{.87f,.9f,.33f,.67f,.2f,-3.5f,false};
  check(StateCodec::encode(p,saved),"encode");
  auto bad=saved;bad[4]=2;check(!i.restore(bad.data(),bad.size()),"bad version");
  bad=saved;bad[7]=1;check(!i.restore(bad.data(),bad.size()),"reserved");
  bad=saved;bad[8]=0;bad[9]=0;bad[10]=0xc0;bad[11]=0x7f;
  check(!i.restore(bad.data(),bad.size()),"NaN");
  check(!i.restore(saved.data(),saved.size()-1),"truncated");
  check(i.save(roundtrip)&&orig==roundtrip,"invalid state atomic");
  check(i.restore(saved.data(),saved.size())&&i.save(roundtrip)&&saved==roundtrip,"restore");
  Core reference;check(reference.prepare(fs,2,p),"reference");
  i.seal();check(!i.restore(orig.data(),orig.size()),"sealed");
  std::array<float,64> l{},r{},a{},b{};
  l.fill(.1f);r.fill(-.08f);a=l;b=r;
  i.requestObservation();check(i.process(l.data(),r.data(),l.size()),"process");
  check(reference.process(a.data(),b.data(),a.size())&&a==l&&b==r,"first block exact restored PCM");
  Insert::Observation o{};check(i.pollObservation(o)&&o.epoch==19&&o.frames==64&&o.peakL>0&&o.peakR>0&&!o.bypassed,"real peak");
  check(!i.pollObservation(o),"no fabricated samples");
  check(!i.submit({20,1,p}),"stale epoch");
  check(i.submit({19,1,Parameters::neutral()})&&!i.save(roundtrip),"pending capture rejected");
  i.onBypass(true,true);i.consume();i.requestObservation();
  l.fill(.2f);r.fill(-.2f);check(i.process(l.data(),r.data(),l.size()),"warm bypass");
  check(!i.save(roundtrip),"unread ack");
  Control::Ack ack{};check(i.poll(ack)&&ack.applied&&ack.revision==1&&!i.poll(ack),"once-only ACK");
  check(i.pollObservation(o)&&o.bypassed&&o.peakL==0&&o.peakR==0&&o.bassPulse==0,"bypass meter and bass light blackout");
  check(i.save(roundtrip)&&i.accepted().amount==0&&i.revision()==1,"accepted capture");
  i.onBypass(false,false);i.requestObservation();l.fill(.2f);r.fill(.3f);check(i.process(l.data(),r.data(),l.size()),"wake");
  check(i.pollObservation(o)&&!o.bypassed&&o.peakL>0&&o.frames==192,"wake meter");
 }
 // Separate stable catalog versions restore identical parameter bytes but
 // deliberately retain their own DSP character. V1 must match its legacy kernel.
 {
  const Parameters p{.85f,.8f,.5f,.7f,.65f,0.f,true};
  Insert v1,v2;LegacyCore reference;
  check(v1.prepare(48000.,2,41,p,false)&&v2.prepare(48000.,2,42,p,true)&&reference.prepare(48000.,2,p),"distinct version prepare");
  StateCodec::Bytes bytes{};check(StateCodec::encode(p,bytes)&&v1.restore(bytes.data(),bytes.size()),"legacy restore keeps version");
  std::array<float,128> a{},b{},l{},r{},x{},y{};
  bool different=false;
  for(int j=0;j<24;++j){
   for(std::size_t k=0;k<a.size();++k){a[k]=.13f*float(std::sin(.03*(j*128+k)));b[k]=.11f*float(std::cos(.45*(j*128+k)));}
   l=a;r=b;x=a;y=b;
   check(reference.process(a.data(),b.data(),a.size())&&v1.process(l.data(),r.data(),l.size())&&v2.process(x.data(),y.data(),x.size()),"both kernels render");
   check(a==l&&b==r,"V1 equals historical reference PCM");
   different|=(x!=l||y!=r);
  }
  check(different,"V2 is a distinct sound, not a second label");
 }
 // A transient between GUI polls must not disappear from the meter.
 Insert meter;check(meter.prepare(48000.,2,27,Parameters::neutral()),"meter prepare");
 std::array<float,64> l{},r{};Insert::Observation observation{};
 meter.requestObservation();check(meter.process(l.data(),r.data(),l.size())&&meter.pollObservation(observation),"meter subscribe");
 l[3]=.85f;r[7]=.75f;check(meter.process(l.data(),r.data(),l.size()),"interpoll transient");
 l.fill(0);r.fill(0);meter.requestObservation();
 check(meter.process(l.data(),r.data(),l.size())&&meter.pollObservation(observation)&&observation.peakL==.85f&&observation.peakR==.75f,"interpoll peaks preserved");
 for(int j=0;j<160;++j)check(meter.process(l.data(),r.data(),l.size()),"meter expiry");
 meter.requestObservation();check(meter.process(l.data(),r.data(),l.size())&&meter.pollObservation(observation)&&observation.peakL==0&&observation.peakR==0,"expired peak cleared");
 // Bass light follows actual bass, not high-frequency programme level.
 auto pulse=[](double hz){
  Insert x;check(x.prepare(48000.,2,31),"pulse prepare");
  std::array<float,128> l{},r{};Insert::Observation o{};
  for(int block=0;block<50;++block){
   for(std::size_t j=0;j<l.size();++j)l[j]=r[j]=.35f*float(std::sin(6.283185307179586*hz*(block*128+j)/48000.));
   x.requestObservation();check(x.process(l.data(),r.data(),l.size())&&x.pollObservation(o),"pulse real PCM");
  }
  return o.bassPulse;
 };
 check(pulse(75.)>.35f&&pulse(6000.)<.1f,"bass-selective light envelope");
 std::puts("PASS native insert seam: accepted state, malformed restore, warm bypass ACK, request-driven PCM telemetry");
}
