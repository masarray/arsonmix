// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>

namespace armix::dsp {
// Worker/offline only. One admitted stream owns one analyzer. No RT atomics,
// PCM queue, thread or device ownership here. Candidate standard rates, mono/stereo.
// BS.1770-5 Annex 1 and Annex 2; EBU Tech 3342 (2023), 10 Hz LRA sampling.
class NativeProgramLoudness final {
public:
    static constexpr double unavailable=-std::numeric_limits<double>::infinity();
    struct Reading {
        bool supported=false, momentaryValid=false, shortTermValid=false;
        bool integratedValid=false, lraValid=false, truePeakValid=false, windowPeakValid=false;
        double momentary=unavailable, shortTerm=unavailable, integrated=unavailable;
        double lra=0, truePeak=unavailable, windowPeak=unavailable;
        std::uint64_t generation=0, segment=0, gaps=0, frames=0;
    };
    bool prepare(double rate,unsigned channels,std::uint64_t generation) noexcept {
        rateSupported_=(rate==44100||rate==48000||rate==88200||rate==96000||rate==176400||rate==192000) && (channels==1||channels==2);
        if(rateSupported_){
            sliceLength_=static_cast<unsigned>(rate/50);
            for(auto& f:shelf_)f=transform(referenceShelf_,rate);
            for(auto& f:highpass_)f=transform(referenceHighpass_,rate);
            taps_=rate==44100?64:12;
            phaseStride_=rate>=96000?2:1;
            if(rate==44100)prepare44100();
        }
        channels_=rateSupported_?channels:0; generation_=generation; gaps_=0; segment_=0;
        reset(); return rateSupported_;
    }
    // Explicit reset starts a new measurement segment, never touches DSP.
    void reset() noexcept {++segment_;clear();}
    // Position is source-frame index, not worker wall time. A lost block
    // restarts the segment; energy windows never bridge a discontinuity.
    bool process(const float* left,const float* right,unsigned frames,std::uint64_t firstFrame) noexcept {
        if (!rateSupported_ || finished_) return false;
        if (!frames) return true;
        if (!left || (channels_==2&&!right) || firstFrame>std::numeric_limits<std::uint64_t>::max()-frames) {
            ++gaps_;reset();return false;
        }
        if (havePosition_&&firstFrame!=nextFrame_) {++gaps_;reset();}
        havePosition_=true;nextFrame_=firstFrame+frames;
        for(unsigned i=0;i<frames;++i){
            const double l=left[i],r=channels_==2?right[i]:0.0;
            if(!std::isfinite(l)||!std::isfinite(r)){++gaps_;reset();return false;}
            double energy=0;
            for(unsigned c=0;c<channels_;++c){
                const double x=c?r:l;
                const double y=highpass_[c].step(shelf_[c].step(x));energy+=y*y;
            }
            stepPeak(l,r);
            sliceEnergy_+=energy;++frames_;
            // 20 ms M/S update cadence captures shifted 400 ms bursts.
            // Integrated/LRA retain the canonical 100 ms grid.
            if(++sliceFrames_==sliceLength_){
                slices_[sliceSlot_]=sliceEnergy_;sliceSlot_=(sliceSlot_+1)%slices_.size();
                if(completeSlices_<slices_.size())++completeSlices_;
                sliceEnergy_=0;sliceFrames_=0;
                if(completeSlices_>=20)momentary_=windowEnergy(20);
                if(completeSlices_>=150)shortTerm_=windowEnergy(150);
                if(++hopSlices_==5){
                    hopSlices_=0;lastWindowPeak_=currentWindowPeak_;currentWindowPeak_=0;
                    if(completeSlices_>=20)integratedHist_.add(momentary_);
                    if(completeSlices_>=150)rangeHist_.add(shortTerm_,true);
                }
            }
        }
        return true;
    }
    // Offline/end-of-segment only: flush FIR zero tail, NOT loudness energy.
    // Cannot append PCM after finalize without a reset/prepare.
    void finish() noexcept {
        if(!rateSupported_||finished_)return;
        if(frames_)for(unsigned i=0;i<taps_;++i)stepPeak(0,0);
        finished_=true;
    }
    Reading read() const noexcept {
        Reading r;r.supported=rateSupported_;r.generation=generation_;r.segment=segment_;r.gaps=gaps_;r.frames=frames_;
        if(!rateSupported_)return r;
        r.momentaryValid=completeSlices_>=20;r.shortTermValid=completeSlices_>=150;
        if(r.momentaryValid)r.momentary=lufs(momentary_);
        if(r.shortTermValid)r.shortTerm=lufs(shortTerm_);
        const auto i=integratedHist_.gated(10);
        if(i.count){r.integratedValid=true;r.integrated=lufs(i.energy/static_cast<double>(i.count));}
        const auto s=rangeHist_.gated(20,true);
        if(s.count>=2){r.lraValid=true;r.lra=rangeHist_.percentile(s,0.95)-rangeHist_.percentile(s,0.10);}
        r.truePeakValid=frames_>=taps_||(finished_&&frames_>0);
        r.windowPeakValid=completeSlices_>=5;
        if(r.truePeakValid)r.truePeak=db(heldPeak_);
        if(r.windowPeakValid)r.windowPeak=db(lastWindowPeak_);
        return r;
    }
private:
    static double lufs(double energy) noexcept {return energy>0?-0.691+10*std::log10(energy):unavailable;}
    static double db(double peak) noexcept {return peak>0?20*std::log10(peak):unavailable;}
    struct Biquad {
        double b0,b1,b2,a1,a2,z1=0,z2=0;
        double step(double x) noexcept {const double y=b0*x+z1;z1=b1*x-a1*y+z2;z2=b2*x-a2*y;return y;}
        void reset() noexcept {z1=z2=0;}
    };
    struct Histogram {
        // Exact energy sums per 0.1 LU bin. Gate crossing is approximated by
        // the bin's actual mean; distribution percentile quantization 0.1 LU.
        // Out-of-domain windows invalidate gated results, never silently clamp.
        static constexpr unsigned bins=1101; // [-70,+40.1) LUFS
        struct Bin {double energy=0;std::uint64_t count=0;};
        struct Gate {double energy=0;std::uint64_t count=0;unsigned first=bins;};
        std::array<Bin,bins> values{};double totalEnergy=0;std::uint64_t totalCount=0;bool overflow=false;
        void add(double e,bool inclusive=false) noexcept {
            const double level=lufs(e);if(level< -70||(!inclusive&&level== -70))return;
            const double index=(level+70)*10;
            if(!std::isfinite(index)||index>=bins||totalCount==std::numeric_limits<std::uint64_t>::max()){overflow=true;return;}
            auto& b=values[static_cast<unsigned>(index)];b.energy+=e;++b.count;totalEnergy+=e;++totalCount;
        }
        Gate gated(double relative,bool inclusive=false) const noexcept {
            Gate g;if(!totalCount||overflow)return g;
            const double threshold=lufs(totalEnergy/static_cast<double>(totalCount))-relative;
            for(unsigned j=0;j<bins;++j){const auto& b=values[j];if(!b.count)continue;
                const double level=lufs(b.energy/static_cast<double>(b.count));
                if(level<threshold||(!inclusive&&level==threshold))continue;
                if(g.first==bins)g.first=j;
                g.energy+=b.energy;g.count+=b.count;}
            return g;
        }
        double percentile(const Gate& g,double q) const noexcept {
            // Nearest-rank percentile of the gated fixed-bin distribution.
            const auto rank=static_cast<std::uint64_t>(std::ceil(q*static_cast<double>(g.count)));
            std::uint64_t count=0;
            for(unsigned j=g.first;j<bins;++j){const auto& b=values[j];count+=b.count;if(count>=rank&&b.count)return lufs(b.energy/static_cast<double>(b.count));}
            return unavailable;
        }
    };
    // ITU-R BS.1770-5 Annex 1, tables 1 and 2 (48 kHz).
    static constexpr Biquad referenceShelf_{1.53512485958697,-2.69169618940638,1.19839281085285,-1.69065929318241,0.73248077421585,0,0};
    static constexpr Biquad referenceHighpass_{1,-2,1,-1.99004745483398,0.99007225036621,0,0};
    std::array<Biquad,2> shelf_{referenceShelf_,referenceShelf_};
    std::array<Biquad,2> highpass_{referenceHighpass_,referenceHighpass_};
    // Invert the reference bilinear transform and apply it at the new rate.
    // At 48 kHz return the exact table rather than re-rounding coefficients.
    static Biquad transform(Biquad f,double rate) noexcept {
        if(rate==48000)return f;
        const double k=rate/48000, a=1-k,b=1+k;
        const auto polynomial=[a,b](double p0,double p1,double p2){
            return std::array<double,3>{p0*b*b+p1*a*b+p2*a*a,2*p0*a*b+p1*(a*a+b*b)+2*p2*a*b,p0*a*a+p1*a*b+p2*b*b};
        };
        const auto n=polynomial(f.b0,f.b1,f.b2),d=polynomial(1,f.a1,f.a2);
        return {n[0]/d[0],n[1]/d[0],n[2]/d[0],d[1]/d[0],d[2]/d[0],0,0};
    }
    // ITU-R BS.1770-5 Annex 2 reference 4-phase FIR. Exact table values
    // represented as integer multiples of 1/8192; no audio-path oversampling.
    static constexpr std::array<std::array<int,12>,4> fir_{{
        {{14,90,-161,272,-487,1125,7964,-838,390,-218,122,-68}},
        {{-239,240,-424,730,-1364,3810,6388,-1641,832,-477,271,-155}},
        {{-155,271,-477,832,-1641,6388,3810,-1364,730,-424,240,-239}},
        {{-68,122,-218,390,-838,7964,1125,-487,272,-161,90,14}}
    }};
    // 44.1 kHz needs more than 4x to reach 192 kHz. Use a normalized
    // 8-phase Blackman-windowed sinc, prepared only on the worker.
    void prepare44100() noexcept {
        constexpr double pi=std::numbers::pi;
        for(unsigned p=0;p<8;++p){double sum=0;
            for(unsigned k=0;k<64;++k){const double t=k-31.0-p/8.0;
                const double sinc=std::abs(t)<1e-12?1:std::sin(pi*t)/(pi*t);
                const double w=0.42-0.5*std::cos(2*pi*k/63)+0.08*std::cos(4*pi*k/63);
                sinc44100_[p][k]=sinc*w;sum+=sinc44100_[p][k];}
            for(auto& c:sinc44100_[p])c/=sum;
        }
    }
    void stepPeak(double l,double r) noexcept {
        history_[0][write_]=l;history_[1][write_]=r;
        double peak=std::max(std::abs(l),std::abs(r));
        for(unsigned c=0;c<channels_;++c){
            if(taps_==64){for(const auto& phase:sinc44100_){double v=0;
                for(unsigned k=0;k<64;++k)v+=phase[k]*history_[c][(write_-k)&63];
                peak=std::max(peak,std::abs(v));}}
            else{for(unsigned p=0;p<4;p+=phaseStride_){double v=0;
                for(unsigned k=0;k<12;++k)v+=fir_[p][k]*history_[c][(write_-k)&63];
                peak=std::max(peak,std::abs(v/8192.0));}}
        }
        write_=(write_+1)&63;heldPeak_=std::max(heldPeak_,peak);currentWindowPeak_=std::max(currentWindowPeak_,peak);
    }
    double windowEnergy(unsigned n) const noexcept {
        double sum=0;for(unsigned i=0;i<n;++i)sum+=slices_[(sliceSlot_+slices_.size()-1-i)%slices_.size()];
        return sum/(static_cast<double>(sliceLength_)*n);
    }
    void clear() noexcept {
        for(auto& f:shelf_)f.reset();
        for(auto& f:highpass_)f.reset();
        for(auto& h:history_)h.fill(0);
        slices_.fill(0);integratedHist_=Histogram{};rangeHist_=Histogram{};
        sliceSlot_=completeSlices_=sliceFrames_=hopSlices_=write_=0;
        frames_=nextFrame_=0;havePosition_=finished_=false;
        sliceEnergy_=momentary_=shortTerm_=heldPeak_=currentWindowPeak_=lastWindowPeak_=0;
    }
    Histogram integratedHist_{},rangeHist_{};
    std::array<std::array<double,64>,2> history_{};
    std::array<std::array<double,64>,8> sinc44100_{};
    std::array<double,150> slices_{};
    double sliceEnergy_=0,momentary_=0,shortTerm_=0,heldPeak_=0,currentWindowPeak_=0,lastWindowPeak_=0;
    unsigned sliceSlot_=0,completeSlices_=0,sliceFrames_=0,hopSlices_=0,write_=0,channels_=0;
    unsigned sliceLength_=960,taps_=12,phaseStride_=1;
    std::uint64_t generation_=0,segment_=0,gaps_=0,frames_=0,nextFrame_=0;
    bool rateSupported_=false,havePosition_=false,finished_=false;
};
} // namespace armix::dsp
