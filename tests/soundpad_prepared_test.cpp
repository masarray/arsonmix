#include "../engine/soundpad/PreparedSoundPad.h"
#include <array>
#include <cassert>
#include <cmath>
#include <limits>
using armix::soundpad::PreparedSoundPad;
using armix::soundpad::ClipView;
int main() {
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
    assert(!m.render(l.data(),l.data(),4));
}
