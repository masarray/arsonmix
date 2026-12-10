// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "EditorProject.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <ostream>
#include <limits>

namespace armix::editor {
// Non-RT writer for a NEW seekable binary stream positioned at zero.
// Caller owns the exclusive .partial file, checks close and promotes it
// only after finalize succeeds. Never use this to overwrite source media.
class Wav24Writer final {
public:
    static constexpr std::uint64_t maxFrames=(std::uint64_t{0xffffffffu}-36)/6;
    enum class Result{ok,rotate,invalid,ioError};
    explicit Wav24Writer(std::ostream& out,unsigned rate):out_(out),rate_(rate){
        if(!rate||rate>std::numeric_limits<std::uint32_t>::max()/6||out_.tellp()!=std::streampos(0))return;
        good_=header(0);
    }
    Wav24Writer(const Wav24Writer&)=delete;
    Wav24Writer& operator=(const Wav24Writer&)=delete;
    bool good()const noexcept{return good_&&!sealed_;}
    std::uint64_t frames()const noexcept{return frames_;}
    std::uint64_t clippedSamples()const noexcept{return clipped_;}
    std::uint64_t nonFiniteSamples()const noexcept{return nonFinite_;}
    Result append(const float* l,const float* r,unsigned count){
        if(!good())return Result::ioError;
        if(!l||!r||!count)return Result::invalid;
        if(count>maxFrames-frames_)return Result::rotate;
        std::array<char,1024*6> bytes{};
        unsigned pos=0;
        while(pos<count){
            const unsigned n=std::min<unsigned>(1024,count-pos);
            for(unsigned i=0;i<n;++i){
                pack(bytes.data()+6*i,l[pos+i]);
                pack(bytes.data()+6*i+3,r[pos+i]);
            }
            out_.write(bytes.data(),static_cast<std::streamsize>(n*6));
            if(!out_){good_=false;return Result::ioError;}
            frames_+=n;pos+=n;
        }
        return Result::ok;
    }
    // Update recoverable prefix in the header; the stream stays appendable.
    bool checkpoint(){
        if(!good())return false;
        const auto end=std::streamoff(44+6*frames_);
        out_.seekp(0);
        if(!out_||!header(static_cast<std::uint32_t>(frames_*6))){good_=false;return false;}
        out_.seekp(end);out_.flush();good_=bool(out_);return good_;
    }
    bool finalize(){
        if(sealed_)return good_;
        if(!checkpoint())return false;
        sealed_=true;return true;
    }
private:
    static void put16(char* p,std::uint16_t v)noexcept{
        p[0]=static_cast<char>(v&255);p[1]=static_cast<char>((v>>8)&255);
    }
    static void put32(char* p,std::uint32_t v)noexcept{
        for(unsigned i=0;i<4;++i)p[i]=static_cast<char>((v>>(8*i))&255);
    }
    bool header(std::uint32_t bytes){
        std::array<char,44> h{};
        std::copy_n("RIFF",4,h.data());put32(h.data()+4,36+bytes);
        std::copy_n("WAVEfmt ",8,h.data()+8);put32(h.data()+16,16);
        put16(h.data()+20,1);put16(h.data()+22,2);put32(h.data()+24,rate_);
        put32(h.data()+28,rate_*6);put16(h.data()+32,6);put16(h.data()+34,24);
        std::copy_n("data",4,h.data()+36);put32(h.data()+40,bytes);
        out_.write(h.data(),static_cast<std::streamsize>(h.size()));return bool(out_);
    }
    void pack(char* p,float sample)noexcept{
        if(!std::isfinite(sample)){sample=0;++nonFinite_;}
        if(sample>1.f||sample< -1.f)++clipped_;
        const double v=std::clamp(double(sample),-1.0,1.0)*8388608.0;
        const auto i=std::clamp<std::int64_t>(std::llround(v),-8388608,8388607);
        const auto u=static_cast<std::uint32_t>(i);
        for(unsigned k=0;k<3;++k)p[k]=static_cast<char>((u>>(8*k))&255);
    }
    std::ostream& out_;unsigned rate_{};
    std::uint64_t frames_{},clipped_{},nonFinite_{};
    bool good_{false},sealed_{false};
};

// Same frozen project render used by audition, export and exact peak scan.
// Worker owns the stream and may cancel only this export; never touch live
// capture, device state, the project or source files.
template<class Reader,class Cancel>
bool exportSelection(const Snapshot& s,Range selection,Wav24Writer& writer,Reader&& reader,Cancel&& cancel){
    if(!selection.valid()||selection.end>s.length()||
       std::uint64_t(selection.length())>Wav24Writer::maxFrames-writer.frames())return false;
    std::array<float,4096> l{},r{};
    for(Frame at=selection.begin;at<selection.end;){
        if(cancel())return false;
        const int n=static_cast<int>(std::min<Frame>(selection.end-at,l.size()));
        if(!render(s,at,n,l.data(),r.data(),reader)||
           writer.append(l.data(),r.data(),static_cast<unsigned>(n))!=Wav24Writer::Result::ok)return false;
        at+=n;
    }
    return !cancel()&&writer.finalize();
}
} // namespace armix::editor
