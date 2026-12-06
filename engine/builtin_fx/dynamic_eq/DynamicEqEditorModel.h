// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "DynamicEqViewModel.h"
#include "DynamicEqResponse.h"

namespace armix::builtin_fx::dynamic_eq {
// Only one serialized editor/control owner may write to Session. Accepted
// readback owns the actual curve; pending values are visibly draft gestures.
class EditorModel final {
    struct Draft {std::uint64_t revision=0;};
public:
    enum class Param {frequency,gain,q,range,threshold,attack,release};
    using Program=std::array<Band,bandCount>;
    explicit EditorModel(Session& s) noexcept:session_(s){}
    void open() noexcept {
        if(open_)return;
        Session::Readback stale;session_.readLatest(stale);
        session_.setTelemetryEnabled(true);session_.setAnalyzerEnabled(true);open_=true;
    }
    void close() noexcept {
        if(!open_)return;
        // Audition is temporary. Closing the window must not leave the live
        // channel isolated or in difference mode, even with a full queue.
        inGesture_=false;
        auto monitor=session_.desired().monitor;
        if(monitor.solo>=0||monitor.delta){
            monitor.solo=-1;monitor.delta=false;session_.submitMonitor(monitor,&monitorTicket_);
        }
        session_.flush();session_.setAnalyzerEnabled(false);
        session_.setTelemetryEnabled(false);open_=false;
    }
    ~EditorModel(){close();}
    EditorModel(const EditorModel&)=delete;
    EditorModel& operator=(const EditorModel&)=delete;
    bool refresh() noexcept {
        session_.flush();
        const bool changed=session_.readLatest(view_.accepted);
        if(changed){
            for(std::size_t i=0;i<bandCount;++i)
                if(drafts_[i].revision&&view_.accepted.accepted[i]>=drafts_[i].revision)drafts_[i].revision=0;
            if(fxTicket_&&view_.accepted.fxRevision>=fxTicket_)fxTicket_=0;
            if(monitorTicket_&&view_.accepted.monitorRevision>=monitorTicket_)monitorTicket_=0;
        }
        return changed;
    }
    const Snapshot& snapshot() const noexcept {return view_.accepted.state;}
    bool ready() const noexcept {return Core::validRate(session_.rate());}
    double rate() const noexcept {return session_.rate();}
    Band band(std::size_t i) const noexcept {
        if(i>=bandCount)return {};
        return session_.desired().bands[i];
    }
    bool pending(std::size_t i) const noexcept {return i<bandCount&&drafts_[i].revision;}
    int selected() const noexcept {return view_.selected;}
    bool details() const noexcept {return view_.detailsOpen;}
    void select(int i) noexcept {view_.select(i);}
    void toggleDetails() noexcept {if(selected()>=0)view_.detailsOpen=!view_.detailsOpen;}
    int add(double hz,double db) noexcept {
        if(!ready())return -1;
        for(std::size_t i=0;i<bandCount;++i)if(!band(i).present){
            Band b;b.present=b.enabled=true;b.frequency=clamp(Param::frequency,hz);b.gain=clamp(Param::gain,db);
            if(!write(i,b))return -1;
            select(static_cast<int>(i));return selected();
        }
        return -1;
    }
    bool remove() noexcept {
        if(selected()<0)return false;
        const bool ok=write(index(),Band{});if(ok){auto v=monitor();if(v.solo==selected()){v.solo=-1;setMonitor(v);}select(-1);}return ok;
    }
    bool toggleBand() noexcept {
        return edit([](Band& b){b.enabled=!b.enabled;});
    }
    bool toggleDynamics() noexcept {
        return edit([](Band& b){if(gainShape(b.shape))b.dynamicsEnabled=!b.dynamicsEnabled;});
    }
    bool shape(Shape v) noexcept {return edit([v](Band& b){b.shape=v;});}
    bool detector(Detector v) noexcept {return edit([v](Band& b){b.detector=v;});}
    bool set(Param p,double value) noexcept {
        if(!std::isfinite(value))return false;
        return edit([&](Band& b){
            value=clamp(p,value);
            switch(p){case Param::frequency:b.frequency=value;break;case Param::gain:b.gain=value;break;
            case Param::q:b.q=value;break;case Param::range:b.range=value;break;case Param::threshold:b.threshold=value;break;
            case Param::attack:b.attackMs=value;break;case Param::release:b.releaseMs=value;break;}
        });
    }
    bool move(double hz,double db) noexcept {
        if(!std::isfinite(hz)||!std::isfinite(db))return false;
        return edit([&](Band& b){b.frequency=clamp(Param::frequency,hz);if(gainShape(b.shape))b.gain=clamp(Param::gain,db);});
    }
    // One-shot calibration from accepted detector power; silence never changes threshold.
    bool calibrate() noexcept {
        if(selected()<0)return false;
        const auto& b=snapshot().bands[index()];
        if(!b.settings.enabled||!b.settings.dynamicsEnabled||b.detectorPower<1.e-8)return false;
        return set(Param::threshold,10.*std::log10(b.detectorPower)-6.);
    }
    bool fxEnabled() const noexcept {return session_.desired().enabled;}
    void toggleFx() noexcept {
        if(!ready())return;
        session_.submitFxEnabled(!fxEnabled(),&fxTicket_);
    }
    MonitorSettings monitor() const noexcept {return session_.desired().monitor;}
    bool setMonitor(const MonitorSettings& v) noexcept {
        if(!ready()||!session_.submitMonitor(v,&monitorTicket_))return false;
        return true;
    }
    void toggleDelta() noexcept {auto v=monitor();v.delta=!v.delta;setMonitor(v);}
    void toggleSolo() noexcept {
        if(selected()<0||!band(index()).present)return;
        auto v=monitor();v.solo=v.solo==selected()?-1:selected();setMonitor(v);
    }
    void setAmount(double v) noexcept {auto a=monitor();a.amount=std::clamp(v,0.,2.);setMonitor(a);}
    void setOutput(double v) noexcept {auto a=monitor();a.outputDb=std::clamp(v,-18.,18.);setMonitor(a);}
    void loadProgram(const Program& p) noexcept {if(ready()){pushUndo(program());restore(p);}}
    Program program() const noexcept {
        Program p;for(std::size_t i=0;i<bandCount;++i)p[i]=band(i);return p;
    }
    void beginGesture() noexcept {if(!inGesture_){pushUndo(program());inGesture_=true;}}
    void endGesture() noexcept {inGesture_=false;session_.flush();}
    void undo() noexcept {
        if(!ready()||!undoCount_)return;
        push(redo_,redoCount_,program());restore(undo_[--undoCount_]);
    }
    void redo() noexcept {
        if(!ready()||!redoCount_)return;
        push(undo_,undoCount_,program());restore(redo_[--redoCount_]);
    }
    void copyToOther() noexcept {ab_[1-abIndex_]=program();}
    void swapAB() noexcept {
        if(!ready())return;
        pushUndo(program());ab_[abIndex_]=program();abIndex_=1-abIndex_;restore(ab_[abIndex_]);
    }
    int abIndex() const noexcept {return abIndex_;}
    bool readSpectrum(SpectrumFrame& f) noexcept {return session_.readSpectrum(f);}
    void setSpectrumEnabled(bool v) noexcept {session_.setSpectrumEnabled(v);}
    bool readMeter(MeterFrame& f) noexcept {return session_.readMeter(f);}
    static double clamp(Param p,double v) noexcept {
        switch(p){case Param::frequency:return std::clamp(v,10.,24000.);
        case Param::gain:case Param::range:return std::clamp(v,-18.,18.);
        case Param::q:return std::clamp(v,.2,20.);case Param::threshold:return std::clamp(v,-80.,0.);
        case Param::attack:return std::clamp(v,.1,200.);case Param::release:return std::clamp(v,5.,2000.);}
        return v;
    }
private:
    template<class Fn>bool edit(Fn fn) noexcept {
        if(!ready()||selected()<0)return false;
        auto b=band(index());if(!b.present)return false;
        fn(b);return write(index(),b);
    }
    bool write(std::size_t i,const Band& b) noexcept {
        if(!ready()||i>=bandCount)return false;
        // Do not copy all 24 bands on every drag event; one history entry
        // is captured at gesture start.
        Program previous{};if(!inGesture_)previous=program();std::uint64_t rev=0;
        if(!session_.submitBand(i,b,&rev))return false;
        if(!inGesture_)pushUndo(previous);
        drafts_[i]={rev};return true;
    }
    static void push(std::array<Program,32>& a,std::size_t& n,const Program& p) noexcept {
        if(n==a.size()){std::move(a.begin()+1,a.end(),a.begin());--n;}
        a[n++]=p;
    }
    void pushUndo(const Program& p) noexcept {push(undo_,undoCount_,p);redoCount_=0;}
    void restore(const Program& p) noexcept {
        for(std::size_t i=0;i<bandCount;++i){
            std::uint64_t rev=0;if(session_.submitBand(i,p[i],&rev))drafts_[i]={rev};
        }
        auto v=monitor();if(v.solo>=0&&!p[static_cast<std::size_t>(v.solo)].present){v.solo=-1;setMonitor(v);}
        if(selected()>=0&&!band(index()).present)select(-1);
        session_.flush();
    }
    std::size_t index() const noexcept {return static_cast<std::size_t>(selected());}
    Session& session_;
    ViewModel view_{};
    std::array<Draft,bandCount> drafts_{};
    std::uint64_t fxTicket_=0,monitorTicket_=0;
    bool open_=false,inGesture_=false;
    std::array<Program,32> undo_{},redo_{};
    std::size_t undoCount_=0,redoCount_=0;
    std::array<Program,2> ab_{};
    int abIndex_=0;
};
} // namespace armix::builtin_fx::dynamic_eq
