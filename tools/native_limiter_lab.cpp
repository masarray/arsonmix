// SPDX-License-Identifier: AGPL-3.0-only
#include "engine/builtin_fx/LimiterCore.h"
#include "engine/dsp/NativeProgramLoudness.h"
#include <bit>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__linux__)
#include <time.h>
#endif
using namespace armix::builtin_fx::limiter;
static_assert(sizeof(float)==4 && std::numeric_limits<float>::is_iec559);
static_assert(std::endian::native==std::endian::little);
static void u32(std::ostream& out,std::uint32_t v){out.write(reinterpret_cast<const char*>(&v),4);}
static void u16(std::ostream& out,std::uint16_t v){out.write(reinterpret_cast<const char*>(&v),2);}
static void wavHeader(std::ostream& out,unsigned rate,std::uint32_t bytes){
    out.write("RIFF",4);u32(out,48+bytes);out.write("WAVEfmt ",8);u32(out,16);u16(out,3);u16(out,2);
    u32(out,rate);u32(out,rate*8);u16(out,8);u16(out,32);
    out.write("fact",4);u32(out,4);u32(out,bytes/8);out.write("data",4);u32(out,bytes);
}
static double db(double v){return 20*std::log10(v);}
static void number(double v){if(std::isfinite(v))std::cout<<v;else std::cout<<"null";}
static Prepared prepare(Settings s,unsigned rate){auto p=Prepared::make(s,rate);if(!p)throw std::runtime_error("invalid settings/rate");return *p;}
static float parseFloat(const char* arg){std::size_t pos=0;const std::string s(arg);float v=std::stof(s,&pos);if(pos!=s.size())throw std::runtime_error("invalid numeric argument");return v;}
static unsigned parseRate(const char* arg){std::size_t pos=0;const std::string s(arg);auto v=std::stoul(s,&pos);if(pos!=s.size()||v<8000||v>192000)throw std::runtime_error("invalid rate");return static_cast<unsigned>(v);}
static int render(int argc,char** argv){
    if(argc<6||argc>9)throw std::runtime_error("render INPUT.f32le OUTPUT.wav RATE PRESET [GAIN_DB [CEILING_DB [FIXED_RELEASE_MS]]]");
    const unsigned rate=parseRate(argv[4]);
    const auto it=std::find_if(presets.begin(),presets.end(),[&](const Preset& p){return std::string(argv[5])==p.id;});
    if(it==presets.end())throw std::runtime_error("unknown preset");
    auto s=it->settings;if(argc>6)s.gainDb=parseFloat(argv[6]);if(argc>7)s.ceilingDb=parseFloat(argv[7]);if(argc>8){s.releaseMs=parseFloat(argv[8]);s.autoRelease=false;}
    Core core;core.prepare(prepare(s,rate));
    armix::dsp::NativeProgramLoudness meter;const bool measured=meter.prepare(rate,2,1);
    std::ifstream in(argv[2],std::ios::binary|std::ios::ate);if(!in)throw std::runtime_error("cannot open input");
    const auto size=in.tellg();if(size<0||size%8||size>0xffffffffLL-48)throw std::runtime_error("invalid input size (stereo float32 RIFF limit)");
    // Refuse existing output (also prevents destructive input/output aliasing).
    if(std::ifstream(argv[3],std::ios::binary).good())throw std::runtime_error("output exists");
    in.seekg(0);std::ofstream out(argv[3],std::ios::binary);if(!out)throw std::runtime_error("cannot open output");
    wavHeader(out,rate,static_cast<std::uint32_t>(size));
    std::array<float,2048> pcm{};std::array<float,1024> l{},r{};Summary total;
    std::uint64_t frames=0;
    while(in.read(reinterpret_cast<char*>(pcm.data()),sizeof(pcm))||in.gcount()){
        if(in.bad()||in.gcount()%8)throw std::runtime_error("input read error");
        const auto n=static_cast<unsigned>(in.gcount()/8);
        for(unsigned i=0;i<n;++i){l[i]=pcm[2*i];r[i]=pcm[2*i+1];}
        const auto m=core.process(l.data(),r.data(),n);
        if(measured&&!meter.process(l.data(),r.data(),n,frames))throw std::runtime_error("analysis continuity failure");
        for(unsigned i=0;i<n;++i){pcm[2*i]=l[i];pcm[2*i+1]=r[i];}
        out.write(reinterpret_cast<const char*>(pcm.data()),n*8);if(!out)throw std::runtime_error("output write error");
        frames+=n;total.drivenPeak=std::max(total.drivenPeak,m.drivenPeak);total.outputPeak=std::max(total.outputPeak,m.outputPeak);total.minimumGain=std::min(total.minimumGain,m.minimumGain);total.invalidSamples+=m.invalidSamples;
    }
    out.close();if(!out||frames*8!=static_cast<std::uint64_t>(size))throw std::runtime_error("incomplete render");
    std::cout<<std::setprecision(10)<<"{\"frames\":"<<frames<<",\"rate\":"<<rate<<",\"latency_samples\":0,\"driven_dbfs\":";number(db(total.drivenPeak));std::cout<<",\"output_dbfs\":";number(db(total.outputPeak));std::cout<<",\"max_gr_db\":";number(-db(total.minimumGain));std::cout<<",\"invalid_samples\":"<<total.invalidSamples;
    meter.finish();const auto reading=meter.read();
    std::cout<<",\"analysis_supported\":"<<(reading.supported?"true":"false");
    const auto field=[&](const char* name,bool valid,double value){std::cout<<",\""<<name<<"_valid\":"<<(valid?"true":"false")<<",\""<<name<<"\":";number(valid?value:armix::dsp::NativeProgramLoudness::unavailable);};
    field("lufs_m",reading.momentaryValid,reading.momentary);field("lufs_s",reading.shortTermValid,reading.shortTerm);field("lufs_i",reading.integratedValid,reading.integrated);field("lra_lu",reading.lraValid,reading.lra);field("held_dbtp",reading.truePeakValid,reading.truePeak);
    std::cout<<",\"analysis_gaps\":"<<reading.gaps<<"}\n";
    return 0;
}
// Profiling only: never in production callback. Windows reports thread
// cycles, not fictional microseconds converted at a nominal CPU frequency.
static std::uint64_t threadWork(){
#if defined(_WIN32)
    ULONG64 cycles=0;if(!QueryThreadCycleTime(GetCurrentThread(),&cycles))throw std::runtime_error("QueryThreadCycleTime failed");return cycles;
#elif defined(__linux__)
    timespec t{};if(clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t)!=0)throw std::runtime_error("thread CPU clock failed");
    return static_cast<std::uint64_t>(t.tv_sec)*1000000000ULL+static_cast<std::uint64_t>(t.tv_nsec);
