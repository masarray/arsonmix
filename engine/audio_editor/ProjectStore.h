// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "RecordingFileSink.h"
#include "StereoRateConverter.h"
#include <iomanip>
#include <functional>
#include <locale>
#include <map>
#include <set>
#include <sstream>
#include <system_error>

namespace armix::editor {
// File work belongs to ONE non-RT application worker. UI commands publish
// revisioned intent; never call these routines from an audio callback.
// Project-rate immutable media owned by a project directory. No absolute
// external paths in manifests, and no implicit source deletion.
class ProjectStore final{
public:
    explicit ProjectStore(unsigned rate):project_(rate){}
    Project& project()noexcept{return project_;}
    const Project& project()const noexcept{return project_;}
    const fs::path& root()const noexcept{return root_;}
    const std::string& error()const noexcept{return error_;}
    bool create(const fs::path& folder){
        if(!root_.empty()||project_.rate()<8000||project_.rate()>384000)return false;
        std::error_code ec;
        if(!fs::create_directory(folder,ec)||ec)return fail("Choose a new project folder");
        if(!fs::create_directory(folder/"media",ec)||ec)return fail("Cannot create media folder");
        root_=folder;return save();
    }
    // Same-rate canonical take adoption; copy or hard-link only once.
    // An external file is copied, never linked (external edits must not
    // affect a project). A recorder-owned sealed take may be hard-linked.
    bool adopt(const fs::path& source,bool ownedTake=false){
        error_.clear();
        if(root_.empty())return fail("No project open");
        OwnedWav24Reader input(source);
        if(!input.valid()||input.frames()<=0)return fail("Invalid or incomplete PCM24 source");
        if(input.rate()!=project_.rate())
            return importDecoded(input.rate(),input.frames(),
                [&](Frame at,int n,float* l,float* r){return input.read(at,n,l,r);},[]{return false;});
        if(assets_.size()>=maxSpans)return fail("Project source limit");
        Id id=nextAsset_;
        std::error_code ec;
        fs::path dest;
        do{
            if(id==std::numeric_limits<Id>::max())return fail("Source ID exhausted");
            dest=mediaPath(root_,id++);
            ec.clear();const bool exists=fs::exists(dest,ec);if(ec)return fail("Cannot inspect media directory");
            if(!exists)break;
        }while(true);
        const auto asset=id-1;
        bool linked=false;
        if(ownedTake){fs::create_hard_link(source,dest,ec);linked=!ec;}
        if(!linked){
            ec.clear();
            if(!fs::copy_file(source,dest,fs::copy_options::none,ec)||ec)
                return fail("Cannot copy owned audio");
        }
        OwnedWav24Reader check(dest);
        if(!check.valid()||check.frames()!=input.frames()||check.rate()!=input.rate())
            return fail("Copied media verification failed");
        if(!project_.registerAsset(asset,check.frames(),check.rate())||
           !project_.append(asset,project_.state().length(),0,check.frames()))
            return fail("Cannot append source; owned media retained");
        assets_.emplace(asset,check.frames());nextAsset_=id;
        return true;
    }
    // Generic decoder seam (JUCE format reader in native host), worker
    // only. Convert once into owned project-rate PCM; no source overwrite.
    template<class Reader,class Cancel>
    bool importDecoded(unsigned rate,Frame frames,Reader&& reader,Cancel&& cancel){
        error_.clear();
        if(root_.empty()||assets_.size()>=maxSpans)return fail("No project or source limit");
        StereoRateConverter converter(rate,project_.rate());
        const Frame total=converter.outputLength(frames);
        if(total<=0||std::uint64_t(total)>Wav24Writer::maxFrames||
           total>maxFrame-project_.state().length())return fail("Unsupported import length or format");
        Id id=nextAsset_;fs::path dest,partial;std::error_code ec;
        for(;;){
            if(id==std::numeric_limits<Id>::max())return fail("Source ID exhausted");
            dest=mediaPath(root_,id);partial=dest;partial+=".partial";
            const bool a=fs::exists(dest,ec);if(ec)return fail("Cannot inspect media");
            const bool b=fs::exists(partial,ec);if(ec)return fail("Cannot inspect media");
            if(!a&&!b)break;
            ++id;
        }
        bool ok=false;
        {
            std::ofstream out(partial,std::ios::binary|std::ios::out);
            Wav24Writer writer(out,project_.rate());
            std::array<float,4096> l{},r{};
            Frame at=0;
            while(writer.good()&&at<total&&!cancel()){
                const int n=static_cast<int>(std::min<Frame>(total-at,l.size()));
                if(!converter.read(frames,at,n,l.data(),r.data(),reader)||
                   writer.append(l.data(),r.data(),static_cast<unsigned>(n))!=Wav24Writer::Result::ok)break;
                at+=n;
            }
            ok=at==total&&!cancel()&&writer.finalize();out.close();ok=ok&&bool(out);
        }
        if(!ok){fs::remove(partial,ec);return fail("Import cancelled or source read/write failed");}
        fs::create_hard_link(partial,dest,ec);
        if(ec){
#if defined(_WIN32)
            if(!::MoveFileW(partial.c_str(),dest.c_str()))return fail("Import media publication failed");
#else
            return fail("Import media publication failed");
#endif
        }
        ec.clear();fs::remove(partial,ec);
        if(!project_.registerAsset(id,total,project_.rate())||
           !project_.append(id,project_.state().length(),0,total))return fail("Import timeline failed; media retained");
        assets_.emplace(id,total);nextAsset_=id+1;return true;
    }
    // Receipt and timeline share the same atomic manifest. Even if a take
    // was deleted from the timeline later, it must not be imported again.
    bool admitTake(const fs::path& file){
        const auto rel=file.lexically_relative(root_);
        if(!validReceipt(rel))return fail("Invalid take ownership");
        const auto key=rel.generic_string();
        if(receipts_.count(key))return true;
        if(receipts_.size()>=maxSpans)return fail("Take receipt limit");
        if(!adopt(file,true))return false;
        receipts_.insert(key);return true;
    }
    // Recover sealed receipts, and optionally checkpoint prefixes in an
    // idle project. Never touch active capture or mutate original partials.
    bool recoverSealed(const std::function<bool()>& cancel,bool idlePartials=false){
        std::error_code ec;const auto takes=root_/"takes";
        if(!fs::exists(takes,ec))return !ec;
        std::set<fs::path> uniqueFiles;
        for(fs::directory_iterator it(takes,ec),end;!ec&&it!=end;it.increment(ec)){
            if(cancel())return false;
            if(it->is_symlink(ec)||!it->is_directory(ec))continue;
            for(fs::directory_iterator part(it->path(),ec),last;!ec&&part!=last;part.increment(ec)){
                if(cancel())return false;
                if(part->is_symlink(ec)||!part->is_regular_file(ec))continue;
                auto file=part->path();
                if(idlePartials&&file.extension()==".partial")file.replace_extension();
                if(!validReceipt(file.lexically_relative(root_)))continue;
                uniqueFiles.insert(file);
                if(uniqueFiles.size()>maxSpans)return fail("Take recovery limit");
            }
            if(ec)return fail("Cannot scan take folder");
        }
        if(ec)return fail("Cannot scan take folder");
        std::vector<fs::path> files(uniqueFiles.begin(),uniqueFiles.end());
        std::sort(files.begin(),files.end(),[](const auto& a,const auto& b){
            if(a.parent_path()!=b.parent_path())return a.parent_path()<b.parent_path();
            const auto x=a.filename().string(),y=b.filename().string();
            return x.size()!=y.size()?x.size()<y.size():x<y;
        });
        bool all=true;
        for(const auto& file:files){
            if(cancel())return false;
            if(receipts_.count(file.lexically_relative(root_).generic_string()))continue;
            ec.clear();const bool exists=fs::exists(file,ec);
            if(ec){all=false;continue;}
            if(!exists&&idlePartials){
                auto partial=file;partial+=".partial";
                if(!OwnedWav24Reader::recoverCheckpoint(partial,file,cancel)){all=false;continue;}
            }
            if(fs::is_symlink(file,ec)||ec||!admitTake(file))all=false;
        }
        return all;
    }
    // Versioned, bounded text manifest. Immutable assets remain even if
    // currently unreferenced (undo/history may still reference them).
    // Publish atomically on same filesystem; preserve old manifest on error.
    bool save(){
        error_.clear();
        if(root_.empty())return fail("No project open");
        const auto tmp=root_/"project.armix.tmp",dest=root_/"project.armix";
        std::ofstream out(tmp,std::ios::binary|std::ios::trunc);
        out.imbue(std::locale::classic());out<<std::setprecision(17);
        const auto& s=project_.state();
        out<<"ARSONEDITOR 2 "<<project_.rate()<<' '<<s.revision<<' '<<assets_.size()<<' '<<s.clips.size()<<' '<<receipts_.size()<<'\n';
        for(const auto& [id,frames]:assets_)out<<id<<' '<<frames<<'\n';
        for(const auto& c:s.clips){
            out<<c.id<<' '<<c.start<<' '<<c.spans.size()<<'\n';
            for(const auto& span:c.spans){
                out<<span.source<<' '<<span.offset<<' '<<span.length<<' '<<span.gain<<' '<<span.ramps.size();
                for(const auto& ramp:span.ramps)out<<' '<<ramp.first<<' '<<ramp.last;
                out<<'\n';
            }
        }
        for(const auto& key:receipts_)out<<std::quoted(key)<<'\n';
        out.flush();out.close();if(!out)return fail("Cannot save project; prior manifest retained");
#if defined(_WIN32)
        if(!::MoveFileExW(tmp.c_str(),dest.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
            return fail("Cannot publish project; prior manifest retained");
#else
        std::error_code ec;fs::rename(tmp,dest,ec);if(ec)return fail("Cannot publish project; prior manifest retained");
#endif
        return true;
    }
    // Transactional reopen; invalid/missing sources never replace active
    // project or become fabricated silence.
    bool open(const fs::path& folder){
        error_.clear();
        std::error_code ec;
        const auto manifest=folder/"project.armix";
        const auto size=fs::file_size(manifest,ec);
        if(ec||size>16*1024*1024)return fail("Missing or oversized project manifest");
        std::ifstream in(manifest,std::ios::binary);in.imbue(std::locale::classic());
        std::string magic;unsigned version=0,rate=0;std::size_t count=0,clips=0;
        Snapshot s;
        if(!(in>>magic>>version>>rate>>s.revision>>count>>clips)||
           magic!="ARSONEDITOR"||(version!=1&&version!=2)||rate<8000||rate>384000||
           count>maxSpans||clips>maxSpans)return fail("Invalid project header");
        std::size_t receiptCount=0;
        if(version==2&&(!(in>>receiptCount)||receiptCount>maxSpans))return fail("Invalid receipt count");
        Project candidate(rate);std::map<Id,Frame> assets;Id highest=0;
        for(std::size_t i=0;i<count;++i){
            Id id=0;Frame frames=0;
            if(!(in>>id>>frames)||!id||id==std::numeric_limits<Id>::max()||
               !assets.emplace(id,frames).second)return fail("Invalid source identity");
            OwnedWav24Reader reader(mediaPath(folder,id));
            if(!reader.valid()||reader.frames()!=frames||reader.rate()!=rate||
               !candidate.registerAsset(id,frames,rate))return fail("Missing or invalid source media");
            highest=std::max(highest,id);
        }
        std::size_t total=0;s.clips.reserve(clips);
        for(std::size_t i=0;i<clips;++i){
            Clip c;std::size_t n=0;
            if(!(in>>c.id>>c.start>>n)||!n||n>maxSpans-total)return fail("Invalid clip");
            total+=n;c.spans.reserve(n);
            for(std::size_t j=0;j<n;++j){
                Span span;std::size_t ramps=0;
                if(!(in>>span.source>>span.offset>>span.length>>span.gain>>ramps)||ramps>maxRamps)
                    return fail("Invalid span");
                span.ramps.resize(ramps);
                for(auto& ramp:span.ramps)if(!(in>>ramp.first>>ramp.last))return fail("Invalid fade");
                c.spans.push_back(std::move(span));
            }
            s.clips.push_back(std::move(c));
        }
        std::set<std::string> receipts;
        for(std::size_t i=0;i<receiptCount;++i){
            std::string key;
            if(!(in>>std::quoted(key))||!validReceipt(fs::path(key))||!receipts.insert(key).second)
                return fail("Invalid take receipt");
        }
        in>>std::ws;
        if(!in.eof()||!candidate.restore(std::move(s)))return fail("Invalid timeline");
        root_=folder;project_=std::move(candidate);assets_=std::move(assets);receipts_=std::move(receipts);nextAsset_=highest+1;
        return true;
    }
    // Separate reader instances for each job, bounded open handles.
    class Reader final{
    public:
        explicit Reader(fs::path root):root_(std::move(root)){}
        bool operator()(Id id,Frame at,int n,float* l,float* r){
            if(!id)return false;
            if(id!=id_){
                reader_=std::make_unique<OwnedWav24Reader>(mediaPath(root_,id));id_=id;
            }
            return reader_&&reader_->read(at,n,l,r);
        }
    private:
        fs::path root_;Id id_{};std::unique_ptr<OwnedWav24Reader> reader_;
    };
    Reader reader()const{return Reader(root_);}
private:
    static bool validReceipt(const fs::path& p){
        if(p.is_absolute()||p.has_root_path())return false;
        auto it=p.begin();if(it==p.end()||*it++!="takes")return false;
        if(it==p.end())return false;
        const auto dir=(it++)->string();
        if(dir.rfind("Take-",0)!=0||it==p.end())return false;
        const auto name=(it++)->string();
        return it==p.end()&&name.size()>9&&name.rfind("Part-",0)==0&&name.ends_with(".wav")&&
            std::all_of(name.begin()+5,name.end()-4,[](char c){return c>='0'&&c<='9';});
    }
    static fs::path mediaPath(const fs::path& root,Id id){return root/"media"/(std::to_string(id)+".wav");}
    bool fail(const char* why){error_=why;return false;}
    Project project_;fs::path root_;std::map<Id,Frame> assets_;std::set<std::string> receipts_;Id nextAsset_{1};std::string error_;
};
// Shared frozen render; one pass yields actual peak/normalization target.
// Caller verifies revision before applying gain. Cancellation never mutates
// project or source; silence is distinguished from media error.
template<class Reader,class Cancel>
std::optional<double> peakGain(const Snapshot& s,Range range,double target,
                               Reader&& reader,Cancel&& cancel){
    if(!range.valid()||range.end>s.length()||!std::isfinite(target)||target<=0||target>1)return {};
    std::array<float,4096> l{},r{};double peak=0;
    for(Frame at=range.begin;at<range.end;){
        if(cancel())return {};
        const int n=static_cast<int>(std::min<Frame>(range.end-at,l.size()));
        if(!render(s,at,n,l.data(),r.data(),reader))return {};
        for(int i=0;i<n;++i)peak=std::max({peak,std::abs(double(l[i])),std::abs(double(r[i]))});
        at+=n;
    }
    if(cancel()||peak<=1e-12)return {};
    return std::min(1024.0,target/peak);
}
// Bounded exact viewport bins computed on worker from shared render.
// No full PCM copy, no guessed waveform, stale job cancellation.
template<class Reader,class Cancel>
std::optional<std::vector<StereoPeak>> viewportPeaks(const Snapshot& s,Range range,
    unsigned columns,Reader&& reader,Cancel&& cancel){
    if(!range.valid()||range.end>s.length()||!columns||columns>4096)return {};
    columns=static_cast<unsigned>(std::min<Frame>(columns,range.length()));
    std::vector<StereoPeak> bins(columns);
    std::array<float,4096> l{},r{};
    const Frame width=1+(range.length()-1)/columns;
    for(Frame at=range.begin;at<range.end;){
        if(cancel())return {};
        const int n=static_cast<int>(std::min<Frame>(range.end-at,l.size()));
        if(!render(s,at,n,l.data(),r.data(),reader))return {};
        for(int i=0;i<n;++i)bins[static_cast<std::size_t>((at+i-range.begin)/width)].add(l[i],r[i]);
        at+=n;
    }
    if(cancel())return {};
    return bins;
}
} // namespace armix::editor
