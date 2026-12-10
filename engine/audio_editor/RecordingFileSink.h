// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "CaptureIngress.h"
#include "Wav24Writer.h"
#include "ProgressivePeaks.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace armix::editor {
namespace fs=std::filesystem;
struct SealedTake {
    fs::path file;
    std::uint64_t epoch{},frames{};
    unsigned rate{};
    std::uint64_t clipped{},nonFinite{};
};
// Worker-owned file transaction. Root is a locally selected recording
// directory; create an exclusive session subdirectory (never truncate an
// existing user file). Rotation is based on actual epoch/rate or RIFF limit.
// No implicit discard; unsealed .partial files remain for recovery.
class RecordingFileSink final {
public:
    bool begin(const fs::path& root,std::uint64_t serial){
        if(!directory_.empty()||!serial)return false;
        std::error_code ec;
        fs::create_directories(root,ec);if(ec)return fail("Cannot create recording folder");
        const auto stamp=std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        for(unsigned i=0;i<128;++i){
            auto candidate=root/("Take-"+std::to_string(stamp)+"-"+std::to_string(serial)+"-"+std::to_string(i));
            ec.clear();if(fs::create_directory(candidate,ec)){directory_=std::move(candidate);return true;}
            if(ec)return fail("Cannot create take folder");
        }
        return fail("Cannot reserve unique take folder");
    }
    const fs::path& directory()const noexcept{return directory_;}
    const std::vector<SealedTake>& sealed()const noexcept{return sealed_;}
    const std::string& error()const noexcept{return error_;}
    std::uint64_t activeFrames()const noexcept{return writer_?writer_->frames():0;}
    unsigned activeRate()const noexcept{return rate_;}
    const ProgressivePeaks<1024>& peaks()const noexcept{return peaks_;}
    StereoPeak recentPeak()const noexcept{return recent_;}
    bool failed()const noexcept{return !error_.empty();}
    template<class Block>
    bool append(const Block& b){
        if(failed()||directory_.empty()||!b.epoch||!b.rate||!b.frames||
           b.frames>b.left.size()||b.frames>b.right.size())return fail("Invalid capture block");
        if(writer_&&(b.gapBefore||b.epoch!=epoch_||b.rate!=rate_||
           b.frames>Wav24Writer::maxFrames-writer_->frames())){
            if(!seal())return false;
        }
        if(!writer_&&!openPart(b.epoch,b.rate))return false;
        if(writer_->append(b.left.data(),b.right.data(),b.frames)!=Wav24Writer::Result::ok)
            return fail("Recording write failed; partial file retained");
        if(!peaks_.append(b.left.data(),b.right.data(),static_cast<int>(b.frames)))
            return fail("Recording waveform index failed");
        recent_={};
        for(unsigned i=0;i<b.frames;++i)recent_.add(b.left[i],b.right[i]);
        // Header checkpoint approximately every second of committed PCM.
        if(writer_->frames()-checkpointFrames_>=rate_){
            if(!writer_->checkpoint())return fail("Recording checkpoint failed; partial retained");
            checkpointFrames_=writer_->frames();
        }
        return true;
    }
    bool finish(){return !failed()&&seal();}
private:
    bool fail(const char* why){if(error_.empty())error_=why;return false;}
    bool openPart(std::uint64_t epoch,unsigned rate){
        const auto name="Part-"+std::to_string(sealed_.size()+1);
        partial_=directory_/(name+".wav.partial");final_=directory_/(name+".wav");
        std::error_code ec;
        if(fs::exists(partial_,ec)||ec||fs::exists(final_,ec)||ec)return fail("Take part already exists");
        stream_.open(partial_,std::ios::binary|std::ios::out);
        if(!stream_)return fail("Cannot open take part");
        writer_=std::make_unique<Wav24Writer>(stream_,rate);
        if(!writer_->good())return fail("Cannot write WAV header");
        epoch_=epoch;rate_=rate;checkpointFrames_=0;peaks_=ProgressivePeaks<1024>{};
        return true;
    }
    bool seal(){
        if(!writer_)return true;
        const SealedTake receipt{final_,epoch_,writer_->frames(),rate_,
            writer_->clippedSamples(),writer_->nonFiniteSamples()};
        if(!writer_->finalize())return fail("Cannot finalize WAV; partial retained");
        writer_.reset();stream_.close();
        if(stream_.fail())return fail("Cannot close WAV; partial retained");
        std::error_code ec;
        // Publish without a long full-file copy competing with capture.
        // Both paths belong to our unique take folder. Never replace a file.
        fs::create_hard_link(partial_,final_,ec);
        if(ec){
#if defined(_WIN32)
            if(!::MoveFileW(partial_.c_str(),final_.c_str()))
                return fail("Cannot publish take; WAV partial retained");
#else
            return fail("Cannot publish take on this filesystem; WAV partial retained");
#endif
        }
        sealed_.push_back(receipt);
        ec.clear();fs::remove(partial_,ec);
        // A leftover .partial is recoverable and must not revoke a good take.
        rate_=0;epoch_=0;return true;
    }
    fs::path directory_,partial_,final_;
    std::ofstream stream_;
    std::unique_ptr<Wav24Writer> writer_;
    ProgressivePeaks<1024> peaks_;StereoPeak recent_;
    std::vector<SealedTake> sealed_;
    std::string error_;
    std::uint64_t epoch_{},checkpointFrames_{};
    unsigned rate_{};
};
// Reader for the exact canonical PCM24 WAV written above (not a generic
// WAV parser). Validate file extent before publishing media; independent
// instances for preview/export avoid seek contention.
class OwnedWav24Reader final {
public:
    explicit OwnedWav24Reader(const fs::path& path):in_(path,std::ios::binary){
        std::array<unsigned char,44> h{};
        in_.read(reinterpret_cast<char*>(h.data()),h.size());
        if(!in_||!tag(h,0,"RIFF")||!tag(h,8,"WAVE")||!tag(h,12,"fmt ")||
           !tag(h,36,"data")||u32(h,16)!=16||u16(h,20)!=1||
           u16(h,22)!=2||u16(h,32)!=6||u16(h,34)!=24)return;
        const auto bytes=u32(h,40);const auto rate=u32(h,24);
        if(bytes%6||u32(h,4)!=std::uint64_t(bytes)+36||
           !rate||std::uint64_t(rate)*6!=u32(h,28))return;
        in_.seekg(0,std::ios::end);
        if(!in_||in_.tellg()!=std::streampos(std::streamoff(44)+bytes))return;
        frames_=bytes/6;rate_=rate;valid_=true;
    }
    bool valid()const noexcept{return valid_;}
    Frame frames()const noexcept{return frames_;}
    unsigned rate()const noexcept{return rate_;}
    bool read(Frame at,int count,float* l,float* r){
        if(!valid_||at<0||count<=0||at>frames_||count>frames_-at||!l||!r||l==r)return false;
        in_.clear();in_.seekg(std::streamoff(44)+at*6);
        std::array<unsigned char,1024*6> data{};
        for(int pos=0;pos<count;){
            const int n=std::min(1024,count-pos);
            in_.read(reinterpret_cast<char*>(data.data()),n*6);if(!in_)return false;
            for(int j=0;j<n;++j){l[pos+j]=decode(data.data()+6*j);r[pos+j]=decode(data.data()+6*j+3);}
            pos+=n;
        }
        return true;
    }
private:
    using Header=std::array<unsigned char,44>;
    static bool tag(const Header& h,unsigned at,const char* s){
        for(unsigned j=0;j<4;++j)if(h[at+j]!=static_cast<unsigned char>(s[j]))return false;
        return true;
    }
    static unsigned u16(const Header& h,unsigned at){return unsigned(h[at])|(unsigned(h[at+1])<<8);}
    static std::uint32_t u32(const Header& h,unsigned at){
        return std::uint32_t(h[at])|(std::uint32_t(h[at+1])<<8)|
            (std::uint32_t(h[at+2])<<16)|(std::uint32_t(h[at+3])<<24);
    }
    static float decode(const unsigned char* p){
        const std::uint32_t v=std::uint32_t(p[0])|(std::uint32_t(p[1])<<8)|(std::uint32_t(p[2])<<16);
        const auto signedValue=v>=0x800000u?std::int64_t(v)-0x1000000:std::int64_t(v);
        return static_cast<float>(double(signedValue)/8388608.0);
    }
    std::ifstream in_;Frame frames_{};unsigned rate_{};bool valid_{};
};
} // namespace armix::editor