#else
    return 0;
#endif
}
static void benchmark(){
    using Clock=std::chrono::steady_clock;
    #if defined(_WIN32)
    constexpr const char* unit="cycles";
#elif defined(__linux__)
    constexpr const char* unit="cpu_ns";
#else
    constexpr const char* unit="unavailable";
#endif
    std::cout<<"frames,instances,scenario,p50_us,p95_us,p99_us,max_us,p99_callback_percent,thread_unit,thread_p50,thread_p95,thread_p99,thread_max\n";
    std::vector<std::uint64_t> empty;empty.reserve(600);
    for(unsigned j=0;j<600;++j){const auto a=threadWork();const auto b=threadWork();empty.push_back(b-a);}
    std::sort(empty.begin(),empty.end());
    std::cerr<<"thread_clock_pair_overhead "<<unit<<" p50="<<empty[299]<<" p99="<<empty[593]<<"\n";
    volatile double sink=0;
    for(unsigned n:{128u,480u})for(unsigned instances:{1u,32u,64u})for(unsigned mode=0;mode<5;++mode){
        std::vector<Core> cores(instances);const auto p=prepare({},48000);Settings changed{};changed.gainDb=6;const auto edit=prepare(changed,48000);
        for(auto& c:cores)c.prepare(p);
        std::vector<float> input(n),l(n*instances),r(n*instances);
        for(unsigned i=0;i<n;++i)input[i]=mode==0?0:mode==1?0.2f:static_cast<float>(2*std::sin(i*0.17));
        std::vector<double> times;times.reserve(600);
        std::vector<std::uint64_t> work;work.reserve(600);
        for(unsigned trial=0;trial<650;++trial){
            for(unsigned j=0;j<instances;++j){std::copy(input.begin(),input.end(),l.begin()+j*n);std::copy(input.begin(),input.end(),r.begin()+j*n);}
            const auto cpuStart=threadWork();const auto start=Clock::now();double peak=0;
            for(unsigned j=0;j<instances;++j){if(mode==3)cores[j].apply(trial%2?p:edit);const auto summary=cores[j].process(l.data()+j*n,r.data()+j*n,n,mode==4);peak+=summary.outputPeak;if(mode==4)peak+=summary.inputL+summary.inputR+summary.outputL+summary.outputR;}
            const auto end=Clock::now();const auto cpuEnd=threadWork();sink=peak;
            if(trial>=50){times.push_back(std::chrono::duration<double,std::micro>(end-start).count());work.push_back(cpuEnd-cpuStart);}
        }
        std::sort(times.begin(),times.end());std::sort(work.begin(),work.end());const auto percentile=[&](double q){return times[static_cast<std::size_t>(std::ceil(q*times.size()))-1];};
        constexpr const char* names[]{"silence","low","heavy","automation","heavy_stereo_meter"};
        std::cout<<n<<','<<instances<<','<<names[mode]<<','<<percentile(.5)<<','<<percentile(.95)<<','<<percentile(.99)<<','<<times.back()<<','<<percentile(.99)*4.8/n<<','<<unit<<','<<work[299]<<','<<work[569]<<','<<work[593]<<','<<work.back()<<'\n';
    }
    (void)sink;
}
int main(int argc,char** argv){try{
    if(argc==2&&std::string(argv[1])=="benchmark"){benchmark();return 0;}
    if(argc==2&&std::string(argv[1])=="presets"){for(const auto& p:presets)std::cout<<p.id<<'\t'<<p.name<<'\n';return 0;}
    if(argc>1&&std::string(argv[1])=="render")return render(argc,argv);
    throw std::runtime_error("usage: native_limiter_lab presets | benchmark | render INPUT.f32le OUTPUT.wav RATE PRESET [GAIN_DB [CEILING_DB [FIXED_RELEASE_MS]]]");
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
