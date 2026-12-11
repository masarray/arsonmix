// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <limits>
#include <utility>
#include <vector>

namespace armix::editor {
using Frame=std::int64_t;
using Id=std::uint64_t;
inline constexpr Frame maxFrame=Frame{1}<<48;
inline constexpr std::size_t maxSpans=8192, maxHistory=64, maxRamps=16;
struct Range {
    Frame begin{},end{};
    bool valid()const noexcept{return begin>=0&&end>begin&&end<=maxFrame;}
    Frame length()const noexcept{return end-begin;}
};
struct Ramp {
    double first{1},last{1};
    double at(Frame i,Frame n)const noexcept{
        return n<=1?first:first+(last-first)*(double(i)/double(n-1));
    }
};
struct Span {
    Id source{}; // 0 is explicit silence, not missing media
    Frame offset{},length{};
    double gain{1};
    std::vector<Ramp> ramps;
    double amplitude(Frame i)const noexcept{
        double v=gain;for(const auto& r:ramps)v*=r.at(i,length);return v;
    }
    Span slice(Frame start,Frame n)const{
        Span s=*this;if(source)s.offset+=start;s.length=n;
        for(std::size_t k=0;k<ramps.size();++k)
            s.ramps[k]={ramps[k].at(start,length),ramps[k].at(start+n-1,length)};
        return s;
    }
};
struct Clip {
    Id id{};
    Frame start{};
    std::vector<Span> spans;
    Frame length()const noexcept{Frame n=0;for(const auto& s:spans)n+=s.length;return n;}
    Frame end()const noexcept{return start+length();}
};
struct Snapshot {
    std::uint64_t revision{};
    std::vector<Clip> clips;
    Frame length()const noexcept{return clips.empty()?0:clips.back().end();}
};
struct Clipboard {Frame length{};std::vector<Clip> clips;};
// Control owner only; workers take independent immutable Snapshot values.
// Asset IDs refer to owned immutable project-rate stereo PCM, retained
// while any project/history/clipboard/worker snapshot references them.
class Project final {
public:
    explicit Project(unsigned rate):rate_(rate){}
    unsigned rate()const noexcept{return rate_;}
    const Snapshot& state()const noexcept{return state_;}
    const Clipboard& clipboard()const noexcept{return clipboard_;}
    bool canUndo()const noexcept{return !undo_.empty();}
    bool canRedo()const noexcept{return !redo_.empty();}
    bool registerAsset(Id id,Frame frames,unsigned rate){
        if(!id||frames<=0||frames>maxFrame||!rate_||rate!=rate_)return false;
        const auto [it,inserted]=assets_.emplace(id,frames);
        return inserted||it->second==frames;
    }
    // Restore only validated metadata; no partial publication or restored
    // undo history. The caller registers verified media on a candidate.
    bool restore(Snapshot candidate){
        if(candidate.revision==std::numeric_limits<std::uint64_t>::max()||
           !validate(candidate.clips))return false;
        Id highest=0;for(const auto& c:candidate.clips)highest=std::max(highest,c.id);
        if(highest>=std::numeric_limits<Id>::max()-1)return false;
        nextId_=highest+1;state_=std::move(candidate);
        undo_.clear();redo_.clear();clipboard_={};return true;
    }
    bool append(Id asset,Frame start,Frame offset,Frame count){
        if(!asset||!validSpan({asset,offset,count,1,{}})||start<0||start>maxFrame-count)return false;
        auto next=state_.clips;next.push_back({mint(),start,{{asset,offset,count,1,{}}}});
        return commit(std::move(next));
    }
    bool split(Frame at){
        if(at<=0||at>=state_.length())return false;
        auto next=state_.clips;if(!boundary(next,at))return false;return commit(std::move(next));
    }
    bool erase(Range r,bool ripple){
        if(!within(r))return false;
        auto next=state_.clips;removeRange(next,r,ripple);return commit(std::move(next));
    }
    bool copy(Range r){
        if(!within(r))return false;
        clipboard_=extract(r);return true;
    }
    bool cut(Range r,bool ripple){
        if(!within(r))return false;
        auto copied=extract(r);auto next=state_.clips;removeRange(next,r,ripple);
        if(!commit(std::move(next)))return false;
        clipboard_=std::move(copied);return true;
    }
    bool paste(Frame at,bool ripple,std::optional<Range> replacement={}){
        if(at<0||at>maxFrame||clipboard_.length<=0||clipboard_.length>maxFrame-at)return false;
        auto next=state_.clips;
        if(replacement){
            if(ripple||!within(*replacement)||replacement->begin!=at||
               replacement->length()!=clipboard_.length)return false;
            removeRange(next,*replacement,false);
        }
        if(ripple){
            boundary(next,at);
            for(auto& c:next)if(c.start>=at){
                if(c.end()>maxFrame-clipboard_.length)return false;
                c.start+=clipboard_.length;
            }
        }else{
            for(const auto& c:next)if(c.start<at+clipboard_.length&&c.end()>at)return false;
        }
        for(auto c:clipboard_.clips){c.id=mint();c.start+=at;next.push_back(std::move(c));}
        // Preserve a copied trailing gap even when pasted at project end.
        const auto tail=clipboard_.clips.empty()?0:clipboard_.clips.back().end();
        if(tail<clipboard_.length)
            next.push_back({mint(),at+tail,{{0,0,clipboard_.length-tail,1,{}}}});
        return commit(std::move(next));
    }
    bool move(Id id,Frame start){
        if(start<0)return false;
        auto next=state_.clips;
        auto i=std::find_if(next.begin(),next.end(),[&](const auto& c){return c.id==id;});
        if(i==next.end()||start>maxFrame-i->length()||start==i->start)return false;
        i->start=start;return commit(std::move(next));
    }
    bool trim(Id id,Range keep){
        if(!keep.valid())return false;
        auto next=state_.clips;
        auto i=std::find_if(next.begin(),next.end(),[&](const auto& c){return c.id==id;});
        if(i==next.end()||keep.begin<i->start||keep.end>i->end()||
           (keep.begin==i->start&&keep.end==i->end()))return false;
        *i=portion(*i,keep.begin,keep.end,i->id);return commit(std::move(next));
    }
    bool join(Range r){
        if(!within(r))return false;
        auto next=state_.clips;boundary(next,r.begin);boundary(next,r.end);
        Clip joined{mint(),r.begin,{}};Frame pos=r.begin;std::size_t count=0;
        for(const auto& c:next)if(c.start>=r.begin&&c.end()<=r.end){
            if(c.start>pos)joined.spans.push_back({0,0,c.start-pos,1,{}});
            joined.spans.insert(joined.spans.end(),c.spans.begin(),c.spans.end());
            pos=c.end();++count;
        }
        if(count<2)return false;
        if(pos<r.end)joined.spans.push_back({0,0,r.end-pos,1,{}});
        removeRange(next,r,false);next.push_back(std::move(joined));return commit(std::move(next));
    }
    bool silence(Range r){
        if(!within(r))return false;
        auto next=state_.clips;removeRange(next,r,false);
        next.push_back({mint(),r.begin,{{0,0,r.length(),1,{}}}});return commit(std::move(next));
    }
    bool gain(Range r,double amount,std::optional<std::uint64_t> expected={}){
        if(!within(r)||!std::isfinite(amount)||amount<0||amount>1024||
           (expected&&*expected!=state_.revision))return false;
        auto next=state_.clips;boundary(next,r.begin);boundary(next,r.end);bool changed=false;
        for(auto& c:next)if(c.start>=r.begin&&c.end()<=r.end)
            for(auto& s:c.spans)if(s.source){s.gain*=amount;changed=true;}
        return changed&&commit(std::move(next));
    }
    bool fade(Range r,bool in){
        if(!within(r))return false;
        auto next=state_.clips;boundary(next,r.begin);boundary(next,r.end);bool changed=false;
        const auto value=[&](Frame f){
            const auto t=r.length()==1?1.0:double(f-r.begin)/double(r.length()-1);
            return in?t:1.0-t;
        };
        for(auto& c:next)if(c.start>=r.begin&&c.end()<=r.end){
            Frame at=c.start;
            for(auto& s:c.spans){
                if(s.source){
                    if(s.ramps.size()>=maxRamps)return false;
                    s.ramps.push_back({value(at),value(at+s.length-1)});changed=true;
                }
                at+=s.length;
            }
        }
        return changed&&commit(std::move(next));
    }
    bool undo(){
        if(undo_.empty())return false;
        remember(redo_,std::move(state_.clips));state_.clips=std::move(undo_.back());
        undo_.pop_back();++state_.revision;return true;
    }
    bool redo(){
        if(redo_.empty())return false;
        remember(undo_,std::move(state_.clips));state_.clips=std::move(redo_.back());
        redo_.pop_back();++state_.revision;return true;
    }
private:
    using Clips=std::vector<Clip>;
    bool within(Range r)const noexcept{return r.valid()&&r.end<=state_.length();}
    Id mint()noexcept{return nextId_++;}
    bool validSpan(const Span& s)const{
        if(s.length<=0||s.length>maxFrame||s.offset<0||
           !std::isfinite(s.gain)||s.gain<0||s.gain>1024||s.ramps.size()>maxRamps)return false;
        for(auto r:s.ramps)if(!std::isfinite(r.first)||!std::isfinite(r.last)||
           r.first<0||r.first>1||r.last<0||r.last>1)return false;
        if(!s.source)return s.offset==0;
        const auto it=assets_.find(s.source);
        return it!=assets_.end()&&s.offset<=it->second&&s.length<=it->second-s.offset;
    }
    static Clip portion(const Clip& c,Frame begin,Frame end,Id id){
        Clip out{id,begin,{}};Frame pos=c.start;
        for(const auto& s:c.spans){
            const Frame a=std::max(begin,pos),b=std::min(end,pos+s.length);
            if(b>a)out.spans.push_back(s.slice(a-pos,b-a));
            pos+=s.length;
        }
        return out;
    }
    bool boundary(Clips& clips,Frame f){
        for(std::size_t i=0;i<clips.size();++i)if(clips[i].start<f&&f<clips[i].end()){
            const auto& c=clips[i];auto right=portion(c,f,c.end(),mint());
            auto left=portion(c,c.start,f,c.id);
            clips[i]=std::move(left);
            clips.insert(clips.begin()+static_cast<std::ptrdiff_t>(i+1),std::move(right));return true;
        }
        return false;
    }
    void removeRange(Clips& clips,Range r,bool ripple){
        boundary(clips,r.begin);boundary(clips,r.end);
        std::erase_if(clips,[&](const auto& c){return c.start>=r.begin&&c.end()<=r.end;});
        if(ripple)for(auto& c:clips)if(c.start>=r.end)c.start-=r.length();
    }
    Clipboard extract(Range r)const{
        Clipboard out{r.length(),{}};
        for(const auto& c:state_.clips){
            const Frame a=std::max(c.start,r.begin),b=std::min(c.end(),r.end);
            if(a<b){auto part=portion(c,a,b,c.id);part.start-=r.begin;out.clips.push_back(std::move(part));}
        }
        return out;
    }
    static void remember(std::vector<Clips>& history,Clips clips){
        if(history.size()>=maxHistory)history.erase(history.begin());
        history.push_back(std::move(clips));
    }
    bool validate(const Clips& next)const{
        Frame end=0;std::size_t spans=0;std::set<Id> ids;
        for(const auto& c:next){
            if(!c.id||!ids.insert(c.id).second||c.start<end||c.start>maxFrame||c.spans.empty())return false;
            Frame pos=c.start;
            for(const auto& s:c.spans){
                if(++spans>maxSpans||!validSpan(s)||s.length>maxFrame-pos)return false;
                pos+=s.length;
            }
            end=pos;
        }
        return true;
    }
    bool commit(Clips next){
        std::sort(next.begin(),next.end(),[](const auto& a,const auto& b){return a.start<b.start;});
        if(!validate(next))return false;
        remember(undo_,std::move(state_.clips));redo_.clear();
        state_.clips=std::move(next);++state_.revision;return true;
    }
    unsigned rate_;Id nextId_{1};Snapshot state_;std::map<Id,Frame> assets_;
    Clipboard clipboard_;std::vector<Clips> undo_,redo_;
};
// Worker-only shared PCM renderer for preview/export/peak scan. A read
// failure invalidates the block; unavailable media is not treated as silence.
template<class Reader>
bool render(const Snapshot& snapshot,Frame start,int count,float* l,float* r,Reader&& read){
    if(!l||!r||l==r||count<=0||start<0||start>maxFrame-count)return false;
    std::fill_n(l,count,0.f);std::fill_n(r,count,0.f);
    const Frame end=start+count;
    auto first=std::lower_bound(snapshot.clips.begin(),snapshot.clips.end(),start,
        [](const Clip& c,Frame t){return c.end()<=t;});
    for(auto it=first;it!=snapshot.clips.end()&&it->start<end;++it){
        Frame pos=it->start;
        for(const auto& s:it->spans){
            const Frame a=std::max(start,pos),b=std::min(end,pos+s.length);
            if(a<b&&s.source){
                const auto n=static_cast<int>(b-a);
                auto* dl=l+(a-start);auto* dr=r+(a-start);
                if(!read(s.source,s.offset+a-pos,n,dl,dr)){
                    std::fill_n(l,count,0.f);std::fill_n(r,count,0.f);return false;
                }
                for(int j=0;j<n;++j){
                    const double v=s.amplitude(a-pos+j);
                    dl[j]=static_cast<float>(dl[j]*v);dr[j]=static_cast<float>(dr[j]*v);
                }
            }
            pos+=s.length;if(pos>=end)break;
        }
    }
    return true;
}
} // namespace armix::editor
