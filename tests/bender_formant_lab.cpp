// SPDX-License-Identifier: AGPL-3.0-only
// Standalone render of the exact product filter with a fixed shared-history adapter.
#include "../engine/builtin_fx/bender/SourceFormant.h"
#include <cstdio>
#include <cstdlib>
int main(int argc,char** argv) {
    if(argc!=4)return 2;
    const float st=float(std::atof(argv[3]));if(!std::isfinite(st)||std::abs(st)>12)return 3;
    arsonmix::bender::SourceFormant c;c.prepare(48000);
    std::array<float,2048> history{};unsigned pos=0,seen=0;
    const float ratio=std::exp2(st/12.f);
    auto in=std::fopen(argv[1],"rb"),out=std::fopen(argv[2],"wb");if(!in||!out)return 4;
    float x;while(std::fread(&x,4,1,in)==1){
        history[pos++&2047u]=x;if(seen<0x7fffffffu)++seen;
        const float y=c.process([&](unsigned k){return history[(pos-1-k)&2047u];},seen,ratio,st!=0);
        if(!std::isfinite(y)||std::fwrite(&y,4,1,out)!=1)return 5;
    }
    std::fclose(in);std::fclose(out);return 0;
}
