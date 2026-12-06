// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "OpticCore.h"
#include <atomic>
#include <cstring>
namespace arsonmix::optic {
// The private FIELD default is the requested creative voicing. Keep the
// historical factory DSP settings reproducible; tone is an explicit control.
inline Settings fieldPreset(std::size_t i)noexcept{
 auto s=presets[i<presets.size()?i:0].sound;
 s.voicing=(s.character==Character::banana||s.character==Character::demon)?1.f:0.f;
 return s;
}
using StateWords=std::array<std::uint32_t,10>;
inline std::uint32_t bits(float f)noexcept{std::uint32_t v;std::memcpy(&v,&f,4);return v;}
inline float value(std::uint32_t v)noexcept{float f;std::memcpy(&f,&v,4);return f;}
inline StateWords encodeWords(const Settings& s)noexcept{
 return {unsigned(s.character),unsigned(s.effect),unsigned(s.space),unsigned(s.characterOn)|(unsigned(s.effectOn)<<1)|(unsigned(s.spaceOn)<<2),bits(s.characterAmount),bits(s.effectAmount),bits(s.spaceAmount),bits(s.mix),bits(s.outputDb),bits(s.voicing)};
}
inline bool decodeWords(const StateWords& w,Settings& out)noexcept{
 if(w[0]>=unsigned(Character::count)||w[1]>=unsigned(Effect::count)||w[2]>=unsigned(Space::count)||w[3]>7)return false;
 Settings s;s.character=Character(w[0]);s.effect=Effect(w[1]);s.space=Space(w[2]);s.characterOn=bool(w[3]&1);s.effectOn=bool(w[3]&2);s.spaceOn=bool(w[3]&4);
 s.characterAmount=value(w[4]);s.effectAmount=value(w[5]);s.spaceAmount=value(w[6]);s.mix=value(w[7]);s.outputDb=value(w[8]);s.voicing=value(w[9]);
 if(!valid(s))return false;
 out=s;return true;
}
// All publication fields are atomic. A single bounded read either accepts an
// entire CONTROL transaction or retains the previously applied AUDIO snapshot.
// The message/control owner is the only writer; no callback touches manual_.
class NativePort final {
 static_assert(sizeof(float)==4&&std::atomic<std::uint32_t>::is_always_lock_free&&std::atomic<std::uint64_t>::is_always_lock_free);
 Settings manual_=fieldPreset(0);
 std::array<std::atomic<std::uint32_t>,10> words_{};
 std::atomic<std::uint64_t> revision_{0};
 void publish()noexcept{
  revision_.fetch_add(1);const auto w=encodeWords(manual_);
  for(std::size_t i=0;i<w.size();++i)words_[i].store(w[i]);
  revision_.fetch_add(1);
 }
public:
 using State=std::array<std::uint8_t,44>;
 NativePort()noexcept{publish();}
 Settings requested()const noexcept{return manual_;}
 std::uint64_t revision()const noexcept{return revision_.load();}
 bool submit(const Settings& s)noexcept{
  if(!valid(s))return false;
  if(encodeWords(s)!=encodeWords(manual_)){manual_=s;publish();}return true;
 }
 bool recall(std::size_t i)noexcept{return i<presets.size()&&submit(fieldPreset(i));}
 bool take(Settings& s,std::uint64_t& seen)const noexcept{
  const auto before=revision_.load();if(before==seen||(before&1u))return false;
  StateWords w{};for(std::size_t i=0;i<w.size();++i)w[i]=words_[i].load();
  if(revision_.load()!=before||!decodeWords(w,s))return false;
  seen=before;return true;
 }
 State encode()const noexcept{
  State out{'O','P','T',1};const auto w=encodeWords(manual_);
  for(std::size_t i=0;i<w.size();++i)for(unsigned b=0;b<4;++b)out[4+4*i+b]=std::uint8_t(w[i]>>(8*b));
  return out;
 }
 bool decode(const void* data,std::size_t n)noexcept{
  if(!data||n!=State{}.size())return false;
  const auto* p=static_cast<const std::uint8_t*>(data);
  if(p[0]!='O'||p[1]!='P'||p[2]!='T'||p[3]!=1)return false;
  StateWords w{};for(std::size_t i=0;i<w.size();++i)for(unsigned b=0;b<4;++b)w[i]|=std::uint32_t(p[4+4*i+b])<<(8*b);
  Settings s;return decodeWords(w,s)&&submit(s);
 }
};
class NativeCore final {
 Core core_;
 std::uint64_t seen_=0;
 std::atomic<std::uint64_t> applied_{0};
 bool ready_=false;
 int maxFrames_=0;
public:
 NativePort port;
 bool prepare(double rate,int frames)noexcept{
  ready_=false;seen_=0;applied_.store(0);maxFrames_=0;
  if(frames<16||frames>8192||!core_.prepare(rate))return false;
  maxFrames_=frames;ready_=true;consume();return quiescent();
 }
 void release()noexcept{ready_=false;maxFrames_=0;}
 bool ready()const noexcept{return ready_;}
 int latency()const noexcept{return ready_?core_.latencySamples():0;}
 bool quiescent()const noexcept{return ready_&&applied_.load()==port.revision();}
 void consume()noexcept{
  if(!ready_)return;
  Settings next;auto revision=seen_;
  if(port.take(next,revision)&&core_.setSettings(next)){seen_=revision;applied_.store(revision);}
 }
 bool render(float* l,float* r,int n)noexcept{
  if(!ready_||!l||n<1||n>maxFrames_||r==l)return false;
  // Normal active audio owns the latest complete control snapshot.
  // FxInstance's explicit consume hook is only guaranteed in settled bypass.
  // No wait, acknowledgement gate or message-thread DSP mutation: one
  // bounded mailbox read at the real render boundary, including silence.
  consume();
  if(r)core_.process(l,r,n);
  else{
   std::array<float,64> other{};
   for(int at=0;at<n;){const int count=std::min(64,n-at);std::copy_n(l+at,count,other.begin());core_.process(l+at,other.data(),count);
    for(int i=0;i<count;++i)l[at+i]=.5f*(l[at+i]+other[i]);
    at+=count;}
  }
  return !core_.faulted();
 }
};
}
