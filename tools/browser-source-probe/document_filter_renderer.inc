// SPDX-License-Identifier: AGPL-3.0-only
// Trusted bundled Rust scriptlets in the verified main world, and reversible CSS/procedural hides.
constexpr char documentRequest[]="armix.shields.document.request.v1";
constexpr char documentReply[]="armix.shields.document.reply.v1";
constexpr char documentRefresh[]="armix.shields.document.refresh.v1";
constexpr char documentGenericRequest[]="armix.shields.document.generic.request.v1";
constexpr char documentGenericReply[]="armix.shields.document.generic.reply.v1";
constexpr char earlyScriptletReceipt[]="armix.shields.early-scriptlet.receipt.v1";
constexpr char earlyScriptletSuspend[]="armix.shields.early-scriptlet.suspend.v1";
constexpr char documentStyleFactory[]=
#include "document_filter_style.inc"
;
class DocumentGenericHandler final:public CefV8Handler{
public:
    DocumentGenericHandler(CefRefPtr<CefFrame> f,std::string n,CefString u):frame_(f),nonce_(std::move(n)),url_(std::move(u)){}
    bool Execute(const CefString&,CefRefPtr<CefV8Value>,const CefV8ValueList& args,CefRefPtr<CefV8Value>& result,CefString&)override{
        result=CefV8Value::CreateBool(false);
        if(!frame_||!frame_->IsValid()||frame_->GetURL()!=url_||args.size()!=2)return true;
        auto message=CefProcessMessage::Create(documentGenericRequest);auto output=message->GetArgumentList();
        output->SetString(0,nonce_);output->SetString(1,url_);
        for(int k=0;k<2;++k){
            if(!args[k]||!args[k]->IsArray()||args[k]->GetArrayLength()>32)return true;
            auto list=CefListValue::Create();
            for(int i=0;i<args[k]->GetArrayLength();++i){
                auto item=args[k]->GetValue(i);if(!item||!item->IsString())return true;
                const auto token=item->GetStringValue();if(token.empty()||token.ToString().size()>128)return true;
                list->SetString(i,token);
            }
            output->SetList(k+2,list);
        }
        frame_->SendProcessMessage(PID_BROWSER,message);result=CefV8Value::CreateBool(true);return true;
    }
private:
    CefRefPtr<CefFrame> frame_;std::string nonce_;CefString url_;
    IMPLEMENT_REFCOUNTING(DocumentGenericHandler);
};
class DocumentFilterRenderApp final:public CefApp,public CefRenderProcessHandler{
public:
    CefRefPtr<CefRenderProcessHandler> GetRenderProcessHandler()override{return this;}
    void OnBrowserCreated(CefRefPtr<CefBrowser>,CefRefPtr<CefDictionaryValue> extra)override{
        earlyLaunch_=false;earlyDefault_=false;earlySuspended_=false;earlyExceptions_={};
        // Immutable per browser generation; set only by the browser creator and
        // never writable by page JavaScript. Policy edits use the existing reload/reopen path.
        if(extra&&extra->GetBool("armix-early-scriptlets")){
            const auto text=extra->GetString("armix-early-exceptions").ToString();
            earlyLaunch_=SiteExceptions::parseChecked(text,earlyExceptions_);
            earlyDefault_=extra->GetBool("armix-early-default");
        }
    }
    void OnContextCreated(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame> frame,CefRefPtr<CefV8Context> context)override{
        if(!frame||!frame->IsMain()||!context)return;
        const auto main=frame->GetV8Context();
        // Exact pinned CEF returns Blink's MainWorldScriptContext here.
        if(!main||!main->IsSame(context))return;
        const auto url=frame->GetURL().ToString();
        if(url.size()<=4096&&webUrl(url)){
            int outcome=int(Mail::EarlyScriptlet::launchOff);
            CefURLParts parts;
            if(earlyLaunch_&&CefParseURL(url,parts)&&earlyExceptions_.enabled(CefString(&parts.host).ToString(),earlyDefault_&&!earlySuspended_)){
                if(earlyBuffer_.empty())earlyBuffer_.resize(256*1024);
                const auto n=armix_ad_filter_early_scriptlets(url.data(),url.size(),earlyBuffer_.data(),earlyBuffer_.size());
                if(n==0)outcome=int(Mail::EarlyScriptlet::noRules);
                else if(n>0&&static_cast<std::size_t>(n)<=earlyBuffer_.size()&&context->Enter()){
                    CefRefPtr<CefV8Value> result;CefRefPtr<CefV8Exception> exception;
                    const auto ok=context->Eval(std::string(earlyBuffer_.data(),static_cast<std::size_t>(n)),url,0,result,exception);
                    context->Exit();outcome=int(ok?Mail::EarlyScriptlet::executed:Mail::EarlyScriptlet::failed);
                }else outcome=int(Mail::EarlyScriptlet::failed);
            }
            // Actual result only. No V8 native bridge exposed to scripts.
            auto message=CefProcessMessage::Create(earlyScriptletReceipt);auto args=message->GetArgumentList();
            args->SetString(0,url);args->SetInt(1,outcome);frame->SendProcessMessage(PID_BROWSER,message);
        }
        context_=context;style_=nullptr;request(frame);
    }
    void OnContextReleased(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,CefRefPtr<CefV8Context> context)override{
        if(context_&&context_->IsSame(context)){style_=nullptr;context_=nullptr;++nonce_;}
    }
    bool OnProcessMessageReceived(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame> frame,CefProcessId source,CefRefPtr<CefProcessMessage> message)override{
        if(source!=PID_BROWSER||!frame||!frame->IsMain())return false;
        const auto name=message->GetName();if(name==earlyScriptletSuspend){earlySuspended_=true;return true;}if(name!=documentRefresh&&name!=documentReply&&name!=documentGenericReply)return false;
        if(!context_||!context_->IsValid())return true;
        const auto current=frame->GetV8Context();if(!current||!context_->IsSame(current))return true;
        const auto args=message->GetArgumentList();
        if(name==documentRefresh){if(args->GetSize()!=1||args->GetType(0)!=VTYPE_BOOL)return true;if(args->GetBool(0))request(frame);else{++nonce_;apply(frame,nullptr);}return true;}
        if(args->GetSize()<3||args->GetType(0)!=VTYPE_STRING||args->GetType(1)!=VTYPE_STRING||args->GetType(2)!=VTYPE_LIST||args->GetString(0).ToString()!=std::to_string(nonce_)||args->GetString(1)!=frame->GetURL())return true;
        if(name==documentGenericReply&&args->GetSize()==3)apply(frame,args->GetList(2),nullptr,false,true);
        else if(name==documentReply&&args->GetSize()==5&&args->GetType(3)==VTYPE_BOOL&&args->GetType(4)==VTYPE_LIST)apply(frame,args->GetList(2),args->GetList(4),args->GetBool(3));
        return true;
    }
private:
    void request(CefRefPtr<CefFrame> frame){
        apply(frame,nullptr);++nonce_;
        const auto url=frame->GetURL();if(url.length()>4096||!webUrl(url.ToString()))return;
        auto message=CefProcessMessage::Create(documentRequest);auto args=message->GetArgumentList();
        args->SetString(0,std::to_string(nonce_));args->SetString(1,url);frame->SendProcessMessage(PID_BROWSER,message);
    }
    static CefRefPtr<CefV8Value> array(CefRefPtr<CefListValue> list,std::size_t limit,std::size_t length){
        auto values=CefV8Value::CreateArray(0);
        if(list)for(std::size_t i=0,count=0;i<std::min(list->GetSize(),limit);++i){
            if(list->GetType(i)!=VTYPE_STRING)continue;auto item=list->GetString(i);
            if(item.length()<=length)values->SetValue(static_cast<int>(count++),CefV8Value::CreateString(item));
        }
        return values;
    }
    void apply(CefRefPtr<CefFrame> frame,CefRefPtr<CefListValue> selectors,CefRefPtr<CefListValue> procedural=nullptr,bool generic=false,bool append=false){
        if((!selectors||append)&&!style_)return;
        if(!context_||!context_->Enter())return;
        if(!style_){CefRefPtr<CefV8Exception> exception;CefRefPtr<CefV8Value> factory;
            if(context_->Eval(documentStyleFactory,"",0,factory,exception)&&factory&&factory->IsFunction()){
                auto result=factory->ExecuteFunction(nullptr,{});if(result&&result->IsFunction())style_=result;
            }
        }
        if(style_){
            auto config=CefV8Value::CreateNull();auto callback=CefV8Value::CreateNull();
            if(selectors&&!append){
                config=CefV8Value::CreateObject(nullptr,nullptr);
                config->SetValue("generic",CefV8Value::CreateBool(generic),V8_PROPERTY_ATTRIBUTE_NONE);
                config->SetValue("procedural",array(procedural,32,4096),V8_PROPERTY_ATTRIBUTE_NONE);
                if(generic)callback=CefV8Value::CreateFunction("armixGenericCosmetics",new DocumentGenericHandler(frame,std::to_string(nonce_),frame->GetURL()));
            }
            style_->ExecuteFunction(nullptr,{CefV8Value::CreateString(frame->GetURL()),array(selectors,128,1024),config,callback,CefV8Value::CreateBool(append)});
        }
        context_->Exit();
    }
    bool earlyLaunch_{},earlyDefault_{},earlySuspended_{};SiteExceptions earlyExceptions_;std::vector<char> earlyBuffer_;
    CefRefPtr<CefV8Context> context_;CefRefPtr<CefV8Value> style_;std::uint64_t nonce_{};
    IMPLEMENT_REFCOUNTING(DocumentFilterRenderApp);
};
