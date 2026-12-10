// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/lms/AfsSpectrumPresentation.h"
#include <cmath>
#include <iostream>
#include <limits>
using namespace armix::lms::ui::afs;
int main(){
    SpectrumPresentation a,b; a.select(SpectrumSource::pre,7); b.select(SpectrumSource::pre,7);
    SpectrumPresentation::Frame f; f.generation=7;f.sequence=1;f.receivedSeconds=0.;f.dbfs.fill(-12.f);
    if(!a.accept(f)||!b.accept(f)||a.accept(f))return 1;
    a.advance(0.);b.advance(0.);
    for(int i=1;i<=6;++i)a.advance(i*.05);
    for(int i=1;i<=18;++i)b.advance(i/60.);
    if(std::abs(a.values()[0]-b.values()[0])>1e-4||std::abs(a.values()[0]-(-12.-78.*std::exp(-.3/.06)))>1e-4)return 2;
    auto bad=f;bad.sequence=2;bad.dbfs[25]=std::numeric_limits<float>::quiet_NaN();if(a.accept(bad))return 3;
    bad=f;bad.sequence=2;bad.generation=8;if(a.accept(bad))return 4;
    if(!a.fresh(.5)||a.fresh(.51))return 5;
    const auto old=a.values()[0];a.advance(.6);if(!(a.values()[0]<old))return 6;
    a.select(SpectrumSource::post,7);if(a.accept(f)||a.values()[0]!=-90.f)return 7;
    f.source=SpectrumSource::post;f.sequence=1;f.receivedSeconds=.7;if(!a.accept(f))return 8;
    a.select(SpectrumSource::off,7);if(a.accept(f)||a.fresh(.7)||a.advance(.8))return 9;
    SpectrumPresentation::Values curve{};curve.fill(-40.f);curve[2]=-20.f;curve[3]=-30.f;
    if(SpectrumPresentation::tangent(curve,2)!=0.f||SpectrumPresentation::tangent(curve,3)>=0.f||SpectrumPresentation::tangent(curve,1)!=0.f)return 10;
    std::cout<<"Spectrum smoothing cadence, generation, stale-data, invalid-frame and PRE/POST/OFF PASS\n";
}
