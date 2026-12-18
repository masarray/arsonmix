#include "../engine/soundpad/PreparedSoundPad.h"
#include <array>
#include <cassert>
#include <cmath>
#include <limits>
using armix::soundpad::PreparedSoundPad;
using armix::soundpad::ClipView;
int main() {
    {
        using Style=armix::soundpad::PlaybackStyle;
        PreparedSoundPad modes(4);
        std::array<float,128> curve{};
        for(std::size_t i=0;i<curve.size();++i)curve[i]=(i+1)*.001f;
        ClipView clip{curve.data(),curve.data(),curve.size()};
        std::array<float,8> l{},r{};
        const auto render=[&]{assert(modes.render(l.data(),r.data(),l.size()));};
        const auto near=[](float x,float y){return std::abs(x-y)<.000001f;};
        const auto hit=[&](Style style,bool loop=false){assert(modes.trigger(0,clip,1.f,loop,style));};
        // Latch: extra press fades to stop rather than replay.
        hit(Style::latch);render();assert(near(l[7],curve[7]));
        hit(Style::latch);render();assert(!modes.activeMask()&&l[7]==0.f);
        // Pause: silence holds cursor, and the resume ends at the next
        // original sample index, not the beginning of the clip.
        hit(Style::pause);render();hit(Style::pause);render();
        assert(!modes.activeMask()&&l.back()==0.f);
        render();assert(l.front()==0.f);
        hit(Style::pause);render();assert(near(l[7],curve[15]));
        modes.reset();
        hit(Style::replay);render();hit(Style::replay);render();
        assert(near(l[7],curve[7]));
        modes.reset();
        hit(Style::play);render();hit(Style::play);render();
        assert(near(l[7],curve[15]));
        modes.reset();
        hit(Style::play,true);render();hit(Style::play,true);render();
        assert(!modes.activeMask()&&l[7]==0.f);
        hit(Style::pause);render();hit(Style::pause);render();assert(modes.stop(0));render();
        hit(Style::pause);render();assert(near(l[7],curve[7]));
        hit(Style::pause);render();assert(!modes.activeMask());
        hit(Style::latch);render();assert(near(l[7],curve[7])); // changing mode never eats the first press
    }
    PreparedSoundPad m(4);
    std::array<float,12> a,b,l,r;
    a.fill(.25f);b.fill(-.5f);
    ClipView clip{a.data(),b.data(),a.size()};
    assert(m.render(l.data(),r.data(),l.size()) && !m.activeMask());
    assert(l[0]==0.f && r[11]==0.f);
    assert(m.trigger(0,clip) && m.trigger(7,clip,.5f));
    assert(m.activeMask()==129);
    assert(m.render(l.data(),r.data(),4));
    assert(l[0]==0.f && l[3]==.375f && r[3]==-.75f);
    assert(!m.trigger(0,{},1.f) && !m.trigger(PreparedSoundPad::pads,clip));
    assert(!m.trigger(0,clip,std::numeric_limits<float>::quiet_NaN()));
    assert(m.trigger(0,clip));
    assert(m.render(l.data(),r.data(),4));
    assert(l[0]==.375f && r[0]==-.75f); // restart preserves last value
    assert(m.render(l.data(),r.data(),4));
    assert(m.activeMask()==1); // second pad completed independently
    assert(m.stop(0) && m.activeMask()==1);
    assert(m.render(l.data(),r.data(),4) && !m.activeMask());
    assert(l[0]==.25f && l[3]==0.f && r[3]==0.f);
    for(std::size_t i=0;i<PreparedSoundPad::pads;++i)assert(m.trigger(i,clip));
    assert(m.activeMask()==0xfffffu);
    assert(m.render(l.data(),r.data(),12) && !m.activeMask());
    assert(l[4]==5.f && r[4]==-10.f && l[11]==0.f); // all 20 voices; no hidden clipping
    assert(m.trigger(3,clip));m.stopAll();m.reset();assert(!m.activeMask());
    assert(!m.trigger(1,{a.data(),b.data(),1}));
    assert(m.trigger(1,{a.data(),b.data(),3}));
    assert(m.render(l.data(),r.data(),3) && !m.activeMask());
    assert(l[0]==0.f && l[1]>0.f && l[2]==0.f);
    assert(m.trigger(1,clip));
    for(int i=0;i<10000;++i) {
        assert(m.render(l.data(),r.data(),1));
        const float previous=l[0];
        assert(m.trigger(1,clip));
        assert(m.render(l.data(),r.data(),1));
        assert(l[0]==previous);
        assert(m.render(l.data(),r.data(),1));
    }
    m.reset();
    assert(m.trigger(2,clip,1.f,true));
    assert(m.render(l.data(),r.data(),11));
    m.setGain(2,2.f);
    for(int i=0;i<7;++i)assert(m.render(l.data(),r.data(),11));
    assert(m.activeMask()==(1u<<2)&&l[10]==.5f&&r[10]==-1.f);
    m.setGain(2,44.f);
    assert(m.render(l.data(),r.data(),11)&&l[10]==.5f);
    m.reset();
    m.reset();
    // Loop period is exact across arbitrary block boundaries, with no
    // one-shot end fade or extra voice; click again stops, third click starts.
    assert(m.trigger(0,clip,1.f,true));
    for(int block=0;block<13;++block){
        assert(m.render(l.data(),r.data(),7));
        assert(m.activeMask()==1);
        for(int i=0;i<7;++i)if(block||i>=3)assert(l[i]==.25f&&r[i]==-.5f);
    }
    assert(m.trigger(0,clip,1.f,true));
    assert(m.render(l.data(),r.data(),7)&&!m.activeMask()&&l[0]==.25f&&l[3]==0.f);
    // Unequal endpoints: exactly twelve frames per iteration, smooth wrap.
    for(std::size_t i=0;i<a.size();++i){a[i]=float(i)/12.f;b[i]=-a[i];}
    assert(m.trigger(0,clip,1.f,true));
    assert(m.render(l.data(),r.data(),12));
    const auto end=l[11];
    assert(m.render(l.data(),r.data(),12)&&l[0]==end&&l[3]==a[3]&&l[11]==end);
    m.stopAll();assert(m.render(l.data(),r.data(),12)&&!m.activeMask());
    m.reset();
    assert(!m.render(l.data(),l.data(),4));
}
