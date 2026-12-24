// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeFxWin32Owner.h"
#include <cstddef>
#include <vector>

namespace armix::ui::artwork {
inline constexpr unsigned char opaqueEdgeCoverage=128;

// Convert a scaled artwork alpha plane to the binary silhouette required by
// ordinary HWND regions. Only transparency connected to the outside is cut:
// enclosed optical apertures and translucent material still belong to the
// faceplate, not the desktop. No image RGB, DSP or draw-loop state is changed.
inline std::vector<ArtworkRegionRect> silhouetteFromAlpha(std::vector<unsigned char> alpha,
                                                         int width,int height) {
    if(width<=0||height<=0||alpha.size()!=std::size_t(width)*std::size_t(height))return {};
    constexpr unsigned char open=0,solid=1,exterior=2;
    for(auto& a:alpha)a=a>=opaqueEdgeCoverage?solid:open;
    std::vector<std::size_t> pending;
    const auto mark=[&](int x,int y) {
        const auto i=std::size_t(y)*std::size_t(width)+std::size_t(x);
        if(alpha[i]==open){alpha[i]=exterior;pending.push_back(i);}
    };
    for(int x=0;x<width;++x){mark(x,0);mark(x,height-1);}
    for(int y=1;y<height-1;++y){mark(0,y);mark(width-1,y);}
    // Eight-connected exterior also removes one-pixel diagonal matte islands.
    for(std::size_t n=0;n<pending.size();++n){
        const auto i=pending[n];const int x=int(i%std::size_t(width)),y=int(i/std::size_t(width));
        for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx){
            const int nx=x+dx,ny=y+dy;
            if(nx>=0&&nx<width&&ny>=0&&ny<height)mark(nx,ny);
        }
    }
    // Sorted, nonoverlapping one-row rectangles for the native region API.
    // Interior apertures (open but not connected to the edge) remain included.
    std::vector<ArtworkRegionRect> result;
    result.reserve(std::size_t(height));
    for(int y=0;y<height;++y){
        const auto start=std::size_t(y)*std::size_t(width);
        int x=0;
        while(x<width){
            while(x<width&&alpha[start+std::size_t(x)]==exterior)++x;
            const int left=x;
            while(x<width&&alpha[start+std::size_t(x)]!=exterior)++x;
            if(left<x)result.push_back({left,y,x,y+1});
        }
    }
    return result;
}
} // namespace armix::ui::artwork
