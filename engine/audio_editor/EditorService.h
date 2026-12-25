// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "PreviewTransport.h"
#include "RecorderService.h"
#include <condition_variable>
#include <deque>
#include <functional>

namespace armix::editor {
enum class EditorOp{create,open,importAudio,save,split,cut,copy,paste,erase,join,trim,move,silence,gain,fadeIn,fadeOut,normalize,undo,redo,play,exportAudio,viewport};
struct EditorCommand{
    EditorOp op{};std::uint64_t id{};Range range{};Frame at{};Id clip{};
    double value{1};bool ripple{true},loop{};
    unsigned columns{};fs::path path;std::uint64_t previewTicket{};
};
struct ExistingRecordState{
    std::uint64_t viewSequence{},intentSerial{};
    bool configured{},requested{};
    RecorderControlState recorder;
};
struct EditorView{
    std::uint64_t sequence{},ack{};bool ok{},dirty{};
    unsigned rate{};Snapshot timeline;bool canUndo{},canRedo{},canPaste{};
    fs::path folder;std::string message;
    struct Wave{std::uint64_t revision{};Range range{};unsigned columns{};std::vector<StereoPeak> bins;};
    std::shared_ptr<const Wave> wave,overview;
};
// One project owner, independent from capture and read-ahead workers.
// GUI receives immutable snapshots only on changes. No GUI/driver calls
// from this worker; transport commands remain independent of file jobs.
class EditorService final{
public:
    using Cancel=std::function<bool()>;
    using Decoder=std::function<bool(ProjectStore&,const fs::path&,const Cancel&)>;
    EditorService(RecorderService& recorder,PreviewTransport& preview,fs::path root,
                  unsigned rate=48000,Decoder decoder={})
        :recorder_(recorder),preview_(preview),defaultRoot_(std::move(root)),
         store_(rate),decoder_(std::move(decoder)),worker_([this]{run();}){}
    ~EditorService(){
        {std::lock_guard lock(mutex_);quit_.store(true);desiredCapture_=false;recorder_.stop();}
        wake_.notify_one();if(worker_.joinable())worker_.join();
        preview_.stop();
    }
    EditorService(const EditorService&)=delete;
    EditorService& operator=(const EditorService&)=delete;
    bool submit(EditorCommand cmd){
        std::lock_guard lock(mutex_);
        if(quit_.load())return false;
        if(cmd.op==EditorOp::viewport){
            viewport_=std::move(cmd);viewTicket_.fetch_add(1);
        }else{
            if(commands_.size()>=128)return false;
            if(cmd.op==EditorOp::play)cmd.previewTicket=++previewTicket_;
            if(cmd.op==EditorOp::create||cmd.op==EditorOp::open)++projectSwitches_;
            commands_.push_back(std::move(cmd));viewTicket_.fetch_add(1);
        }
        wake_.notify_one();return true;
    }
    void record(){
        std::lock_guard lock(mutex_);
        if(quit_.load())return;
        if(desiredCapture_){
            ++captureIntentSerial_;
            if(existingRecord_){existingRecord_.reset();captureChanged_=true;wake_.notify_one();}
            return;
        }
        ++captureIntentSerial_;existingRecord_.reset();desiredCapture_=true;captureChanged_=true;viewTicket_.fetch_add(1);wake_.notify_one();
    }
    void pause(){
        std::lock_guard lock(mutex_);++captureIntentSerial_;existingRecord_.reset();desiredCapture_=false;captureChanged_=false;recorder_.pause();wake_.notify_one();
    }
    void stopCapture(){
        std::lock_guard lock(mutex_);++captureIntentSerial_;existingRecord_.reset();desiredCapture_=false;captureChanged_=false;recorder_.stop();wake_.notify_one();
    }
    // Explicit remote start on an already accepted project; no chooser or auto-create.
    ExistingRecordState existingRecordState()const{
        std::lock_guard lock(mutex_);
        return {published_?published_->sequence:0,captureIntentSerial_,
                published_&&!published_->folder.empty()&&!projectSwitches_,desiredCapture_,recorder_.controlState()};
    }
    std::uint64_t recordExisting(std::uint64_t expectedViewSequence,std::uint64_t expectedIntent){
        std::lock_guard lock(mutex_);
        const auto state=recorder_.controlState();
        if(quit_.load()||desiredCapture_||!published_||published_->folder.empty()||projectSwitches_||
           published_->sequence!=expectedViewSequence||captureIntentSerial_!=expectedIntent||
           state.desired!=CaptureIntent::stopped||
           (state.phase!=CapturePhase::ready&&state.phase!=CapturePhase::error))return 0;
        ++captureIntentSerial_;existingRecord_=ExistingRecord{published_->folder,captureIntentSerial_};
        desiredCapture_=true;captureChanged_=true;viewTicket_.fetch_add(1);wake_.notify_one();
        return captureIntentSerial_;
    }
    std::uint64_t stopExisting(std::uint64_t expectedIntent,std::uint64_t expectedSession){
        std::lock_guard lock(mutex_);
        const auto state=recorder_.controlState();
        if(quit_.load()||captureIntentSerial_!=expectedIntent||!expectedSession||
           state.session!=expectedSession||state.desired==CaptureIntent::stopped)return 0;
        ++captureIntentSerial_;existingRecord_.reset();desiredCapture_=false;captureChanged_=false;
        recorder_.stop();wake_.notify_one();return captureIntentSerial_;
    }
    // Revoke only the exact remote start still owning capture. Local intent wins.
    bool cancelExisting(std::uint64_t expectedIntent){
        std::lock_guard lock(mutex_);
        if(!expectedIntent||captureIntentSerial_!=expectedIntent)return false;
        ++captureIntentSerial_;existingRecord_.reset();desiredCapture_=false;captureChanged_=false;
        recorder_.stop();wake_.notify_one();return true;
    }
    void stopPreview(){std::lock_guard lock(mutex_);++previewTicket_;preview_.stop();}
    bool captureRequested()const{std::lock_guard lock(mutex_);return desiredCapture_;}
    void cancelJob(){jobTicket_.fetch_add(1);}
    std::shared_ptr<const EditorView> view()const{
        std::lock_guard lock(mutex_);return published_;
    }
private:
    struct ExistingRecord{fs::path folder;std::uint64_t intent;};
    bool ensureProject(){
        if(!store_.root().empty())return true;
        std::error_code ec;fs::create_directories(defaultRoot_,ec);if(ec)return false;
        const auto stamp=std::chrono::system_clock::now().time_since_epoch().count();
        for(unsigned i=0;i<128;++i){
            const auto folder=defaultRoot_/("Session-"+std::to_string(stamp)+"-"+std::to_string(i));
            const bool exists=fs::exists(folder,ec);if(ec)return false;
            if(!exists)return store_.create(folder);
        }
        return false;
    }
    void publish(std::uint64_t ack,bool ok,std::string message){
        auto v=std::make_shared<EditorView>();v->sequence=++sequence_;v->ack=ack;v->ok=ok;
        v->rate=store_.project().rate();v->timeline=store_.project().state();v->dirty=dirty_;
        v->canUndo=store_.project().canUndo();v->canRedo=store_.project().canRedo();
        v->canPaste=store_.project().clipboard().length>0;v->folder=store_.root();v->message=std::move(message);
        if(wave_&&wave_->revision==v->timeline.revision)v->wave=wave_;
        if(overview_&&overview_->revision==v->timeline.revision)v->overview=overview_;
        std::lock_guard lock(mutex_);published_=std::move(v);
    }
    bool persist(){
        if(store_.save()){dirty_=false;return true;}
        dirty_=true;return false;
    }
    void admitTakes(){
        auto takes=recorder_.takeCompleted();
        for(const auto& take:takes){
            // Recording root is project/takes; project switch must not
            // misroute a completed recording into the newly opened session.
            const auto owner=take.file.parent_path().parent_path().parent_path();
            if(owner==store_.root()){
                if(store_.admitTake(take.file)){
                    dirty_=true;persist();wave_.reset();
                    publish(0,!dirty_,dirty_?"Take retained; project save failed":"Take added");
                }else publish(0,false,"Take retained at "+take.file.string()+": "+store_.error());
            }else{
                ProjectStore other(store_.project().rate());
                if(!other.open(owner)||!other.admitTake(take.file)||!other.save())
                    publish(0,false,"Take retained at "+take.file.string()+"; reopen original project to import");
            }
        }
    }
    bool exportFile(const EditorCommand& c,const Cancel& cancel){
        if(c.path.empty()||!c.range.valid())return false;
        std::error_code ec;if(fs::exists(c.path,ec)||ec)return false;
        auto folder=c.path;folder+=".armix-export";
        if(!fs::create_directory(folder,ec)||ec)return false;
        const auto tmp=folder/"audio.wav";
        bool ok=false;
        {
            std::ofstream out(tmp,std::ios::binary);Wav24Writer writer(out,store_.project().rate());
            auto reader=store_.reader();
            ok=exportSelection(store_.project().state(),c.range,writer,reader,cancel);
            out.close();ok=ok&&bool(out);
        }
        if(ok){
            fs::create_hard_link(tmp,c.path,ec);
            if(ec){
#if defined(_WIN32)
                ok=::MoveFileW(tmp.c_str(),c.path.c_str())!=0;
#else
                ok=false;
#endif
            }
        }
        ec.clear();fs::remove(tmp,ec);ec.clear();fs::remove(folder,ec);
        return ok;
    }
    void execute(const EditorCommand& c){
        auto& p=store_.project();const auto before=p.state().revision;
        const auto ticket=jobTicket_.load();
        const Cancel cancel=[&]{return quit_.load()||jobTicket_.load()!=ticket;};
        bool ok=false;std::string msg;
        switch(c.op){
        case EditorOp::create:
        case EditorOp::open:{
            if(dirty_&&!persist()){msg="Save current project first";break;}
            ProjectStore next(p.rate());
            ok=c.op==EditorOp::create?next.create(c.path):next.open(c.path);
            if(ok){
                preview_.stop();store_=std::move(next);wave_.reset();overview_.reset();dirty_=false;
                if(c.op==EditorOp::open){
                    const auto revision=store_.project().state().revision;
                    const bool recovered=store_.recoverSealed(cancel,!capturePoll_);
                    if(revision!=store_.project().state().revision){dirty_=true;persist();}
                    if(!recovered||dirty_)msg="Project opened; some takes retained for recovery";
                    else if(revision!=store_.project().state().revision)msg="Project opened; recovered recording";
                }
            }
            else msg=next.error();
            publish(c.id,ok,msg.empty()?"Project opened":msg);return;
        }
        case EditorOp::importAudio:
            if(ensureProject())ok=decoder_?decoder_(store_,c.path,cancel):store_.adopt(c.path,false);
            break;
        case EditorOp::save:ok=persist();break;
        case EditorOp::split:ok=p.split(c.at);break;
        case EditorOp::cut:ok=p.cut(c.range,c.ripple);break;
        case EditorOp::copy:ok=p.copy(c.range);break;
        case EditorOp::paste:ok=p.paste(c.at,c.ripple,!c.ripple&&c.range.valid()?std::optional<Range>{c.range}:std::nullopt);break;
        case EditorOp::erase:ok=p.erase(c.range,c.ripple);break;
        case EditorOp::join:ok=p.join(c.range);break;
        case EditorOp::trim:ok=p.trim(c.clip,c.range);break;
        case EditorOp::move:ok=p.move(c.clip,c.at);break;
        case EditorOp::silence:ok=p.silence(c.range);break;
        case EditorOp::gain:ok=p.gain(c.range,c.value);break;
        case EditorOp::fadeIn:ok=p.fade(c.range,true);break;
        case EditorOp::fadeOut:ok=p.fade(c.range,false);break;
        case EditorOp::normalize:{
            auto reader=store_.reader();const auto frozen=p.state();
            const auto gain=peakGain(frozen,c.range,c.value,reader,cancel);
            ok=gain&&p.gain(c.range,*gain,frozen.revision);break;
        }
        case EditorOp::undo:ok=p.undo();break;
        case EditorOp::redo:ok=p.redo();break;
        case EditorOp::play:{
            // Check and apply under the same short control lock as Stop.
            // A file job must never resurrect an already cancelled Play.
            std::lock_guard lock(mutex_);
            if(c.previewTicket!=previewTicket_){ok=true;msg="Audition superseded";break;}
            ok=c.range.valid()&&c.range.end<=p.state().length();
            if(ok)preview_.play(store_.root(),p.state(),p.rate(),c.range,c.loop);
            break;
        }
        case EditorOp::exportAudio:ok=exportFile(c,cancel);break;
        case EditorOp::viewport:return;
        }
        if(p.state().revision!=before){
            dirty_=true;wave_.reset();
            // Active audition uses the frozen prior edit until explicit Play.
            // Stop it rather than letting a changed selection sound stale.
            preview_.stop();if(!persist())msg="Edit retained in memory; project save failed";
        }
        if(!ok&&msg.empty())msg=store_.error().empty()?"Operation unavailable for this selection or file":store_.error();
        if(ok&&msg.empty())msg="Ready";
        publish(c.id,ok,std::move(msg));
    }
    void renderViewport(const EditorCommand& c,std::uint64_t ticket){
        const auto& s=store_.project().state();
        const auto cancelled=[&]{return quit_.load()||viewTicket_.load()!=ticket;};
        const auto build=[&](Range range,unsigned columns)->std::shared_ptr<const EditorView::Wave>{
            auto reader=store_.reader();
            auto peaks=viewportPeaks(s,range,columns,reader,cancelled);
            if(!peaks||cancelled())return {};
            auto w=std::make_shared<EditorView::Wave>();
            w->revision=s.revision;w->range=range;w->columns=columns;w->bins=std::move(*peaks);
            return w;
        };
        if(!wave_||wave_->revision!=s.revision||wave_->range.begin!=c.range.begin||
           wave_->range.end!=c.range.end||wave_->columns!=c.columns){
            auto w=build(c.range,c.columns);if(!w)return;
            wave_=std::move(w);
            if(c.range.begin==0&&c.range.end==s.length())overview_=wave_;
            publish(c.id,true,"Ready");
        }
        if(s.length()>0&&(!overview_||overview_->revision!=s.revision)){
            auto w=build({0,s.length()},512);
            if(w){overview_=std::move(w);publish(c.id,true,"Ready");}
        }
    }
    // Lazy editor startup (not mixer startup): reopen the most recently
    // saved automatically created session and reconcile sealed take receipts.
    // No scan of unrelated user folders, no file work on the GUI thread.
    void restoreRecent(){
        std::error_code ec;
        if(!fs::is_directory(defaultRoot_,ec))return;
        fs::path newest;fs::file_time_type stamp{};
        for(fs::directory_iterator it(defaultRoot_,ec),end;!ec&&it!=end;it.increment(ec)){
            if(quit_.load())return;
            if(it->is_symlink(ec)||!it->is_directory(ec))continue;
            if(it->path().filename().string().rfind("Session-",0)!=0)continue;
            std::error_code entryError;
            const auto time=fs::last_write_time(it->path()/"project.armix",entryError);
            if(!entryError&&(newest.empty()||time>stamp)){newest=it->path();stamp=time;}
        }
        if(newest.empty()||quit_.load())return;
        ProjectStore next(store_.project().rate());
        if(!next.open(newest)){publish(0,false,"Last session retained; open manually");return;}
        store_=std::move(next);
        const auto before=store_.project().state().revision;
        const bool ok=store_.recoverSealed([&]{return quit_.load();},true);
        if(before!=store_.project().state().revision){dirty_=true;persist();}
        publish(0,ok&&!dirty_,!ok||dirty_?"Session restored; some takes retained for recovery":
            before!=store_.project().state().revision?"Recovered recording":"Last session restored");
    }
    void run(){
        publish(0,true,"Ready");
        restoreRecent();
        while(!quit_.load()){
            bool capture=false;std::optional<ExistingRecord> existing;std::uint64_t intent=0;std::optional<EditorCommand> cmd,viewport;std::uint64_t ticket=0;
            {
                std::unique_lock lock(mutex_);
                const auto pending=[&]{return quit_.load()||captureChanged_||!commands_.empty()||viewport_.has_value();};
                if(capturePoll_)wake_.wait_for(lock,std::chrono::milliseconds(100),pending);
                else wake_.wait(lock,pending);
                if(quit_.load())break;
                capture=captureChanged_;captureChanged_=false;existing=existingRecord_;intent=captureIntentSerial_;
                if(!commands_.empty()){cmd=std::move(commands_.front());commands_.pop_front();}
                else if(viewport_){viewport=std::move(viewport_);viewport_.reset();ticket=viewTicket_.load();}
            }
            admitTakes();
            if(capture){
                const bool ok=existing?store_.root()==existing->folder:ensureProject();
                bool failed=false;
                {std::lock_guard lock(mutex_);
                    // A later local REC/Pause/Stop or project switch supersedes queued remote intent.
                    if(intent==captureIntentSerial_&&desiredCapture_){
                        if(ok&&(!existing||(!projectSwitches_&&existing->intent==intent))&&
                           recorder_.record(store_.root()/"takes"))capturePoll_=true;
                        else{desiredCapture_=false;failed=true;}
                        existingRecord_.reset();
                    }}
                if(failed)publish(0,false,existing?"Recording project changed":"Cannot create recording project");
            }
            if(cmd){
                execute(*cmd);
                if(cmd->op==EditorOp::create||cmd->op==EditorOp::open){
                    std::lock_guard lock(mutex_);--projectSwitches_;
                }
            }
            else if(viewport)renderViewport(*viewport,ticket);
            if(capturePoll_){
                const auto captureState=recorder_.snapshot();
                if(captureState.desired==CaptureIntent::stopped&&
                   (captureState.phase==CapturePhase::ready||captureState.phase==CapturePhase::error)){
                    admitTakes(); // final receipt precedes published Ready
                    capturePoll_=false;
                    std::lock_guard lock(mutex_);if(!captureChanged_)desiredCapture_=false;
                }
            }
        }
        if(dirty_)persist(); // sealed originals always remain even if shutdown interrupts adoption
    }
    RecorderService& recorder_;PreviewTransport& preview_;fs::path defaultRoot_;
    ProjectStore store_;Decoder decoder_;
    mutable std::mutex mutex_;std::condition_variable wake_;std::deque<EditorCommand> commands_;
    std::optional<EditorCommand> viewport_;
    std::shared_ptr<const EditorView> published_;std::shared_ptr<const EditorView::Wave> wave_,overview_;
    std::atomic<bool> quit_{false};std::atomic<std::uint64_t> viewTicket_{0},jobTicket_{0};
    bool desiredCapture_{},captureChanged_{},dirty_{},capturePoll_{};
    std::optional<ExistingRecord> existingRecord_;
    std::uint64_t sequence_{},previewTicket_{},captureIntentSerial_{};
    unsigned projectSwitches_{};std::thread worker_;
};
} // namespace armix::editor
