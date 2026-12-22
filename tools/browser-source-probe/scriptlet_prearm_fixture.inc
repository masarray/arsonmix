// SPDX-License-Identifier: AGPL-3.0-only
// Native document-start qualification, unavailable in production builds.
class ScriptletPrearmFixture final {
public:
    static bool isFixture(const std::string& url) {
        CefURLParts p;
        if(!CefParseURL(url,p)||CefString(&p.scheme)!="http"||
           CefString(&p.host)!="127.0.0.1"||
           !CefString(&p.username).empty()||!CefString(&p.password).empty()||
           CefString(&p.path)!="/scriptlet-smoke.html")return false;
        return CefString(&p.port)=="18764"||CefString(&p.port)=="18765";
    }
    void request(std::string url){url_=std::move(url);until_=GetTickCount64()+400;}
    void enabled(bool on){enabled_=on;}
    void detached(){if(id_||!registered_.empty())failed_=true;id_=0;registered_.clear();registeredOrigin_.clear();}
    bool receipt(int id,bool success,const void* bytes,std::size_t size){
        if(!id_||id_!=id)return false;
        id_=0;
        LOG(INFO) << "ARMIX_SCRIPTLET_FIXTURE response removing=" << removing_ << " success=" << success << " bytes=" << size;
        if(removing_){
            if(success){registered_.clear();registeredOrigin_.clear();}
            else failed_=true;
        }else if(success&&bytes&&size<=4096){
            auto j=CefParseJSON(bytes,size,JSON_PARSER_RFC);auto d=j?j->GetDictionary():nullptr;
            if(d&&d->GetType("identifier")==VTYPE_STRING){registered_=d->GetString("identifier");registeredOrigin_=addingOrigin_;}
            if(registered_.empty())failed_=true;
            LOG(INFO) << "ARMIX_SCRIPTLET_FIXTURE registered=" << !registered_.empty();
        }else failed_=true;
        return true;
    }
    void tick(CefRefPtr<CefBrowser> b){
        if(!b)return;auto host=b->GetHost();if(!host)return;
        const auto origin=canonicalOrigin(url_);const auto now=GetTickCount64();
        if(!failed_&&!id_&&!registered_.empty()&&(!enabled_||(!origin.empty()&&origin!=registeredOrigin_))){
            auto p=CefDictionaryValue::Create();p->SetString("identifier",registered_);removing_=true;
            id_=host->ExecuteDevToolsMethod(0,"Page.removeScriptToEvaluateOnNewDocument",p);
            if(!id_)failed_=true;
        }
        if(url_.empty())return;
        if(failed_||now>=until_||origin.empty()){LOG(INFO)<<"ARMIX_SCRIPTLET_FIXTURE fallback failed="<<failed_<<" deadline="<<(now>=until_)<<" origin="<<!origin.empty();navigate(b);return;}
        if(!enabled_){if(!id_&&registered_.empty())navigate(b);return;}
        if(!registered_.empty()&&registeredOrigin_==origin&&!id_){navigate(b);return;}
        if(id_||!registered_.empty())return;
        if(armix_ad_filter_standard_state()==0)return;
        std::vector<char> out(256*1024);
        const auto n=armix_ad_filter_scriptlet_plan(1,url_.data(),url_.size(),out.data(),out.size());
        LOG(INFO)<<"ARMIX_SCRIPTLET_FIXTURE plan bytes="<<n;
        if(!n){failed_=true;navigate(b);return;}
        auto data=CefParseJSON(out.data(),n,JSON_PARSER_RFC);auto d=data?data->GetDictionary():nullptr;
        if(!d||d->GetType("default")!=VTYPE_STRING||d->GetType("additional")!=VTYPE_STRING){failed_=true;navigate(b);return;}
        auto list=CefListValue::Create();list->SetString(0,origin);auto v=CefValue::Create();v->SetList(list);
        auto literal=CefWriteJSON(v,JSON_WRITER_DEFAULT).ToString();
        if(literal.empty()){failed_=true;navigate(b);return;}
        static constexpr char globals[]=
#include "scriptlet_globals.inc"
        ;
        auto src=std::string("(function(){if(window.top!==window||location.origin!==")+literal+"[0])return;\n"+
            globals+"\n{\n"+d->GetString("default").ToString()+"\n}\n{\n"+d->GetString("additional").ToString()+"\n}\n})();";
        auto p=CefDictionaryValue::Create();p->SetString("source",src);p->SetBool("runImmediately",false);
        removing_=false;addingOrigin_=origin;
        id_=host->ExecuteDevToolsMethod(0,"Page.addScriptToEvaluateOnNewDocument",p);
        LOG(INFO)<<"ARMIX_SCRIPTLET_FIXTURE submit="<<(id_!=0);
        if(!id_){failed_=true;navigate(b);}
    }
private:
    static std::string canonicalOrigin(const std::string& url){
        CefURLParts p;if(!isFixture(url)||!CefParseURL(url,p))return {};
        auto o=CefString(&p.origin).ToString();if(!o.empty()&&o.back()=='/')o.pop_back();return o;
    }
    void navigate(CefRefPtr<CefBrowser> b){if(auto f=b->GetMainFrame()){auto u=std::move(url_);url_.clear();f->LoadURL(u);}}
    bool enabled_{},removing_{},failed_{};int id_{};ULONGLONG until_{};
    CefString registered_;std::string registeredOrigin_,addingOrigin_,url_;
};
