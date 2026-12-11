// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/lms/AfsRuntime.h"
#include <iostream>
using namespace armix::lms::afs;
int main(){
    Runtime r(48000.);r.setSource(Runtime::Source::pre);
    std::array<float,512> l{},q{};std::size_t t=0;
    for(int b=0;b<30;++b){for(std::size_t i=0;i<l.size();++i,++t){l[i]=float(.2*std::sin(2.*std::numbers::pi*1000.*t/48000.));q[i]=-l[i];}const auto a=l,c=q;r.process(l.data(),q.data(),l.size(),true);if(l!=a||q!=c)return 1;std::this_thread::sleep_for(std::chrono::milliseconds(10));}
    auto s=r.read();if(!s.sequence||s.source!=Runtime::Source::pre||*std::max_element(s.spectrum.begin(),s.spectrum.end())< -16.f)return 2;
    r.setMode(Runtime::Mode::live);t=0;
    for(int b=0;b<70;++b){for(std::size_t i=0;i<l.size();++i,++t){double amp=std::min(.35,.004*std::exp(double(t)/48000.*20.));l[i]=float(amp*std::sin(2.*std::numbers::pi*1371.3*t/48000.));q[i]=0;}r.process(l.data(),q.data(),l.size(),true);std::this_thread::sleep_for(std::chrono::milliseconds(10));}
    s=r.read();if(!s.captured[12].enabled||std::abs(s.captured[12].spec.hz-1371.3)>3.||s.settledRevision!=s.revision)return 3;
    r.setMode(Runtime::Mode::bypass);for(int b=0;b<2;++b){l.fill(.2f);q.fill(-.2f);r.process(l.data(),q.data(),l.size(),true);}if(l.back()!=.2f||q.back()!=-.2f)return 4;
    // Bypass must not prevent an explicit bank edit or its ACK.
    if(r.edit(Edit::freeze,12,s.generations[12]+1)||!r.edit(Edit::freeze,12,s.generations[12]))return 5;
    r.setSource(Runtime::Source::off);
    for(int b=0;b<30;++b){l.fill(.2f);q.fill(-.2f);r.process(l.data(),q.data(),l.size(),true);std::this_thread::sleep_for(std::chrono::milliseconds(10));}
    s=r.read();if(!s.captured[0].enabled||s.captured[12].enabled||s.historyCount<3||s.revision!=s.settledRevision)return 6;
    SavedSettings saved;saved.fixed=fixedSpecs(s.captured);saved.options={1,0,1,4};
    if(!saved.valid(48000.)||!saved.fixed[0].hz)return 7;
    Runtime restored(48000.,saved);
    l.fill(.2f);q.fill(-.2f);restored.process(l.data(),q.data(),l.size(),true);
    const auto recovered=restored.read();if(l.back()!=.2f||q.back()!=-.2f||!recovered.captured[0].enabled||recovered.captured[12].enabled||recovered.options!=saved.options)return 8;
    QuietRecovery recovery;
    if(recovery.observe(0,-90.f,48000*30,48000.,30)||recovery.observe(12,-90.f,48000*29,48000.,30)||recovery.observe(12,-40.f,48000*30,48000.,30)||recovery.observe(12,-90.f,48000,48000.,30))return 9;
    if(!recovery.observe(12,-90.f,48000*29,48000.,30))return 10;
    auto bank=prepareFixed(saved,48000.);bank[12]=*prepare({3000.,6.,24.},48000.);
    if(!editBank(bank,Edit::clearLive,-1)||!bank[0].enabled||bank[12].enabled)return 11;
    r.process(nullptr,nullptr,0,false);r.setSource(Runtime::Source::off);
    Runtime::PeqTap tap(48000.);
    tap.request(2);const auto key=tap.intent();std::array<float,Analysis::size> tone{};
    for(std::size_t i=0;i<tone.size();++i)tone[i]=.25f*float(std::sin(2.*std::numbers::pi*1000.*double(i)/48000.));
    tap.capture(key,tone.data(),nullptr,int(tone.size()));std::unique_ptr<Analysis> analyzer;
    if(!tap.consume(analyzer,48000.))return 12;
    const auto measured=tap.read();if(!measured)return 13;
    const auto peak=std::max_element(measured->values.begin(),measured->values.end());if(*peak<-14.f||*peak>-10.f)return 14;
    tap.gap();if(tap.read())return 15;tap.request(0);if(tap.read())return 16;
    std::cout<<"PASS bounded worker capture, PCM bypass, real PRE spectrum, bypass retention, stale-slot rejection, fixed promotion/restore, quiet recovery; synthetic bench only\n";
}
