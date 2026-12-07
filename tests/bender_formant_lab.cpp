// SPDX-License-Identifier: AGPL-3.0-only
// Isolated engineering comparator, NOT linked into the product.
// Causal adaptive source-envelope filtering without any F0 detector.
// Fixed history, stable FIR, no audio FIFO and no synthesis voice gating.
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <vector>
class FormantLab {
    static constexpr int H=2048,N=512,M=256,P=16,T=192;
    static constexpr double pi=3.14159265358979323846;
    using C=std::complex<float>;
    std::array<float,H> history{};
    std::array<float,M> window{},frame{};
    std::array<C,N> roots{},buf{};
    std::array<float,T> old{},next{};
    unsigned pos=0,seen=0;
    int dec=3,taps=96,hop=480,until=480,fade=0,fadeN=240;
    float rate=48000,ratio=1;
    void fft(bool inverse) {
        for(unsigned i=1,j=0;i<N;++i){unsigned b=N/2;for(;j&b;b>>=1)j^=b;j^=b;if(i<j)std::swap(buf[i],buf[j]);}
        for(int l=2;l<=N;l*=2)for(int i=0;i<N;i+=l)for(int j=0;j<l/2;++j){
            C w=roots[j*N/l];if(inverse)w=std::conj(w);
            const C a=buf[i+j],b=buf[i+j+l/2]*w;buf[i+j]=a+b;buf[i+j+l/2]=a-b;
        }
        if(inverse)for(auto& v:buf)v/=float(N);
    }
    float past(unsigned i)const{return history[(pos-1-i)&(H-1)];}
    float averaged(unsigned i)const{float x=0;for(int j=0;j<dec;++j)x+=past(i*unsigned(dec)+unsigned(j));return x/dec;}
    void rebuild() {
        if(seen<unsigned((M+1)*dec))return;
        // Pre-emphasized LPC envelope on a causal low-rate analysis frame.
        // Diagonal loading and reflection limits prevent degenerate fits.
        float prev=averaged(M);
        for(int i=0;i<M;++i){const float x=averaged(M-1-i);frame[i]=(x-.94f*prev)*window[i];prev=x;}
        std::array<double,P+1> r{},a{},tmp{};
        for(int k=0;k<=P;++k)for(int i=k;i<M;++i)r[k]+=double(frame[i])*frame[i-k];
        if(r[0]<1e-9){next={};next[0]=1;fade=0;return;}
        double error=r[0]*1.003;a[0]=1;
        for(int k=1;k<=P;++k){
            double sum=r[k];for(int j=1;j<k;++j)sum+=a[j]*r[k-j];
            const double ref=std::clamp(-sum/std::max(error,1e-12),-.97,.97);
            tmp=a;tmp[k]=ref;for(int j=1;j<k;++j)tmp[j]=a[j]+ref*a[k-j];
            a=tmp;error*=1-ref*ref;
        }
        const double arate=rate/dec;
        const double limit=.46*arate*std::min(1.f,ratio);
        auto logDen=[&](double f){const double w=-2*pi*f/arate;const std::complex<double> z(std::cos(w),std::sin(w));std::complex<double> v=a[P];for(int j=P-1;j>=0;--j)v=v*z+a[j];return std::log(std::max(std::abs(v),.01));};
        for(int k=0;k<=N/2;++k){
            const double f=double(k)*rate/N;
            const double taper=std::clamp(f/120.,0.,1.)*std::clamp((limit-f)/(.18*limit),0.,1.);
            const float g=taper>0?float(taper*std::clamp(logDen(f)-logDen(f/ratio),-1.38,1.38)):0.f;
            buf[k]=C(g,0);if(k&&k<N/2)buf[N-k]=buf[k];
        }
        // Convert bounded log amplitude ratio to minimum-phase response.
        fft(true);for(int k=1;k<N/2;++k)buf[k]*=2.f;for(int k=N/2+1;k<N;++k)buf[k]=C{};
        fft(false);for(auto& v:buf)v=std::exp(v);fft(true);
        const float f=float(fade)/fadeN;
        for(int k=0;k<taps;++k){
            old[k]+=(next[k]-old[k])*f;
            const float w=std::clamp(float(taps-k)/(taps*.25f),0.f,1.f);
            next[k]=buf[k].real()*w;
        }
        fade=0;
    }
public:
    bool prepare(float sr,float st) {
        if(sr<44100||sr>96000||!std::isfinite(st)||std::abs(st)>12)return false;
        *this=FormantLab{};rate=sr;ratio=std::exp2(st/12);dec=std::max(1,int(std::lround(rate/16000)));
        taps=std::min(T,int(std::lround(rate*.002f)));hop=std::max(1,int(rate*.010f));until=hop;fadeN=std::max(1,int(rate*.005f));fade=fadeN;
        old[0]=next[0]=1;
        for(int i=0;i<M;++i)window[i]=float(.54-.46*std::cos(2*pi*i/(M-1)));
        for(int i=0;i<N;++i)roots[i]=C(float(std::cos(-2*pi*i/N)),float(std::sin(-2*pi*i/N)));
        return true;
    }
    float process(float x) {
        history[pos++&(H-1)]=x;if(seen<0x7fffffffu)++seen;
        if(ratio==1)return x;
        if(--until<=0){rebuild();until=hop;}
        if(fade<fadeN)++fade;
        const float f=float(fade)/fadeN;float y=0;
        for(int k=0;k<taps;++k)y+=(old[k]+(next[k]-old[k])*f)*past(unsigned(k));
        return y;
    }
};
int main(int argc,char** argv) {
    if(argc!=4)return 2;
    FormantLab c;if(!c.prepare(48000,float(std::atof(argv[3]))))return 3;
    auto in=std::fopen(argv[1],"rb"),out=std::fopen(argv[2],"wb");if(!in||!out)return 4;
    float x;while(std::fread(&x,4,1,in)==1){const float y=c.process(x);if(!std::isfinite(y)||std::fwrite(&y,4,1,out)!=1)return 5;}
    std::fclose(in);std::fclose(out);return 0;
}
