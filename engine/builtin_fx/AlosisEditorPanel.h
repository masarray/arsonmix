// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <complex>
#include <optional>
#include <string_view>

namespace armix::builtin_fx::reverb_ui {
struct AlosisPanel final {
    static constexpr int width=768,height=482;
    // Figma Sculpt EQ (1061:386), with the owner's Windows parity refinements.
    inline static const juce::Rectangle<int> save{512,10,35,29};
    inline static const juce::Rectangle<int> power{660,10,35,29};
    inline static const juce::Rectangle<int> close{708,10,35,29};
    static constexpr int upperDial=78,tailDial=106,lowerDial=72;
    static constexpr int readWidth=76,readHeight=22,tailReadWidth=88,tailReadHeight=24;
    static juce::Rectangle<int> dial(int cx,int cy,int extent) noexcept {
        return {cx-extent/2,cy-extent/2,extent,extent};
    }
    static juce::Rectangle<int> read(int cx,int y,bool tail=false) noexcept {
        const int w=tail?tailReadWidth:readWidth;
        return {cx-w/2,y,w,tail?tailReadHeight:readHeight};
    }
    inline static const juce::Rectangle<int> plot{0,248,768,124};
    inline static const juce::Rectangle<int> inspector{179,409,410,51};
    inline static const juce::Rectangle<int> reset{515,412,68,44};
    static constexpr std::array<float,3> sizeScales{{.8f,1.f,1.2f}};
    static juce::Rectangle<int> sizeKey(int index) noexcept {return {559+30*index,10,28,29};}
    static std::size_t preferredSize(float scale) noexcept {
        if(!std::isfinite(scale))return 1;
        std::size_t best=0;
        for(std::size_t i=1;i<sizeScales.size();++i)
            if(std::abs(scale-sizeScales[i])<std::abs(scale-sizeScales[best]))best=i;
        return best;
    }
    static float graphX(float frequency) noexcept {
        return 57.f+653.f*std::log(std::clamp(frequency,20.f,20000.f)/20.f)/std::log(1000.f);
    }
    static float graphHz(float x) noexcept {return 20.f*std::pow(1000.f,std::clamp((x-57.f)/653.f,0.f,1.f));}
    static float graphY(float db) noexcept {return 301.f-std::clamp(db,-12.f,12.f)*(42.f/12.f);}
    inline static const juce::Rectangle<int> qReadout{450,414,61,40};
    static float wheelQ(float q,float delta,bool fine) noexcept {
        if(!std::isfinite(delta))return q;
        return std::clamp(q*std::exp2(std::clamp(delta,-1.f,1.f)*(fine?.28f:1.2f)),.25f,8.f);
    }
    static float graphDb(float y) noexcept {return std::clamp((301.f-y)*(12.f/42.f),-12.f,12.f);}
    static juce::Colour bandColour(int i) noexcept {
        switch(i) {case 0:return juce::Colour(0xff73bfff);case 1:return juce::Colour(0xff83e5f5);
        case 2:return juce::Colour(0xff7ce7f6);case 3:return juce::Colour(0xffa2b4ff);
        default:return juce::Colour(0xffc8a5ff);}
    }
    static float responseAt(const std::array<arverb::AlosisCoefficients,7>& c,float hz,float rate) noexcept {
        const float w=2.f*juce::MathConstants<float>::pi*std::min(hz,rate*.49f)/rate;
        const auto z=std::polar(1.f,-w), z2=z*z;
        float db=0.f;
        for(const auto& a:c)if(!a.identity()){
            const auto& v=a.v;
            db+=10.f*std::log10(std::max(1.e-14f,std::norm(v[0]+v[1]*z+v[2]*z2))/
                               std::max(1.e-14f,std::norm(1.f+v[3]*z+v[4]*z2)));
        }
        return db;
    }
};

// Small local 5x7 LCD face. Values are runtime text, not baked Figma numerals.
inline void drawAlosisDigits(juce::Graphics& g,const juce::String& text,juce::Rectangle<float> r,juce::Colour ink,
                             float padX=3.f,float padY=1.5f) {
    static constexpr std::string_view alphabet="0123456789-+.%dBmskHz ";
    static constexpr unsigned char pixels[][7]={
        {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
        {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
        {7,8,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
        {14,17,17,15,1,2,28},{0,0,0,31,0,0,0},{0,4,4,31,4,4,0},
        {0,0,0,0,0,6,6},{24,25,2,4,8,19,3},{1,1,15,17,17,19,13},
        {30,17,17,30,17,17,30},{0,0,26,21,21,21,21},{0,0,15,16,14,1,30},
        {16,16,18,20,24,20,18},{17,17,17,31,17,17,17},{0,0,31,2,4,8,31},{0,0,0,0,0,0,0}
    };
    if(text.isEmpty())return;
    const float cell=std::min(1.96f,std::min((r.getWidth()-2.f*padX)/float(text.length()*6-1),(r.getHeight()-2.f*padY)/7.f));
    if(cell<=0.f)return;
    const float y=r.getCentreY()-3.5f*cell;
    float x=r.getCentreX()-.5f*float(text.length()*6-1)*cell;
    juce::Path halo, core;
    for(int i=0;i<text.length();++i){
        const auto k=alphabet.find(static_cast<char>(text[i]));
        if(k==std::string_view::npos){x+=6.f*cell;continue;}
        for(unsigned row=0;row<7;++row)for(unsigned col=0;col<5;++col)
            if(pixels[k][row]&(16u>>col)){
                const auto px=x+float(col)*cell, py=y+float(row)*cell;
                halo.addRectangle(px-.26f,py-.26f,cell*.93f+.52f,cell*.93f+.52f);
                core.addRectangle(px,py,cell*.93f,cell*.93f);
            }
        x+=6.f*cell;
    }
    g.setColour(ink.withMultipliedAlpha(.39f));g.fillPath(halo);
    g.setColour(ink);g.fillPath(core);
}

class AlosisWetDisplay {
    static constexpr auto size=VocalReverbProcessor::scopeSize;
    using Stereo=VocalReverbProcessor::StereoScope;
    Stereo scope_{};
    std::array<std::complex<float>,size> fft_{}, roots_{};
    std::array<float,size> window_{};
    std::array<float,112> envelope_{};
    struct DisplayBin { std::size_t index=1; float mix=0.f; bool beyondNyquist=false; };
    std::array<DisplayBin,112> displayBins_{};
    float displayBinRate_=0.f;
    std::uint64_t generation_=0;
    float rate_=48000.f;
    bool ready_=false;
public:
    AlosisWetDisplay() {envelope_.fill(-96.f);}
    bool service(VocalReverbProcessor& p) {
        if(!p.copyWetScope(scope_,generation_,rate_)){p.requestWetScope();return false;}
        // The logarithmic grid only needs remapping when the wet tap rate changes.
        if(displayBinRate_!=rate_){
            for(std::size_t i=0;i<displayBins_.size();++i){
                const float hz=AlosisPanel::graphHz(57.f+653.f*float(i)/float(displayBins_.size()-1));
                const float bin=hz*float(size)/rate_;
                const auto k=std::size_t(std::clamp(bin,1.f,float(size/2-2)));
                displayBins_[i]={k,std::clamp(bin-float(k),0.f,1.f),bin>size/2};
            }
            displayBinRate_=rate_;
        }
        if(!ready_) {
            for(std::size_t i=0;i<size;++i){
                const auto phase=2.f*juce::MathConstants<float>::pi*float(i)/float(size);
                window_[i]=.5f-.5f*std::cos(phase);roots_[i]=std::polar(1.f,-phase);
            }
            ready_=true;
        }
        for(std::size_t i=0,j=0;i<size;++i){
            fft_[j]=std::complex<float>(scope_[0][i],scope_[1][i])*window_[i];
            auto bit=size/2;
            for(;bit && (j&bit);bit>>=1)j^=bit;
            j^=bit;
        }
        for(std::size_t width=2;width<=size;width*=2)
            for(std::size_t i=0;i<size;i+=width)
                for(std::size_t j=0;j<width/2;++j){
                    const auto a=fft_[i+j],b=fft_[i+j+width/2]*roots_[j*(size/width)];
                    fft_[i+j]=a+b;fft_[i+j+width/2]=a-b;
                }
        bool changed=false;
        for(std::size_t i=0;i<envelope_.size();++i){
            const auto [k,mix,beyondNyquist]=displayBins_[i];
            const auto energy=[this](auto j){return std::norm(fft_[j])+std::norm(fft_[size-j]);};
            const float db=beyondNyquist? -96.f:std::clamp(10.f*std::log10(std::max(1.e-12f,
                ((1.f-mix)*energy(k)+mix*energy(k+1))*4.f/float(size*size))),-96.f,6.f);
            const float old=envelope_[i];
            const auto next=old+(db-old)*(db>old?.48f:.18f);
            envelope_[i]=std::abs(next-db)<.15f?db:next;
            changed|=std::abs(envelope_[i]-old)>.04f;
        }
        p.requestWetScope();
        return changed;
    }
    void draw(juce::Graphics& g) const {
        juce::Path fill;
        fill.startNewSubPath(18.f,347.f);
        for(std::size_t i=0;i<envelope_.size();++i){
            const float t=float(i)/float(envelope_.size()-1);
            const float fade=std::clamp(std::min(t,1.f-t)*12.f,0.f,1.f);
            const float h=78.f*std::clamp((envelope_[i]+92.f)/80.f,0.f,1.f)*fade;
            fill.lineTo(18.f+732.f*t,347.f-h);
        }
        fill.lineTo(750.f,347.f);fill.closeSubPath();
        juce::ColourGradient grad(juce::Colour(0xff397ad9).withAlpha(.70f),24.f,347.f,
                                  juce::Colour(0xffb62ba4).withAlpha(.58f),735.f,300.f,false);
        grad.addColour(.54,juce::Colour(0xff7362dc).withAlpha(.63f));g.setGradientFill(grad);g.fillPath(fill);
    }
};
}
