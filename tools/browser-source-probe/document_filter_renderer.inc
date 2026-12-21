// SPDX-License-Identifier: AGPL-3.0-only
// Included inside the broker's private namespace. Only CSS is admitted here;
// upstream scriptlets and procedural filters require a separate renderer policy.
constexpr char documentRequest[]="armix.shields.document.request.v1";
constexpr char documentReply[]="armix.shields.document.reply.v1";
constexpr char documentRefresh[]="armix.shields.document.refresh.v1";
constexpr char documentStyleFactory[]=
#include "document_filter_style.inc"
;
class DocumentFilterRenderApp final:public CefApp,public CefRenderProcessHandler{
public:
    CefRefPtr<CefRenderProcessHandler> GetRenderProcessHandler()override{return this;}
    void OnContextCreated(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame> frame,
                          CefRefPtr<CefV8Context> context)override{
        if(!frame||!frame->IsMain())return;
        context_=context;
        style_=nullptr;
        request(frame);
    }
    void OnContextReleased(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,
                           CefRefPtr<CefV8Context> context)override{
        if(context_&&context_->IsSame(context)){style_=nullptr;context_=nullptr;++nonce_;}
    }
    bool OnProcessMessageReceived(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame> frame,
                                  CefProcessId source,CefRefPtr<CefProcessMessage> message)override{
        if(source!=PID_BROWSER||!frame||!frame->IsMain())return false;
        const auto name=message->GetName();
        if(name!=documentRefresh&&name!=documentReply)return false;
        if(!context_||!context_->IsValid())return true;
        const auto current=frame->GetV8Context();
        if(!current||!context_->IsSame(current))return true;
        const auto args=message->GetArgumentList();
        if(name==documentRefresh){
            if(args->GetSize()!=1||args->GetType(0)!=VTYPE_BOOL)return true;
            if(args->GetBool(0))request(frame);
            else{++nonce_;apply(frame,nullptr);}
            return true;
        }
        if(args->GetSize()==3&&args->GetType(0)==VTYPE_STRING&&
           args->GetType(1)==VTYPE_STRING&&args->GetType(2)==VTYPE_LIST&&
           args->GetString(0).ToString()==std::to_string(nonce_)&&
           args->GetString(1)==frame->GetURL())apply(frame,args->GetList(2));
        return true;
    }
private:
    void request(CefRefPtr<CefFrame> frame){
        ++nonce_;
        const auto url=frame->GetURL();
        if(url.length()>4096||!webUrl(url.ToString()))return;
        auto message=CefProcessMessage::Create(documentRequest);
        auto args=message->GetArgumentList();
        args->SetString(0,std::to_string(nonce_));
        args->SetString(1,url);
        frame->SendProcessMessage(PID_BROWSER,message);
    }
    void apply(CefRefPtr<CefFrame> frame,CefRefPtr<CefListValue> selectors){
        if(!selectors&&!style_)return;
        if(!context_->Enter())return;
        if(!style_){
            CefRefPtr<CefV8Exception> exception;
            CefRefPtr<CefV8Value> factory;
            if(context_->Eval(documentStyleFactory,"",0,factory,exception)&&factory&&factory->IsFunction()){
                auto result=factory->ExecuteFunction(nullptr,{});
                if(result&&result->IsFunction())style_=result;
            }
        }
        if(style_){
            auto values=CefV8Value::CreateArray(0);
            if(selectors)for(std::size_t i=0,count=0;i<std::min<std::size_t>(selectors->GetSize(),128);++i){
                if(selectors->GetType(i)!=VTYPE_STRING)continue;
                auto item=selectors->GetString(i);
                if(item.length()<=1024)values->SetValue(static_cast<int>(count++),CefV8Value::CreateString(item));
            }
            style_->ExecuteFunction(nullptr,{CefV8Value::CreateString(frame->GetURL()),values});
        }
        context_->Exit();
    }
    CefRefPtr<CefV8Context> context_;
    CefRefPtr<CefV8Value> style_;
    std::uint64_t nonce_{};
    IMPLEMENT_REFCOUNTING(DocumentFilterRenderApp);
};
