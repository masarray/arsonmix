// SPDX-License-Identifier: AGPL-3.0-only
// Product broker: one sandboxed CEF browser, no mixer or physical audio device.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <vector>
#include <string>
#include <string_view>
#include <cmath>
#include <array>
#include <algorithm>
#include <atomic>
#include <utility>
#include <cstring>
#if defined(ARMIX_BROWSER_AD_FILTER)
#include <filesystem>
#include <fstream>
#include "../../engine/browser/BrowserShieldsSiteExceptions.h"
#include "../../engine/browser/BrowserBlockedRequestsWin.h"
#endif
#include "include/cef_app.h"
#include "include/cef_client.h"
#include "include/cef_frame.h"
#include "include/cef_resource_handler.h"
#include "include/cef_response.h"
#include "include/cef_values.h"
#include "include/cef_audio_handler.h"
#include "include/cef_render_handler.h"
#include "include/cef_display_handler.h"
#include "include/cef_devtools_message_observer.h"
#include "include/cef_command_line.h"
#include "include/cef_sandbox_win.h"
#include "include/cef_task.h"
#include "include/cef_parser.h"
#include "include/cef_load_handler.h"
#include "include/cef_request_context.h"
#include "include/cef_request_handler.h"
#if defined(ARMIX_BROWSER_DOCUMENT_FILTER)
#include "include/cef_render_process_handler.h"
#include "include/cef_process_message.h"
#include "include/cef_v8.h"
#endif
#include "include/cef_resource_request_handler.h"
#include "../../engine/browser/BrowserViewportMailboxWin.h"
#include "../../engine/browser/BrowserMediaToggleScript.h"
#if defined(ARMIX_BROWSER_NETWORK_PRIVACY)
#include "network_privacy_policy.h"
#endif

#if defined(ARMIX_BROWSER_AD_FILTER)
extern "C" void armix_ad_filter_begin();
extern "C" int armix_ad_filter_state();
extern "C" int armix_phishing_domains_ready();
extern "C" int armix_phishing_domain_match(const char*,std::size_t);

extern "C" int armix_ad_filter_match(const char*,std::size_t,const char*,std::size_t,int);
#endif
#if defined(ARMIX_BROWSER_DOCUMENT_FILTER)
extern "C" int armix_ad_filter_document_ready();
extern "C" int armix_ad_filter_early_scriptlets(const char*,std::size_t,char*,std::size_t);
extern "C" int armix_ad_filter_standard_ready();
extern "C" int armix_ad_filter_standard_state();
extern "C" int armix_ad_filter_standard_match(const char*,std::size_t,const char*,std::size_t,int);
extern "C" std::size_t armix_ad_filter_document(int,const char*,std::size_t,char*,std::size_t);
extern "C" std::size_t armix_ad_filter_generic(int,const char*,std::size_t,char*,std::size_t);
extern "C" std::size_t armix_ad_filter_standard_clean_navigation(int,const char*,std::size_t,char*,std::size_t);
#if defined(ARMIX_BROWSER_BRAVE_STANDARD)
struct ArmixStubPayload{const unsigned char* data;std::size_t size;int mime;};
extern "C" int armix_ad_filter_standard_decide(const char*,std::size_t,const char*,std::size_t,int,ArmixStubPayload*);
extern "C" int armix_ad_filter_standard_decide_request(const char*,std::size_t,const char*,std::size_t,const char*,std::size_t,int,ArmixStubPayload*);
#endif
#endif

namespace {
using Mail=armix::browser::BrowserViewportMailbox;
using Pcm=armix::browser::BrowserPcmMailbox;
constexpr std::array<int,10> zoomSteps{50,67,80,90,100,110,125,150,175,200};
int zoomPercent(double level)noexcept{
    return std::isfinite(level)?int(std::lround(100.*std::pow(1.2,std::clamp(level,-10.,10.)))):100;
}
int nextZoom(int percent,int direction)noexcept{
    if(direction==0)return 100;
    if(direction>0){for(int step:zoomSteps)if(step>percent)return step;return zoomSteps.back();}
    for(auto it=zoomSteps.rbegin();it!=zoomSteps.rend();++it)if(*it<percent)return *it;
    return zoomSteps.front();
}
bool webUrl(const std::string& url){return url.rfind("https://",0)==0||url.rfind("http://",0)==0;}
#if defined(ARMIX_BROWSER_AD_FILTER)
using SiteExceptions=armix::browser::ShieldsSiteExceptions;

SiteExceptions readSiteExceptions(const CefString& profile){
    if(profile.empty())return {};
    auto path=std::filesystem::path(profile.ToWString())/SiteExceptions::fileName;
    std::error_code error;
    if(!std::filesystem::exists(path,error)&&!error)path=std::filesystem::path(profile.ToWString())/SiteExceptions::legacyFileName;
    std::ifstream file(path,std::ios::binary);
    if(!file)return {};
    // One bounded startup read. No preference file reads on CEF IO or audio threads.
    std::array<char,SiteExceptions::maxText+1> bytes{};
    file.read(bytes.data(),static_cast<std::streamsize>(bytes.size()));
    if(file.bad())return {};
    return SiteExceptions::parse({bytes.data(),static_cast<std::size_t>(file.gcount())});
}

constexpr bool holdYouTubeNavigation(std::string_view url,bool requested,bool registered,
                                     ULONGLONG now,ULONGLONG deadline)noexcept{
    return requested&&!registered&&now<deadline&&
        (url=="https://www.youtube.com"||url.starts_with("https://www.youtube.com/")||
         url=="https://youtube.com"||url.starts_with("https://youtube.com/")||
         url.starts_with("https://youtu.be/"));
}
static_assert(holdYouTubeNavigation("https://www.youtube.com/watch?v=1",true,false,399,400));
static_assert(holdYouTubeNavigation("https://youtu.be/1",true,false,399,400));
static_assert(!holdYouTubeNavigation("https://www.youtube.com/",true,false,400,400));
static_assert(!holdYouTubeNavigation("https://www.youtube.com/",true,true,5,400));
static_assert(!holdYouTubeNavigation("https://www.youtube.com/",false,false,5,400));
static_assert(!holdYouTubeNavigation("https://www.youtube.com.evil.example/",true,false,5,400));
#endif
#if defined(ARMIX_BROWSER_DOCUMENT_FILTER)
#include "document_filter_renderer.inc"
#endif
#if defined(ARMIX_BROWSER_BRAVE_STANDARD)
class LocalStubResponse final:public CefResourceHandler {
public:
    LocalStubResponse(CefRefPtr<CefBinaryValue> bytes,const char* mime):bytes_(bytes),mime_(mime){}
    bool Open(CefRefPtr<CefRequest>,bool& handle_request,CefRefPtr<CefCallback>)override{handle_request=true;return true;}
    void GetResponseHeaders(CefRefPtr<CefResponse> response,int64_t& length,CefString&)override{
        response->SetStatus(200);response->SetStatusText("OK");response->SetMimeType(mime_);
        response->SetHeaderByName("Cache-Control","no-store",true);
        response->SetHeaderByName("X-Content-Type-Options","nosniff",true);
        length=static_cast<int64_t>(bytes_->GetSize());
    }
    bool Read(void* out,int requested,int& read,CefRefPtr<CefResourceReadCallback>)override{
        read=0;if(!out||requested<=0||offset_>=bytes_->GetSize())return false;
        read=static_cast<int>(bytes_->GetData(out,std::min<std::size_t>(requested,bytes_->GetSize()-offset_),offset_));
        offset_+=static_cast<std::size_t>(read);return read>0;
    }
    void Cancel()override{} // CEF sequenced reads, immutable owned bytes.
private:
    const CefRefPtr<CefBinaryValue> bytes_;const char* const mime_;std::size_t offset_{};
    IMPLEMENT_REFCOUNTING(LocalStubResponse);
};
#endif
class WorkspaceClient;
class Tick final:public CefTask {
public: explicit Tick(CefRefPtr<WorkspaceClient> c);
    void Execute()override;
private: CefRefPtr<WorkspaceClient> client_;IMPLEMENT_REFCOUNTING(Tick);
};
class WorkspaceClient final:public CefClient,public CefLifeSpanHandler,public CefRenderHandler,public CefAudioHandler,public CefDisplayHandler,public CefDevToolsMessageObserver,public CefLoadHandler
#if defined(ARMIX_BROWSER_AD_FILTER) || defined(ARMIX_BROWSER_NETWORK_PRIVACY)
    ,public CefRequestHandler,public CefResourceRequestHandler
#endif
{
public:
    WorkspaceClient(Mail& ui,Pcm& audio,HANDLE parent,std::string pendingInitialUrl,bool filterAtStartup=false
#if defined(ARMIX_BROWSER_AD_FILTER)
                    ,SiteExceptions exceptions={},bool phishingFixture=false,armix::browser::BrowserBlockedRequestsMailbox* blockedLog=nullptr
#endif
                    )
        :
#if defined(ARMIX_BROWSER_AD_FILTER)
         siteExceptions_(std::move(exceptions)),phishingFixture_(phishingFixture),blockedLog_(blockedLog),
#endif
         ui_(ui),audio_(audio),parent_(parent),pendingInitialUrl_(std::move(pendingInitialUrl)),
         awaitPrearmedCapture_(!pendingInitialUrl_.empty()),filterAtStartup_(filterAtStartup){

#if defined(ARMIX_BROWSER_NETWORK_PRIVACY)
        networkPrivacyEnabled_.store(filterAtStartup,std::memory_order_release);
#endif
        readGeometry(Mail::load(ui_.geometry));
#if defined(ARMIX_BROWSER_AD_FILTER)
        if(blockedLog_)blockedLog_->publishProducer();
#endif
    }
    CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler()override{return this;}
#if defined(ARMIX_BROWSER_DOCUMENT_FILTER)
    bool OnProcessMessageReceived(CefRefPtr<CefBrowser> browser,CefRefPtr<CefFrame> frame,CefProcessId source,CefRefPtr<CefProcessMessage> message)override{
        const auto name=message->GetName();
        if(source==PID_RENDERER&&name==earlyScriptletReceipt){
#if defined(ARMIX_BROWSER_BRAVE_STANDARD)
            if(!browser_||!browser_->IsSame(browser)||!frame||!frame->IsMain())return true;
            auto args=message->GetArgumentList();
            if(args->GetSize()!=2||args->GetType(0)!=VTYPE_STRING||args->GetType(1)!=VTYPE_INT)return true;
            const auto url=args->GetString(0).ToString();const auto state=args->GetInt(1);
            if(url.size()<=4096&&webUrl(url)&&frame->GetURL().ToString()==url&&state>=int(Mail::EarlyScriptlet::launchOff)&&state<=int(Mail::EarlyScriptlet::failed)){
                earlyReceiptUrl_=url;Mail::store(ui_.earlyScriptletAck,state);
            }
#endif
            return true;
        }
        if(source!=PID_RENDERER||(name!=documentRequest&&name!=documentGenericRequest))return false;
        if(!browser_||!browser_->IsSame(browser)||!frame||!frame->IsMain()||!armix_ad_filter_document_ready())return true;
        auto args=message->GetArgumentList();const bool generic=name==documentGenericRequest;
        if(args->GetSize()!=(generic?4u:2u)||args->GetType(0)!=VTYPE_STRING||args->GetType(1)!=VTYPE_STRING)return true;
        const auto nonce=args->GetString(0).ToString(),url=args->GetString(1).ToString();
        if(nonce.empty()||nonce.size()>20||!std::all_of(nonce.begin(),nonce.end(),[](char c){return c>='0'&&c<='9';})||url.size()>4096||!webUrl(url)||frame->GetURL().ToString()!=url||isSiteExcepted(url))return true;
        auto bounded=[](CefRefPtr<CefListValue> source,std::size_t limit,std::size_t length){
            auto next=CefListValue::Create();if(source)for(std::size_t i=0,count=0;i<source->GetSize()&&count<limit&&i<4*limit;++i){
                if(source->GetType(i)!=VTYPE_STRING)continue;const auto item=source->GetString(i);
                if(!item.empty()&&item.ToString().size()<=length)next->SetString(count++,item);
            }return next;
        };
        auto reply=CefProcessMessage::Create(generic?documentGenericReply:documentReply);auto replyArgs=reply->GetArgumentList();replyArgs->SetString(0,nonce);replyArgs->SetString(1,url);
        if(generic){
            auto selectors=CefListValue::Create();const auto now=GetTickCount64();
            // Only complete broker-owned exceptions for the exact document.
            if(nonce==documentGenericNonce_&&url==documentGenericUrl_&&documentGenericExceptions_&&now-documentGenericLast_>=100&&args->GetType(2)==VTYPE_LIST&&args->GetType(3)==VTYPE_LIST){
                auto cls=args->GetList(2),ids=args->GetList(3);documentGenericLast_=now;
                if(cls->GetSize()<=32&&ids->GetSize()<=32){
                    auto a=bounded(cls,32,128),b=bounded(ids,32,128);
                    if(a->GetSize()==cls->GetSize()&&b->GetSize()==ids->GetSize()){
                        auto dict=CefDictionaryValue::Create();dict->SetList("classes",a);dict->SetList("ids",b);dict->SetList("exceptions",documentGenericExceptions_->Copy());
                        auto value=CefValue::Create();value->SetDictionary(dict);const auto json=CefWriteJSON(value,JSON_WRITER_DEFAULT).ToString();
                        if(json.size()<=65536){
                            if(documentGenericBuffer_.empty())documentGenericBuffer_.resize(256*1024);
                            const auto n=armix_ad_filter_generic(1,json.data(),json.size(),documentGenericBuffer_.data(),documentGenericBuffer_.size());
                            if(n){auto decoded=CefParseJSON(documentGenericBuffer_.data(),n,JSON_PARSER_RFC);if(decoded&&decoded->GetType()==VTYPE_LIST)selectors=bounded(decoded->GetList(),128,1024);}
                        }
                    }
                }
            }
            replyArgs->SetList(2,selectors);frame->SendProcessMessage(PID_RENDERER,reply);return true;
        }
        clearDocumentGeneric();
        std::vector<char> out(256*1024);const auto n=armix_ad_filter_document(1,url.data(),url.size(),out.data(),out.size());
        if(!n)return true;
        const auto data=CefParseJSON(out.data(),n,JSON_PARSER_RFC);if(!data||data->GetType()!=VTYPE_DICTIONARY)return true;
        const auto dictionary=data->GetDictionary();if(dictionary->GetType("hide_selectors")!=VTYPE_LIST)return true;
        bool enableGeneric=false;
        if(dictionary->GetType("generichide")==VTYPE_BOOL&&!dictionary->GetBool("generichide")&&dictionary->GetType("exceptions")==VTYPE_LIST){
            auto exceptions=dictionary->GetList("exceptions");
            if(exceptions->GetSize()<=2048){
                auto complete=bounded(exceptions,2048,1024);
                if(complete->GetSize()==exceptions->GetSize()){
                    documentGenericExceptions_=complete;documentGenericNonce_=nonce;documentGenericUrl_=url;enableGeneric=true;
                }
            }
        }
        replyArgs->SetList(2,bounded(dictionary->GetList("hide_selectors"),128,1024));replyArgs->SetBool(3,enableGeneric);
        auto procedural=CefListValue::Create();if(dictionary->GetType("procedural_actions")==VTYPE_LIST)procedural=bounded(dictionary->GetList("procedural_actions"),32,4096);
        replyArgs->SetList(4,procedural);frame->SendProcessMessage(PID_RENDERER,reply);return true;
    }

#endif
    CefRefPtr<CefRenderHandler> GetRenderHandler()override{return this;}
    CefRefPtr<CefAudioHandler> GetAudioHandler()override{return this;}
    CefRefPtr<CefDisplayHandler> GetDisplayHandler()override{return this;}
    CefRefPtr<CefLoadHandler> GetLoadHandler()override{return this;}
    void OnLoadingStateChange(CefRefPtr<CefBrowser>,bool loading,bool,bool)override{
#if defined(ARMIX_BROWSER_AD_FILTER)
        pageLoading_=loading;
        if(loading)invalidateAdPageReceipt();
#else
        (void)loading;
#endif
    }
#if defined(ARMIX_BROWSER_AD_FILTER)
#if defined(ARMIX_BROWSER_BRAVE_STANDARD)
    // Per-resource state, one official engine evaluation on the CEF IO
    // thread; no global pending-response map, no callbacks to audio.
    class StandardResourceRequest final:public CefResourceRequestHandler {
    public:
        explicit StandardResourceRequest(WorkspaceClient* owner,std::string initiator):owner_(owner),initiator_(std::move(initiator)){}
        ReturnValue OnBeforeResourceLoad(CefRefPtr<CefBrowser> browser,CefRefPtr<CefFrame> frame,CefRefPtr<CefRequest> request,CefRefPtr<CefCallback>)override{
            body_=nullptr;mime_=nullptr;counted_=false;url_.clear();
            if(!eligible(browser,frame,request))return RV_CONTINUE;
            const int kind=WorkspaceClient::filterKind(request->GetResourceType());
            if(!kind)return RV_CONTINUE;
            // Native network equivalent of Brave MaybeChangeReferrer (pinned upstream).
            // Frame navigations require Chromium NavigationRequest integration, so
            // do not pretend this modifies document.referrer or redirect handling.
            if(request->GetResourceType()!=RT_MAIN_FRAME&&request->GetResourceType()!=RT_SUB_FRAME)
                capCrossOriginReferrer(request);
            const auto url=request->GetURL().ToString(),method=request->GetMethod().ToString();
            ArmixStubPayload payload{};
            const auto decision=armix_ad_filter_standard_decide_request(url.data(),url.size(),initiator_.data(),initiator_.size(),method.data(),method.size(),kind,&payload);
            if(decision==1){owner_->recordBlock(browser,url);return RV_CANCEL;}
            if(decision!=2||method!="GET"||!payload.data||!payload.size||payload.size>112||!request->GetHeaderByName("Range").empty())return RV_CONTINUE;
            const char* mime=nullptr;
            if(kind==1&&payload.mime==1)mime="application/javascript";
            else if(kind==4&&payload.mime==2)mime="text/css";
            else if(kind==2&&payload.mime==3)mime="image/gif";
            else if(kind==2&&payload.mime==4)mime="image/png";
            if(!mime)return RV_CONTINUE;
            const auto bytes=CefBase64Decode(std::string(reinterpret_cast<const char*>(payload.data),payload.size));
            if(!bytes||!bytes->GetSize()||bytes->GetSize()>83)return RV_CONTINUE;
            body_=bytes;mime_=mime;url_=url;return RV_CONTINUE;
        }
        CefRefPtr<CefResourceHandler> GetResourceHandler(CefRefPtr<CefBrowser> browser,CefRefPtr<CefFrame> frame,CefRefPtr<CefRequest> request)override{
            if(!body_||!mime_||!eligible(browser,frame,request)||request->GetMethod()!="GET"||!request->GetHeaderByName("Range").empty()||request->GetURL().ToString()!=url_)return nullptr;
            CefRefPtr<CefResourceHandler> response=new LocalStubResponse(body_,mime_);
            if(!counted_){counted_=true;owner_->networkReplacements_.fetch_add(1,std::memory_order_relaxed);}
            return response;
        }
    private:
        static void capCrossOriginReferrer(CefRefPtr<CefRequest> request){
            if(!request||request->IsReadOnly())return;
            const auto referrer=request->GetReferrerURL();
            if(referrer.empty())return;
            const auto policy=request->GetReferrerPolicy();
            // Never loosen a stricter page policy or invent a missing referrer.
            if(policy==REFERRER_POLICY_NO_REFERRER||
               policy==REFERRER_POLICY_CLEAR_REFERRER_ON_TRANSITION_CROSS_ORIGIN)return;
            CefURLParts from{},to{};
            if(!CefParseURL(referrer,from)||!CefParseURL(request->GetURL(),to))return;
            const auto fromScheme=CefString(&from.scheme).ToString(),toScheme=CefString(&to.scheme).ToString();
            if((fromScheme!="http"&&fromScheme!="https")||(toScheme!="http"&&toScheme!="https"))return;
            const auto origin=CefString(&from.origin),destination=CefString(&to.origin);
            if(origin.empty()||destination.empty()||origin==destination)return;
            // Brave caps cross-origin requests to strict origin and clears
            // secure-to-insecure referrers. CEF also enforces this policy on
            // subsequent redirects without widening the already reduced URL.
            if(fromScheme=="https"&&toScheme=="http")
                request->SetReferrer(CefString(),REFERRER_POLICY_NO_REFERRER);
            else
                request->SetReferrer(origin,REFERRER_POLICY_ORIGIN_CLEAR_ON_TRANSITION_FROM_SECURE_TO_INSECURE);
        }
        bool eligible(CefRefPtr<CefBrowser> browser,CefRefPtr<CefFrame>,CefRefPtr<CefRequest> request)const{
            if(!owner_->filterActive_.load(std::memory_order_acquire)||!browser||!request||!webUrl(initiator_)||initiator_.size()>4096)return false;
            auto main=browser->GetMainFrame();
            return !owner_->isSiteExcepted(main?main->GetURL().ToString():std::string{});
        }
        CefRefPtr<WorkspaceClient> owner_;CefRefPtr<CefBinaryValue> body_;const char* mime_{};
        const std::string initiator_;std::string url_;bool counted_{};
        IMPLEMENT_REFCOUNTING(StandardResourceRequest);
    };
#endif
    CefRefPtr<CefRequestHandler> GetRequestHandler()override{return this;}
    // Exact-domain protection is independent of ad blocking and its site exceptions.
    // Called before each top-level navigation (including redirects) on CEF UI.
    bool OnBeforeBrowse(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame> frame,CefRefPtr<CefRequest> request,bool,bool)override{
        if(!frame||!frame->IsMain()||!request)return false;
        pendingPhishingWarning_=false;
        if(!phishingEnabled_||!armix_phishing_domains_ready())return false;
        CefURLParts parts;if(!CefParseURL(request->GetURL(),parts))return false;
        const auto scheme=CefString(&parts.scheme).ToString();
        if(scheme!="https"&&scheme!="http")return false;
        const auto host=CefString(&parts.host).ToString();
        // The reserved fixture hostname cannot resolve on the public Internet; it is admitted only in the existing fixture launch mode.
        if(!(phishingFixture_&&host=="arsonmix-phishing.invalid")&&!armix_phishing_domain_match(host.data(),host.size()))return false;
        pendingPhishingWarning_=true;return true;
    }
    CefRefPtr<CefResourceRequestHandler> GetResourceRequestHandler(
        CefRefPtr<CefBrowser>,CefRefPtr<CefFrame>,CefRefPtr<CefRequest> request,
        bool isNavigation,bool isDownload,const CefString& requestInitiator,bool&)override{
        if(!filterActive_.load(std::memory_order_acquire)||!request||isDownload)return nullptr;
        const auto kind=filterKind(request->GetResourceType());if(!kind)return nullptr;
#if defined(ARMIX_BROWSER_BRAVE_STANDARD)
        const auto origin=requestInitiator.ToString();
        // Chromium's initiating security origin, not a referrer or currently painted frame URL.
        if((isNavigation&&kind!=8)||!webUrl(origin)||origin.size()>4096)return nullptr;
        return new StandardResourceRequest(this,origin);
#else
        if(isNavigation)return nullptr;
        return this;
#endif
    }
    cef_return_value_t OnBeforeResourceLoad(CefRefPtr<CefBrowser> browser,CefRefPtr<CefFrame> frame,
        CefRefPtr<CefRequest> request,CefRefPtr<CefCallback>)override{
        if(!filterActive_.load(std::memory_order_acquire)||!request||!frame)return RV_CONTINUE;
        const int kind=filterKind(request->GetResourceType());
        if(!kind||request->GetMethod()!="GET")return RV_CONTINUE;
        // Consider the top-level site, never a URL or referrer supplied by a
        // subresource. If CEF gives no page context, use the global rule.
        auto main=browser?browser->GetMainFrame():nullptr;
        if(isSiteExcepted(main?main->GetURL().ToString():std::string{}))return RV_CONTINUE;
        const auto url=request->GetURL().ToString();
        const auto source=frame->GetURL().ToString();
#if defined(ARMIX_BROWSER_DOCUMENT_FILTER)
        const auto standard=armix_ad_filter_standard_match(url.data(),url.size(),source.data(),source.size(),kind);
#if defined(ARMIX_BROWSER_BRAVE_STANDARD)
        const bool blocked=standard==1;
#else
        const bool blocked=standard>=0?standard==1:
            armix_ad_filter_match(url.data(),url.size(),source.data(),source.size(),kind)!=0;
#endif
#else
        const bool blocked=armix_ad_filter_match(url.data(),url.size(),source.data(),source.size(),kind)!=0;
#endif
        if(!blocked)return RV_CONTINUE;
        recordBlock(browser,url);
        return RV_CANCEL;
    }
#endif
#if defined(ARMIX_BROWSER_NETWORK_PRIVACY)
    CefRefPtr<CefRequestHandler> GetRequestHandler()override{return this;}
    CefRefPtr<CefResourceRequestHandler> GetResourceRequestHandler(
        CefRefPtr<CefBrowser> browser,CefRefPtr<CefFrame> frame,CefRefPtr<CefRequest> request,
        bool navigation,bool download,const CefString& initiator,bool&)override{
        if(initiator.empty()||!networkPrivacyEnabled_.load(std::memory_order_acquire)||!browser||!frame||!request||navigation||download)
            return nullptr;
        if(!networkResource(request->GetResourceType())||initiator.length()>2048)return nullptr;
        CefURLParts origin{};
        if(!CefParseURL(initiator,origin)||CefString(&origin.host).empty())return nullptr;
        const auto scheme=CefString(&origin.scheme);
        if(scheme!="https"&&scheme!="http")return nullptr;
        return this;
    }
    cef_return_value_t OnBeforeResourceLoad(CefRefPtr<CefBrowser> browser,CefRefPtr<CefFrame> frame,
        CefRefPtr<CefRequest> request,CefRefPtr<CefCallback>)override{
        if(!networkPrivacyEnabled_.load(std::memory_order_acquire)||!browser||!frame||!request||
           !networkResource(request->GetResourceType())||request->GetMethod()!="GET"||
           !request->GetHeaderByName("Range").empty())return RV_CONTINUE;
        const auto url=request->GetURL();
        if(url.length()>4096)return RV_CONTINUE;
        CefURLParts parts{};
        if(!CefParseURL(url,parts)||!CefString(&parts.username).empty()||
           !CefString(&parts.password).empty())return RV_CONTINUE;
        CefURLParts source{},page{};
        const auto main=browser->GetMainFrame();
        if(!main||!CefParseURL(frame->GetURL(),source)||!CefParseURL(main->GetURL(),page))return RV_CONTINUE;
        const auto host=CefString(&parts.host).ToString();
        const auto mainHost=CefString(&page.host).ToString();
        const auto mainTail=armix::browser::privacy::dnsTail(mainHost);
        if(armix::browser::privacy::dnsTail(host)==mainTail||mainTail.empty())return RV_CONTINUE;
        const auto scheme=CefString(&parts.scheme).ToString();
        const auto port=CefString(&parts.port).ToString();
        const auto path=CefString(&parts.path).ToString();
        const auto sourceHost=CefString(&source.host).ToString();
        bool blocked=armix::browser::privacy::blocks(scheme,host,port,path,sourceHost);
#if defined(ARMIX_BROWSER_NETWORK_PRIVACY_LOOPBACK_FIXTURE)
        // This translation unit is compiled separately into a disposable test target.
        // Only reserved .test names, exact loopback fixture port and path.
        blocked=blocked||(scheme=="http"&&host=="ads.armix-fixture.test"&&port=="18080"&&
            path=="/probe.js"&&sourceHost=="fixture.armix.test"&&mainHost==sourceHost);
#endif
        if(!blocked)return RV_CONTINUE;
        const auto count=networkPrivacyBlocks_.load(std::memory_order_relaxed);
        // CEF serializes filter calls on its IO thread; only this thread writes the counter.
        if(count<Mail::adNetworkCountMax)networkPrivacyBlocks_.store(count+1,std::memory_order_relaxed);
        return RV_CANCEL;
    }
#endif
    void OnAfterCreated(CefRefPtr<CefBrowser> b)override{
        browser_=b;
        Mail::store(ui_.scriptPolicyAck,Mail::scriptPolicyReceipt(0,Mail::ScriptPolicy::available));
        Mail::store(ui_.cookiePolicyAck,Mail::cookiePolicyReceipt(0,Mail::CookiePolicy::available));
#if defined(ARMIX_BROWSER_BRAVE_STANDARD)
        Mail::store(ui_.earlyScriptletAck,static_cast<LONG64>(siteExceptions_.anyEnabled(filterAtStartup_)?Mail::EarlyScriptlet::waiting:Mail::EarlyScriptlet::launchOff));
#endif
#if defined(ARMIX_BROWSER_AD_FILTER)
        syncPhishingPreference(0,0);
#endif
        if(awaitPrearmedCapture_)captureDeadline_=GetTickCount64()+8000;
        else publishReady();
        // Do not mutate the OSR host while CEF is still inside browser creation.
        CefPostDelayedTask(TID_UI,new Tick(this),16);
    }
    void OnBeforeClose(CefRefPtr<CefBrowser>)override{
        Mail::store(ui_.scriptPolicyAck,0);Mail::store(ui_.cookiePolicyAck,0);Mail::store(ui_.phishingPolicyAck,0);Mail::store(ui_.earlyScriptletAck,0);Mail::store(ui_.siteMasterAck,0);
        mediaObservation_=nullptr;
        mediaRequest_=0;
        audio_.transition(false);Mail::store(ui_.ready,0);browser_=nullptr;CefQuitMessageLoop();
    }
#if defined(ARMIX_BROWSER_AD_FILTER)
    void OnDevToolsAgentDetached(CefRefPtr<CefBrowser>)override{
        invalidateAdPageReceipt();
        // CEF drops pending results on detach. A registration ID belongs to
        // that session and must not leave the next session reporting Ready.
        pageFilterRequest_=0;
        pageFilterId_.clear();
        pageFilterAttempts_=0;
        pageFilterRetryAt_=wantYouTubePageScript()?GetTickCount64()+100:0;
        if(browser_)syncAdFilter();
    }
#endif
    void OnDevToolsMethodResult(CefRefPtr<CefBrowser>,int id,bool success,const void* result,std::size_t size)override{
    #if defined(ARMIX_BROWSER_AD_FILTER)
        if(pageReceiptRequest_&&id==pageReceiptRequest_){
            pageReceiptRequest_=0;
            const auto frame=browser_?browser_->GetMainFrame():nullptr;
            if(!wantYouTubePageScript()||pageLoading_||!frame||frame->GetURL().ToString()!=pageReceiptUrl_||
               !success||!result||size>4096)return;
            const auto json=CefParseJSON(result,size,JSON_PARSER_RFC);
            const auto dict=json?json->GetDictionary():nullptr;
            const auto remote=dict?dict->GetDictionary("result"):nullptr;
            if(remote&&remote->GetType("value")==VTYPE_INT){
                const auto value=remote->GetInt("value");
                if(value==1||value==3)pageReceipt_=Mail::adPageExecuted|
                    (value==3?Mail::adPageDescriptorsRemoved:0);
            }
            return;
        }
        if(pageFilterRequest_&&id==pageFilterRequest_){
            const bool adding=pageFilterAdding_;
            pageFilterRequest_=0;
            if(adding&&success&&result&&size<=4096){
                auto json=CefParseJSON(result,size,JSON_PARSER_RFC);
                auto dict=json?json->GetDictionary():nullptr;
                if(dict)pageFilterId_=dict->GetString("identifier");
            }
            if(!adding&&success)pageFilterId_.clear();
            // Reconcile the latest intent, not the intent captured by the old request.
            if(wantYouTubePageScript()!=adding){
                pageFilterAttempts_=0;
                configurePageFilter();
            }else if(wantYouTubePageScript()!=!pageFilterId_.empty()){
                retryPageFilter();
            }else{
                pageFilterAttempts_=0;
            }
            return;
        }
#endif
        if(!mediaRequest_||id!=mediaRequest_)return;
        mediaRequest_=0;
        auto outcome=Mail::MediaState::blocked;
        if(success&&result&&size<4096){
            auto json=CefParseJSON(result,size,JSON_PARSER_RFC);
            auto response=json?json->GetDictionary():nullptr;
            auto remote=response?response->GetDictionary("result"):nullptr;
            if(remote&&remote->GetType("value")==VTYPE_INT){
                switch(remote->GetInt("value")){
                    case 1:outcome=Mail::MediaState::playing;break;
                    case 2:outcome=Mail::MediaState::paused;break;
                    case 3:outcome=Mail::MediaState::unavailable;break;
                    default:break;
                }
            }
        }
        setMediaState(outcome); // only the completed DOM operation earns a success state
    }
    bool OnBeforePopup(CefRefPtr<CefBrowser> b,CefRefPtr<CefFrame>,int,const CefString& target,const CefString&,
        CefLifeSpanHandler::WindowOpenDisposition,bool gesture,const CefPopupFeatures&,CefWindowInfo&,CefRefPtr<CefClient>&,
        CefBrowserSettings&,CefRefPtr<CefDictionaryValue>&,bool*)override{
        if(gesture&&webUrl(target.ToString()))b->GetMainFrame()->LoadURL(target);
        return true; // one session; new-tab support is a separate milestone
    }
    void GetViewRect(CefRefPtr<CefBrowser>,CefRect& r)override{r=CefRect(0,0,width_,height_);}
    bool GetScreenInfo(CefRefPtr<CefBrowser>,CefScreenInfo& info)override{
        info.device_scale_factor=scale_;info.depth=32;info.depth_per_component=8;info.is_monochrome=false;
        info.rect=CefRect(0,0,width_,height_);info.available_rect=info.rect;return true;
    }
    void OnAddressChange(CefRefPtr<CefBrowser>,CefRefPtr<CefFrame> frame,const CefString& url)override{
        if(frame->IsMain()){
            auto next=url.ToString();
            if(next==url_)return;
#if defined(ARMIX_BROWSER_BRAVE_STANDARD)
            if(earlyReceiptUrl_!=next){earlyReceiptUrl_.clear();Mail::store(ui_.earlyScriptletAck,static_cast<LONG64>(siteExceptions_.anyEnabled(filterAtStartup_)?Mail::EarlyScriptlet::waiting:Mail::EarlyScriptlet::launchOff));}
#endif
#if defined(ARMIX_BROWSER_AD_FILTER)
            invalidateAdPageReceipt();
#endif
            if(mediaRequest_){mediaRequest_=0;setMediaState(Mail::MediaState::unavailable);}
            // Never put a new document's address on cached pixels. An anchor
            // within the same painted document may not produce another draw.
            const auto withoutFragment=[](std::string_view value){return value.substr(0,value.find('#'));};
            const bool fragmentOnly=!view_.empty()&&paintedUrl_==url_&&
                withoutFragment(url_)==withoutFragment(next);
            url_=std::move(next);
#if defined(ARMIX_BROWSER_DOCUMENT_FILTER)
            clearDocumentGeneric();
            if(documentFilterActive_){auto message=CefProcessMessage::Create(documentRefresh);message->GetArgumentList()->SetBool(0,webUrl(url_)&&!isSiteExcepted(url_));frame->SendProcessMessage(PID_RENDERER,message);}
#endif
            if(fragmentOnly){paintedUrl_=url_;publishPending_=true;}
        }
    }
    void OnPopupShow(CefRefPtr<CefBrowser> b,bool show)override{
        popupShown_=show;if(!show){popup_.clear();b->GetHost()->Invalidate(PET_VIEW);publishPending_=true;}
    }
    void OnPopupSize(CefRefPtr<CefBrowser>,const CefRect& r)override{popupRect_=r;}
    void OnPaint(CefRefPtr<CefBrowser>,PaintElementType type,const RectList&,const void* buffer,int w,int h)override{
        if(!buffer||w<1||h<1||w>Mail::maxWidth||h>Mail::maxHeight)return;
        auto& dst=type==PET_VIEW?view_:popup_;
        dst.resize(std::size_t(w)*h);
        std::memcpy(dst.data(),buffer,dst.size()*sizeof(std::uint32_t));
        if(type==PET_VIEW){viewW_=w;viewH_=h;paintedUrl_=url_;}else{popupW_=w;popupH_=h;}
        publishPending_=true;publish();
    }
    bool GetAudioParameters(CefRefPtr<CefBrowser>,CefAudioParameters& p)override{
        p.sample_rate=48000;p.channel_layout=CEF_CHANNEL_LAYOUT_STEREO;p.frames_per_buffer=480;return true;
    }
    void OnAudioStreamStarted(CefRefPtr<CefBrowser>,const CefAudioParameters& p,int n)override{
        const bool valid=n==2&&p.sample_rate==48000;
        audio_.transition(valid);
        if(awaitPrearmedCapture_){
            auto expected=Capture::waiting;
            capture_.compare_exchange_strong(expected,valid?Capture::started:Capture::lost);
        }
    }
    void OnAudioStreamPacket(CefRefPtr<CefBrowser>,const float** pcm,int n,int64_t)override{
        audio_.push(pcm,n);
        if(awaitPrearmedCapture_&&pcm&&n>0){
            auto expected=Capture::started;
            capture_.compare_exchange_strong(expected,Capture::streaming);
        }
    }
    void OnAudioStreamStopped(CefRefPtr<CefBrowser>)override{captureStopped();}
    void OnAudioStreamError(CefRefPtr<CefBrowser>,const CefString&)override{captureStopped();}
    void tick(){
        if(!browser_)return;
        Mail::store(ui_.heartbeat,static_cast<LONG64>(GetTickCount64()));
        auto host=browser_->GetHost();
        if(Mail::load(ui_.closing)||WaitForSingleObject(parent_,0)!=WAIT_TIMEOUT){host->CloseBrowser(true);return;}
#if defined(ARMIX_BROWSER_AD_FILTER)
        if(!filterStartupArmed_&&siteExceptions_.anyEnabled(filterAtStartup_)){
            filterStartupArmed_=true;
            setFilterWanted(filterAtStartup_);
            if(!phishingFixture_)deferredFilterUrl_="https://www.youtube.com/";
        }
#endif
        if(awaitPrearmedCapture_){
            const auto state=capture_.load();
            if(state==Capture::lost||(!pendingInitialUrl_.empty()&&GetTickCount64()>=captureDeadline_)){
                host->CloseBrowser(true);return;
            }
            if(!pendingInitialUrl_.empty()){
                if(state!=Capture::streaming){CefPostDelayedTask(TID_UI,new Tick(this),16);return;}
                auto frame=browser_->GetMainFrame();
                if(!frame){CefPostDelayedTask(TID_UI,new Tick(this),16);return;}
                frame->LoadURL(pendingInitialUrl_);
                pendingInitialUrl_.clear();
                publishReady();
            }
        }
        const auto geom=Mail::load(ui_.geometry);
        if(geom!=lastGeometry_){
            const auto oldScale=scale_;readGeometry(geom);
            if(scale_!=oldScale)host->NotifyScreenInfoChanged();
            host->WasResized();host->Invalidate(PET_VIEW);
        }
        const bool show=Mail::load(ui_.visible)!=0;
        if(show!=shown_){shown_=show;host->WasHidden(!show);if(show)host->Invalidate(PET_VIEW);}
        Mail::Event e{};
        for(int i=0;i<Mail::capacity&&ui_.pop(e);++i)dispatch(e);
#if defined(ARMIX_BROWSER_AD_FILTER)
        if(pageFilterRetryAt_&&GetTickCount64()>=pageFilterRetryAt_){
            pageFilterRetryAt_=0;
            configurePageFilter();
        }
        if(pageReceiptRequest_&&GetTickCount64()-pageReceiptStarted_>=2000)
            invalidateAdPageReceipt();
        syncAdFilter();
        flushFilterNavigation(); // coalesce the launcher default and user URL
        if(GetTickCount64()>=phishingNextExpiryCheck_){
            phishingNextExpiryCheck_=GetTickCount64()+60000;
            if(!armix_phishing_domains_ready()&&Mail::load(ui_.phishingPolicyAck)){
                phishingEnabled_=false;Mail::store(ui_.phishingPolicyAck,0);
            }
        }
        if(pendingPhishingWarning_){
            pendingPhishingWarning_=false;
            // Fixed local page, under a data origin, never render untrusted URL/content or script.
            constexpr auto warning=R"HTML(<!doctype html><meta charset="utf-8"><style>body{margin:0;background:#922d31;color:#fff;font:20px system-ui;padding:12vh 8vw}p{max-width:50em;line-height:1.5}h1{font-size:32px}</style><h1>Situs diblokir</h1><p>Domain ini tercantum dalam daftar phishing atau penipuan. Jangan masukkan sandi atau data pribadi.</p><p>Kembali melalui tombol Back browser. Perlindungan ini memakai daftar domain lokal.</p>)HTML";
            if(auto frame=browser_->GetMainFrame())frame->LoadURL("data:text/html;base64,"+CefBase64Encode(warning,std::strlen(warning)).ToString());
        }
#endif
        if(mediaRequest_&&GetTickCount64()-mediaStarted_>=5000){
            mediaRequest_=0;setMediaState(Mail::MediaState::blocked);
        }
        const auto percent=zoomPercent(host->GetZoomLevel());
        if(Mail::load(ui_.zoomPercent)!=percent)Mail::store(ui_.zoomPercent,percent);
#if defined(ARMIX_BROWSER_NETWORK_PRIVACY)
        if(Mail::load(ui_.ready)&1)syncNetworkPrivacy();
#endif
        publish();
        CefPostDelayedTask(TID_UI,new Tick(this),shown_?16:100);
    }
private:
#if defined(ARMIX_BROWSER_NETWORK_PRIVACY)
    static constexpr bool networkResource(cef_resource_type_t kind) noexcept {
        return kind==RT_SCRIPT||kind==RT_IMAGE||kind==RT_XHR;
    }
    void syncNetworkPrivacy()noexcept{
        const auto prior=Mail::load(ui_.ready);
        const auto flags=baseReady|Mail::adFilterProtocol|Mail::adNetworkReceiptProtocol|
            (prior&(Mail::mediaStateMask|Mail::mediaTokenMask))|
            (static_cast<LONG64>(networkPrivacyBlocks_.load(std::memory_order_relaxed))<<Mail::adNetworkCountShift)|
            (networkPrivacyEnabled_.load(std::memory_order_acquire)?Mail::adFilterEnabled:0);
        if(prior!=flags)Mail::store(ui_.ready,flags);
    }
    std::atomic<bool> networkPrivacyEnabled_{false};
    std::atomic<unsigned> networkPrivacyBlocks_{0};
#endif
    enum class Capture { waiting, started, streaming, lost };
    static constexpr LONG64 baseReady=1|Mail::nativeKeyProtocol|Mail::pauseMediaProtocol|Mail::mediaToggleProtocol;
    void publishReady()noexcept{
        Mail::store(ui_.startupStage,5);
#if defined(ARMIX_BROWSER_AD_FILTER)
        Mail::store(ui_.ready,baseReady|Mail::adFilterProtocol);
#if defined(ARMIX_BROWSER_BRAVE_STANDARD)
        Mail::store(ui_.siteMasterAck,Mail::siteMasterReceipt(0,Mail::SiteMaster::available));
#endif
#elif defined(ARMIX_BROWSER_NETWORK_PRIVACY)
        syncNetworkPrivacy();
#else
        Mail::store(ui_.ready,baseReady);
#endif
    }
#if defined(ARMIX_BROWSER_AD_FILTER)
    bool isSiteExcepted(const std::string& mainUrl)const{
        const bool global=filterWanted_.load(std::memory_order_acquire);
        CefURLParts parts;
        const bool parsed=webUrl(mainUrl)&&CefParseURL(mainUrl,parts);
        return !siteExceptions_.enabled(parsed?CefString(&parts.host).ToString():std::string{},global);
    }
    bool wantYouTubePageScript()const noexcept{
#if defined(ARMIX_BROWSER_BRAVE_STANDARD)
        // Standard consumes actual signed-profile scriptlets synchronously in the renderer.
        // Do not combine them with the old hand-written YouTube page shim.
        return false;
#else
        return siteExceptions_.enabled("www.youtube.com",filterWanted_.load(std::memory_order_acquire));
#endif
    }
    void invalidateAdPageReceipt()noexcept{
        pageReceiptRequest_=0;pageReceipt_=0;
        const auto prior=Mail::load(ui_.ready);
        if(prior&Mail::adPageResultMask)Mail::store(ui_.ready,prior&~Mail::adPageResultMask);
    }
    void probeAdPage(CefRefPtr<CefBrowser> browser,const Mail::Event& event){
        if(pageReceiptRequest_||!wantYouTubePageScript()||pageLoading_)return;
        const auto frame=browser->GetMainFrame();
        if(!frame||!frame->IsValid())return;
        const std::string expected(event.text,strnlen(event.text,Mail::textSize));
        // Bind the explicit probe to this exact renderer address. No remote
        // debugging endpoint and no arbitrary script or data enters IPC.
        if(!expected.starts_with("https://www.youtube.com/")||frame->GetURL().ToString()!=expected)return;
        invalidateAdPageReceipt();
        const auto host=browser->GetHost();
        if(!mediaObservation_)mediaObservation_=host->AddDevToolsMessageObserver(this);
        if(!mediaObservation_)return;
        auto args=CefListValue::Create();args->SetSize(1);args->SetString(0,expected);
        auto value=CefValue::Create();value->SetList(args);
        const auto json=CefWriteJSON(value,JSON_WRITER_DEFAULT).ToString();
        if(json.empty())return;
        auto params=CefDictionaryValue::Create();
        params->SetString("expression",std::string(R"ARMIX(
            ((expected)=>{
                if(window!==window.top || location.href!==expected ||
                   location.origin!=='https://www.youtube.com')return 0;
                const r=window[Symbol.for('arsonmix.youtube.standard.v1')]?.receipt?.();
                if(r?.enabled!==true||!Number.isInteger(r.descriptors)||
                   r.descriptors<0||r.descriptors>65535)return 0;
                return r.descriptors>0?3:1;
            })(...
        )ARMIX")+json+")");
        params->SetBool("returnByValue",true);
        pageReceiptUrl_=expected;
        pageReceiptStarted_=GetTickCount64();
        pageReceiptRequest_=host->ExecuteDevToolsMethod(0,"Runtime.evaluate",params);
    }
    void setFilterWanted(bool enabled){
        invalidateAdPageReceipt();
        if(siteExceptions_.anyEnabled(enabled)&&!filterActive_.load(std::memory_order_acquire))pageFilterDeadline_=GetTickCount64()+400;
        pageFilterAttempts_=0;
        pageFilterRetryAt_=0;
        filterWanted_.store(enabled,std::memory_order_release);
#if defined(ARMIX_BROWSER_BRAVE_STANDARD)
        if(!enabled&&browser_)if(auto frame=browser_->GetMainFrame())frame->SendProcessMessage(PID_RENDERER,CefProcessMessage::Create(earlyScriptletSuspend));
#endif
        if(siteExceptions_.anyEnabled(enabled))armix_ad_filter_begin();
        configurePageFilter();
        syncAdFilter();
    }
    bool waitingForPageFilter(std::string_view url)const noexcept{
#if defined(ARMIX_BROWSER_BRAVE_STANDARD)
        // Reuse the existing 400 ms YouTube grace, never wait indefinitely
        // or pause an already-playing stream. Failed profiles proceed normally.
        const bool prepared=armix_ad_filter_standard_state()!=0;
        return holdYouTubeNavigation(url,siteExceptions_.enabled("www.youtube.com",filterWanted_.load(std::memory_order_acquire)),prepared,GetTickCount64(),pageFilterDeadline_);
#else
        return holdYouTubeNavigation(url,wantYouTubePageScript(),!pageFilterId_.empty(),GetTickCount64(),pageFilterDeadline_);
#endif
    }
    std::string cleanExplicitNavigation(std::string url) const {
#if defined(ARMIX_BROWSER_BRAVE_STANDARD)
        if(!filterActive_.load(std::memory_order_acquire)||url.size()>4096||url.find('?')==std::string::npos||isSiteExcepted(url))return url;
        CefURLParts parts;
        if(!CefParseURL(url,parts)||!CefString(&parts.username).empty()||!CefString(&parts.password).empty())return url;
        std::array<char,4096> clean{};
        const auto n=armix_ad_filter_standard_clean_navigation(1,url.data(),url.size(),clean.data(),clean.size());
        if(n&&n<=clean.size())return std::string(clean.data(),n);
#endif
        return url;
    }
    void flushFilterNavigation(){
        if(deferredFilterUrl_.empty()||waitingForPageFilter(deferredFilterUrl_))return;
        if(auto frame=browser_->GetMainFrame()){
            const auto url=std::move(deferredFilterUrl_);
            deferredFilterUrl_.clear();
            frame->LoadURL(url);
        }
    }
    void retryPageFilter()noexcept{
        // Only known failed submissions/replies are retried. Do not blindly
        // reissue an in-flight add: it may succeed and leak registrations.
        pageFilterRetryAt_=pageFilterAttempts_<3?GetTickCount64()+100*pageFilterAttempts_:0;
    }
    void configurePageFilter(){
#if defined(ARMIX_BROWSER_BRAVE_STANDARD)
        return; // Standard never installs the legacy YouTube-specific CDP shim.
#endif
        if(!browser_)return;
        auto host=browser_->GetHost();
        if(!mediaObservation_)mediaObservation_=host->AddDevToolsMessageObserver(this);
        if(!mediaObservation_){++pageFilterAttempts_;retryPageFilter();return;}
        // Turn off the active document immediately; the listener removal only
        // covers subsequent documents. No browser reload or transport action.
        const auto wanted=wantYouTubePageScript();
        if(!wanted){
            if(auto frame=browser_->GetMainFrame();frame&&webUrl(frame->GetURL().ToString()))
                frame->ExecuteJavaScript(
                    "if(location.origin==='https://www.youtube.com')window[Symbol.for('arsonmix.youtube.standard.v1')]?.(false);",
                    frame->GetURL(),0);
        }
        if(pageFilterRequest_)return;
        const bool registered=!pageFilterId_.empty();
        if(wanted==registered){
            pageFilterAttempts_=0;
            if(wanted){
                if(auto frame=browser_->GetMainFrame();frame&&webUrl(frame->GetURL().ToString()))
                    frame->ExecuteJavaScript(
                        "if(location.origin==='https://www.youtube.com')window[Symbol.for('arsonmix.youtube.standard.v1')]?.(true);",
                        frame->GetURL(),0);
            }
            return;
        }
        ++pageFilterAttempts_;
        auto params=CefDictionaryValue::Create();
        pageFilterAdding_=wanted;
        if(pageFilterAdding_){
            static constexpr char source[]=
#include "youtube_standard_script.inc"
            ;
            params->SetString("source", source);
            // Arm future documents and later playlist requests in the current document.
            // No reload or attempt to seek/skip an already playing ad.
            params->SetBool("runImmediately", true);
            pageFilterRequest_=host->ExecuteDevToolsMethod(0,"Page.addScriptToEvaluateOnNewDocument",params);
        }else{
            params->SetString("identifier",pageFilterId_);
            pageFilterRequest_=host->ExecuteDevToolsMethod(0,"Page.removeScriptToEvaluateOnNewDocument",params);
        }
        if(!pageFilterRequest_)retryPageFilter();
    }
    static int filterKind(cef_resource_type_t type)noexcept{
        // Main-frame navigation is a separate policy; legacy brokers keep script/image scope.
        if(type==RT_SCRIPT)return 1;
        if(type==RT_IMAGE)return 2;
#if defined(ARMIX_BROWSER_BRAVE_STANDARD)
        // Brave AdBlockEngine resource types, scoped to HTTP(S), with a verified request initiator.
        if(type==RT_MEDIA)return 3;
        if(type==RT_SUB_FRAME)return 8;
        if(type==RT_OBJECT)return 9;
        if(type==RT_SUB_RESOURCE)return 10;
        if(type==RT_FAVICON)return 2;
        if(type==RT_STYLESHEET)return 4;
        if(type==RT_FONT_RESOURCE)return 5;
        if(type==RT_XHR)return 6;
        if(type==RT_PING)return 7;
#endif
        return 0;
    }
    void syncAdFilter(){
#if defined(ARMIX_BROWSER_DOCUMENT_FILTER)
        const bool documents=webUrl(url_)&&!isSiteExcepted(url_)&&armix_ad_filter_document_ready()!=0;
        if(documents!=documentFilterActive_){
            documentFilterActive_=documents;
            clearDocumentGeneric();
            if(auto frame=browser_?browser_->GetMainFrame():nullptr;frame){
                auto message=CefProcessMessage::Create(documentRefresh);
                message->GetArgumentList()->SetBool(0,documents);
                frame->SendProcessMessage(PID_RENDERER,message);
            }
        }
#endif
#if defined(ARMIX_BROWSER_BRAVE_STANDARD)
        const auto state=siteExceptions_.anyEnabled(filterWanted_.load(std::memory_order_acquire))?armix_ad_filter_standard_state():0;
#else
        auto state=siteExceptions_.anyEnabled(filterWanted_.load(std::memory_order_acquire))?armix_ad_filter_state():0;
#if defined(ARMIX_BROWSER_DOCUMENT_FILTER)
        if(siteExceptions_.anyEnabled(filterWanted_.load(std::memory_order_acquire))&&armix_ad_filter_standard_ready())state=1;
#endif
#endif
        const auto active=siteExceptions_.anyEnabled(filterWanted_.load(std::memory_order_acquire))&&state==1;
        if(filterActive_.load(std::memory_order_relaxed)!=active)
            filterActive_.store(active,std::memory_order_release);
        const auto blocked=std::min(networkBlocks_.load(std::memory_order_relaxed),
                                    static_cast<std::uint64_t>(Mail::adNetworkCountMax));
        const auto pageFlags=
#if defined(ARMIX_BROWSER_BRAVE_STANDARD)
            (filterWanted_&&Mail::load(ui_.earlyScriptletAck)==static_cast<LONG64>(Mail::EarlyScriptlet::executed))?Mail::adPageScriptRegistered:0;
#else
            Mail::adPageReceiptProtocol|pageReceipt_;
#endif
        const auto flags=baseReady|Mail::adFilterProtocol|Mail::adNetworkReceiptProtocol|Mail::adSitePolicyProtocol|
            pageFlags|
            (static_cast<LONG64>(blocked)<<Mail::adNetworkCountShift)|
            (filterWanted_&&!pageFilterId_.empty()?Mail::adPageScriptRegistered:0)|(Mail::load(ui_.ready)&(Mail::mediaStateMask|Mail::mediaTokenMask))|(filterWanted_&&active?Mail::adFilterEnabled:
            !filterWanted_?0:state<0?Mail::adFilterFailed:Mail::adFilterPending);
        if(Mail::load(ui_.ready)!=flags)Mail::store(ui_.ready,flags);
    }
    ULONGLONG pageFilterDeadline_{};
    std::string deferredFilterUrl_;
    bool filterStartupArmed_{};
    ULONGLONG pageFilterRetryAt_{};
    unsigned pageFilterAttempts_{};
    int pageFilterRequest_{},pageReceiptRequest_{};
    ULONGLONG pageReceiptStarted_{};
    LONG64 pageReceipt_{};
    bool pageLoading_{};
    std::string pageReceiptUrl_;
#if defined(ARMIX_BROWSER_BRAVE_STANDARD)
    std::string earlyReceiptUrl_;
#endif
    bool pageFilterAdding_{};
    CefString pageFilterId_;
#if defined(ARMIX_BROWSER_DOCUMENT_FILTER)
    bool documentFilterActive_{};
    CefRefPtr<CefListValue> documentGenericExceptions_;
    std::string documentGenericNonce_,documentGenericUrl_;
    ULONGLONG documentGenericLast_{};
    std::vector<char> documentGenericBuffer_;
    void clearDocumentGeneric(){documentGenericExceptions_=nullptr;documentGenericNonce_.clear();documentGenericUrl_.clear();documentGenericLast_=0;}

#endif
    const SiteExceptions siteExceptions_; // Immutable; shared between CEF UI and IO.
    const bool phishingFixture_{};bool phishingEnabled_{},pendingPhishingWarning_{};ULONGLONG phishingNextExpiryCheck_{};
    void syncPhishingPreference(int token,int intent){
        using State=Mail::PhishingPolicy;
        constexpr auto pref="armix.phishing_domain_enabled";
        auto outcome=State::unsupported;
        if(armix_phishing_domains_ready()){
            auto context=browser_?browser_->GetHost()->GetRequestContext():nullptr;
            if(context&&context->HasPreference(pref)){
                auto value=context->GetPreference(pref);
                if(value&&value->GetType()==VTYPE_BOOL){
                    bool accepted=true;
                    if(intent==1||intent==2){
                        auto next=CefValue::Create();next->SetBool(intent==1);CefString error;
                        accepted=context->CanSetPreference(pref)&&context->SetPreference(pref,next,error);
                    }else if(intent!=0)accepted=false;
                    const auto actual=context->GetPreference(pref);
                    phishingEnabled_=actual&&actual->GetType()==VTYPE_BOOL&&actual->GetBool();
                    outcome=accepted?(phishingEnabled_?State::enabled:State::disabled):State::rejected;
                }
            }
        }else phishingEnabled_=false;
        Mail::store(ui_.phishingPolicyAck,Mail::phishingPolicyReceipt(token,outcome));
    }
    // Called only for actual network cancellations, on the CEF IO thread.
    // Never expose query, fragment, credentials, or a previous site's entries.
    void recordBlock(CefRefPtr<CefBrowser> browser,const std::string& url){
        networkBlocks_.fetch_add(1,std::memory_order_relaxed);
        if(!blockedLog_||!browser)return;
        auto top=browser->GetMainFrame();if(!top)return;
        CefURLParts site{},request{};
        if(!CefParseURL(top->GetURL(),site)||!CefParseURL(url,request))return;
        const auto host=CefString(&site.host).ToString();
        const auto scheme=CefString(&request.scheme).ToString();
        if(scheme!="http"&&scheme!="https")return;
        auto safe=scheme+"://"+CefString(&request.host).ToString();
        const auto port=CefString(&request.port).ToString();
        if(!port.empty())safe+=":"+port;
        const auto path=CefString(&request.path).ToString();
        const auto limit=armix::browser::BrowserBlockedRequests::urlCapacity;
        if(safe.size()+path.size()<limit)safe+=path;
        else if(safe.size()+4<limit)safe+="/...";
        blockedLog_->record(host,safe);
    }
    armix::browser::BrowserBlockedRequestsMailbox* blockedLog_{};
    std::atomic<bool> filterWanted_{}; // UI writer, IO reads global inheritance; overrides immutable.
    std::atomic<bool> filterActive_{};
    std::atomic<std::uint64_t> networkBlocks_{}; // broker lifetime; increment on actual cancellation only
#if defined(ARMIX_BROWSER_BRAVE_STANDARD)
    std::atomic<std::uint64_t> networkReplacements_{};
#endif
#endif
    void captureStopped()noexcept{
        if(awaitPrearmedCapture_)capture_.store(Capture::lost);
        audio_.transition(false);
    }
    void readGeometry(LONG64 geom)noexcept{
        lastGeometry_=geom;
        width_=std::clamp(int(geom&0xffff),1,Mail::maxWidth);
        height_=std::clamp(int((geom>>16)&0xffff),1,Mail::maxHeight);
        scale_=std::clamp(float(geom>>32)/1000.f,.5f,3.f);
    }
    void publish(){
        if(!shown_||!publishPending_||view_.empty()||!ui_.tryFrame())return;
        std::memcpy(ui_.pixels,view_.data(),view_.size()*sizeof(std::uint32_t));
        if(popupShown_&&!popup_.empty()){
            const int x=int(std::lround(popupRect_.x*scale_)),y=int(std::lround(popupRect_.y*scale_));
            for(int row=0;row<popupH_;++row){
                if(y+row<0||y+row>=viewH_)continue;
                const int left=std::max(0,-x),right=std::min(popupW_,viewW_-x);
                if(right>left)std::memcpy(ui_.pixels+std::size_t(y+row)*viewW_+x+left,
                    popup_.data()+std::size_t(row)*popupW_+left,std::size_t(right-left)*4);
            }
        }
        ui_.frameWidth=viewW_;ui_.frameHeight=viewH_;
        const auto n=std::min(paintedUrl_.size(),std::size_t(Mail::textSize-1));
        std::memcpy(ui_.url,paintedUrl_.data(),n);ui_.url[n]=0;
        InterlockedIncrement64(&ui_.frameSerial);ui_.releaseFrame();publishPending_=false;
    }
    static void pausePageMedia(const CefRefPtr<CefBrowser>& browser){
        // In-page pause preserves the retained URL and current playback position.
        // A constant script has no page-to-native messaging or arbitrary eval input.
        constexpr char pause[]=R"JS(document.querySelectorAll('video,audio').forEach(media=>{
    if(!media.paused)media.pause();
});)JS";
        std::vector<CefString> frames;
        browser->GetFrameIdentifiers(frames);
        for(const auto& id:frames)
            if(auto frame=browser->GetFrameByIdentifier(id);frame&&frame->IsValid())
                frame->ExecuteJavaScript(pause,frame->GetURL(),0);
    }
    void setMediaState(Mail::MediaState state)noexcept{
        const auto flags=Mail::load(ui_.ready);
        if(flags&Mail::mediaToggleProtocol)
            Mail::store(ui_.ready,(flags&~(Mail::mediaStateMask|Mail::mediaTokenMask))|
                Mail::mediaStateBits(state)|(LONG64(mediaToken_)<<Mail::mediaTokenShift));
    }
    void togglePageMedia(const CefRefPtr<CefBrowser>& b,const Mail::Event& e){
        if(mediaRequest_||e.a<=0)return;
        mediaToken_=e.a;
        const auto frame=b->GetMainFrame();
        const std::string expected(e.text,strnlen(e.text,Mail::textSize));
        if(!frame||!frame->IsValid()||!webUrl(expected)||frame->GetURL().ToString()!=expected){
            setMediaState(Mail::MediaState::unavailable);return;
        }
        auto host=b->GetHost();
        if(!mediaObservation_)mediaObservation_=host->AddDevToolsMessageObserver(this);
        if(!mediaObservation_){setMediaState(Mail::MediaState::blocked);return;}
        // In-process CEF API, not a remote debugging endpoint. Static code
        // receives the exact URL as JSON data and rechecks it in the renderer.
        auto arguments=CefListValue::Create();
        arguments->SetSize(1);
        arguments->SetString(0,expected);
        auto value=CefValue::Create();
        value->SetList(arguments);
        const auto json=CefWriteJSON(value,JSON_WRITER_DEFAULT).ToString();
        if(json.empty()){setMediaState(Mail::MediaState::blocked);return;}
        auto parameters=CefDictionaryValue::Create();
        parameters->SetString("expression",std::string(armix::browser::browserMediaToggleScript)+"(..."+json+")");
        parameters->SetBool("awaitPromise",true);
        parameters->SetBool("returnByValue",true);
        mediaStarted_=GetTickCount64();
        mediaRequest_=host->ExecuteDevToolsMethod(0,"Runtime.evaluate",parameters);
        setMediaState(mediaRequest_?Mail::MediaState::pending:Mail::MediaState::blocked);
    }
    void dispatch(const Mail::Event& e){
#if defined(ARMIX_BROWSER_AD_FILTER)
        if(e.op==Mail::Op::navigate||e.op==Mail::Op::back||e.op==Mail::Op::forward||e.op==Mail::Op::reload)pendingPhishingWarning_=false;
#endif
        auto b=browser_;if(!b)return;auto h=b->GetHost();
        using O=Mail::Op;
        CefMouseEvent mouse;mouse.x=e.a;mouse.y=e.b;mouse.modifiers=e.modifiers;
        switch(e.op){
            case O::navigate: {
                std::string url(e.text,strnlen(e.text,Mail::textSize));
                if(!webUrl(url))break;
#if defined(ARMIX_BROWSER_AD_FILTER)
                if(e.a==1)url=cleanExplicitNavigation(std::move(url));
                if(waitingForPageFilter(url)){deferredFilterUrl_=std::move(url);break;}
                deferredFilterUrl_.clear();
#endif
                b->GetMainFrame()->LoadURL(url);break;
            }
            case O::back:if(b->CanGoBack())b->GoBack();break;
            case O::forward:if(b->CanGoForward())b->GoForward();break;
            case O::reload:b->Reload();break;
            case O::pauseMedia:pausePageMedia(b);break;
            case O::toggleMedia:togglePageMedia(b,e);break;
            case O::probeAdPage:
#if defined(ARMIX_BROWSER_AD_FILTER)
                probeAdPage(b,e);
#endif
                break;
            case O::phishingPolicy:{
#if defined(ARMIX_BROWSER_AD_FILTER)
                if(e.a>0)syncPhishingPreference(e.a,e.b);
#endif
                break;
            }
            case O::cookiePolicy:{
                // Chromium 156 CookieSettings observes this integer preference.
                // Independent explicit profile setting; not site exceptions.
                using State=Mail::CookiePolicy;
                constexpr auto pref="profile.cookie_controls_mode";
                constexpr int blockThirdParty=1,normalDefault=2,legacyOff=0;
                auto result=State::rejected;
                const int token=e.a;
                if(token>0&&(e.b==0||e.b==1||e.b==2)){
                    if(auto context=h->GetRequestContext();context&&context->HasPreference(pref)){
                        const auto mode=[&]{
                            const auto value=context->GetPreference(pref);
                            return value&&value->GetType()==VTYPE_INT?value->GetInt():-1;
                        };
                        const auto prior=mode();
                        const bool writable=context->CanSetPreference(pref);
                        bool accepted=true;
                        if(e.b!=0){
                            accepted=writable&&((e.b==1&&(prior==normalDefault||prior==legacyOff))||
                                                       (e.b==2&&prior==blockThirdParty));
                            if(accepted){
                                CefRefPtr<CefValue> value;
                                if(e.b==1){value=CefValue::Create();value->SetInt(blockThirdParty);}
                                // Null resets to the actual Chromium profile default.
                                // Never change site cookie exceptions or clear data.
                                CefString error;
                                accepted=context->SetPreference(pref,value,error);
                            }
                        }
                        const auto readback=mode();
                        if(accepted&&readback==blockThirdParty)
                            result=writable?State::blocked:State::lockedBlocked;
                        else if(accepted&&(readback==normalDefault||readback==legacyOff))
                            result=writable?State::normal:State::lockedNormal;
                    }
                }
                if(token>0)Mail::store(ui_.cookiePolicyAck,Mail::cookiePolicyReceipt(token,result));
                break;
            }
            case O::scriptPolicy:{
                // Read/modify/readback only the explicitly named current HTTP(S)
                // top-level origin. Never change a default or trigger navigation.
                using State=Mail::ScriptPolicy;
                auto result=State::rejected;
                const auto frame=b->GetMainFrame();
                const auto token=e.a;
                const auto url=std::string(e.text,strnlen(e.text,Mail::textSize));
                CefURLParts parts;
                if(token>0&&(e.b==0||e.b==1||e.b==2)&&frame&&
                   url==frame->GetURL().ToString()&&webUrl(url)&&CefParseURL(url,parts)&&
                   !CefString(&parts.host).empty()&&CefString(&parts.username).empty()&&CefString(&parts.password).empty()){
                    if(auto context=h->GetRequestContext()){
                        constexpr auto type=CEF_CONTENT_SETTING_TYPE_JAVASCRIPT;
                        const auto prior=context->GetContentSetting(url,url,type);
                        if(e.b==1&&prior==CEF_CONTENT_SETTING_VALUE_ALLOW)context->SetContentSetting(url,url,type,CEF_CONTENT_SETTING_VALUE_BLOCK);
                        // Reset our per-site exception to the browser default;
                        // do not override a browser/enterprise block with Allow.
                        if(e.b==2&&prior==CEF_CONTENT_SETTING_VALUE_BLOCK)context->SetContentSetting(url,url,type,CEF_CONTENT_SETTING_VALUE_DEFAULT);
                        const auto readback=context->GetContentSetting(url,url,type);
                        if(readback==CEF_CONTENT_SETTING_VALUE_BLOCK)result=State::blocked;
                        else if(readback==CEF_CONTENT_SETTING_VALUE_ALLOW)result=State::allowed;
                    }
                }
                if(token>0)Mail::store(ui_.scriptPolicyAck,Mail::scriptPolicyReceipt(token,result));
                break;
            }
            case O::siteMasterPolicy:{
#if defined(ARMIX_BROWSER_BRAVE_STANDARD)
                using State=Mail::SiteMaster;using Override=SiteExceptions::Override;
                auto result=State::rejected;
                const auto frame=b->GetMainFrame();
                const auto url=std::string(e.text,strnlen(e.text,Mail::textSize));
                CefURLParts parts;
                if(e.a>0&&frame&&url==frame->GetURL().ToString()&&webUrl(url)&&CefParseURL(url,parts)){
                    const auto site=CefString(&parts.host).ToString();
                    const auto rule=siteExceptions_.overrideFor(site);
                    if(!siteExceptions_.enabled(site,filterWanted_.load(std::memory_order_acquire)))
                        result=rule==Override::off?State::explicitOff:State::inheritedOff;
                    else if(filterActive_.load(std::memory_order_acquire))
                        result=rule==Override::on?State::explicitOn:State::inheritedOn;
                    else result=armix_ad_filter_standard_state()<0?State::failed:State::pending;
                }
                if(e.a>0)Mail::store(ui_.siteMasterAck,Mail::siteMasterReceipt(e.a,result));
#endif
                break;
            }
            case O::setAdFilter:
#if defined(ARMIX_BROWSER_AD_FILTER)
                setFilterWanted(e.a!=0);
#elif defined(ARMIX_BROWSER_NETWORK_PRIVACY)
                networkPrivacyEnabled_.store(e.a!=0,std::memory_order_release);
                syncNetworkPrivacy();
#endif
                break;
            case O::mouseMove:case O::mouseLeave:h->SendMouseMoveEvent(mouse,e.op==O::mouseLeave);break;
            case O::mouseDown:case O::mouseUp:h->SendMouseClickEvent(mouse,e.c==2?MBT_RIGHT:e.c==1?MBT_MIDDLE:MBT_LEFT,e.op==O::mouseUp,std::clamp(e.d,1,3));break;
            case O::wheel:h->SendMouseWheelEvent(mouse,e.c,e.d);break;
            case O::focus:h->SetFocus(e.a!=0);break;
            case O::zoom:{
                const auto target=nextZoom(zoomPercent(h->GetZoomLevel()),e.a);
                h->SetZoomLevel(std::log(double(target)/100.)/std::log(1.2));break;
            }
            case O::key:{
                CefKeyEvent k;k.modifiers=e.modifiers;k.windows_key_code=e.a;
                if(e.c!=int(Mail::KeyPhase::legacy)){
                    switch(static_cast<Mail::KeyPhase>(e.c)){
                        case Mail::KeyPhase::down:k.type=KEYEVENT_RAWKEYDOWN;break;
                        case Mail::KeyPhase::text:
                            if(e.a<=0||e.a>0xffff)return;
                            k.type=KEYEVENT_CHAR;k.character=static_cast<char16_t>(e.a);k.unmodified_character=k.character;
                            break;
                        case Mail::KeyPhase::up:k.type=KEYEVENT_KEYUP;break;
                        default:return;
                    }
                    k.native_key_code=e.b;k.is_system_key=e.d!=0;
                    h->SendKeyEvent(k);break;
                }
                k.native_key_code=int(MapVirtualKeyW(static_cast<UINT>(e.a),MAPVK_VK_TO_VSC)<<16)|1;
                k.type=KEYEVENT_RAWKEYDOWN;h->SendKeyEvent(k);
                if(e.b&&!(e.modifiers&(EVENTFLAG_CONTROL_DOWN|EVENTFLAG_ALT_DOWN))){
                    k.type=KEYEVENT_CHAR;k.windows_key_code=e.b;k.character=static_cast<char16_t>(e.b);k.unmodified_character=k.character;h->SendKeyEvent(k);
                }
                k.type=KEYEVENT_KEYUP;k.windows_key_code=e.a;k.native_key_code|=0xc0000000;h->SendKeyEvent(k);break;
            }
        }
    }
    Mail& ui_;Pcm& audio_;HANDLE parent_;CefRefPtr<CefBrowser> browser_;
    CefRefPtr<CefRegistration> mediaObservation_;
    int mediaRequest_{},mediaToken_{};
    ULONGLONG mediaStarted_{};
    std::string pendingInitialUrl_;
    const bool awaitPrearmedCapture_;
    [[maybe_unused]] const bool filterAtStartup_;
    std::atomic<Capture> capture_{Capture::waiting};
    ULONGLONG captureDeadline_=0;
    LONG64 lastGeometry_=-1;int width_=800,height_=600;float scale_=1;
    bool shown_=true,popupShown_=false,publishPending_=false;
    int viewW_{},viewH_{},popupW_{},popupH_{};CefRect popupRect_;
    std::vector<std::uint32_t> view_,popup_;std::string url_,paintedUrl_;
    IMPLEMENT_REFCOUNTING(WorkspaceClient);
};
Tick::Tick(CefRefPtr<WorkspaceClient> c):client_(c){}
void Tick::Execute(){client_->tick();}
class WorkspaceApp final:public CefApp,public CefBrowserProcessHandler{
public:
    WorkspaceApp(Mail& ui,Pcm& audio,HANDLE parent,bool fixture,bool resumeFixture,bool filterOnLaunch
#if defined(ARMIX_BROWSER_AD_FILTER)
                 ,SiteExceptions exceptions,armix::browser::BrowserBlockedRequestsMailbox* blockedLog
#endif
                 )
        :ui_(ui),audio_(audio),parent_(parent),fixture_(fixture),resumeFixture_(fixture&&resumeFixture),
         filterOnLaunch_(filterOnLaunch)
#if defined(ARMIX_BROWSER_AD_FILTER)
         ,siteExceptions_(std::move(exceptions)),blockedLog_(blockedLog)
#endif
         {}
    CefRefPtr<CefBrowserProcessHandler> GetBrowserProcessHandler()override{return this;}
#if defined(ARMIX_BROWSER_AD_FILTER)
    void OnRegisterCustomPreferences(cef_preferences_type_t type,CefRawPtr<CefPreferenceRegistrar> registrar)override{
        if(type==CEF_PREFERENCES_TYPE_REQUEST_CONTEXT){auto value=CefValue::Create();value->SetBool(true);registrar->AddPreference("armix.phishing_domain_enabled",value);}
    }
#endif
#if defined(ARMIX_CEF_PREARM_QUALIFICATION)
    void OnBeforeCommandLineProcessing(const CefString& type,CefRefPtr<CefCommandLine> command)override{
        if(type.empty())command->AppendSwitch("armix-prearm-audio-capture");
    }
#endif
    void OnContextInitialized()override{
        Mail::store(ui_.startupStage,3);
        // CEF parser helpers can depend on Chromium FeatureList. Never call
        // them before CefInitialize, including for offline smoke fixtures.
        constexpr char fixture[]=R"HTML(<!doctype html><style>html,body{margin:0;width:100%;height:100%;background:#223344}input{position:absolute;left:10px;top:10px}</style><input id="typing" aria-label="Keyboard smoke"><script>
let a;
const field=document.querySelector('#typing');
field.addEventListener('keyup',e=>{
    if(e.key==='Escape')document.body.style.background=field.value==='ook!'?'#5f2070':'#d01010';
});
addEventListener('click',e=>{
    if(e.target===field)return;
    document.body.style.background='#008040';a=new AudioContext();a.resume().then(()=>{let o=a.createOscillator(),g=a.createGain();o.frequency.value=440;g.gain.value=.1;o.connect(g);g.connect(a.destination);o.start();o.stop(a.currentTime+5);});
});
</script>)HTML";
        constexpr char resumeFixture[]=R"HTML(<!doctype html><style>html,body{margin:0;width:100%;height:100%;background:#223344}</style><script>
let context;
addEventListener('click',async()=>{
    context ??= new AudioContext({sampleRate:48000});
    await context.resume();
    const sampleRate=context.sampleRate;
    const buffer=context.createBuffer(2,sampleRate,sampleRate);
    for(let channel=0;channel<2;++channel){
        const data=buffer.getChannelData(channel);
        for(let i=0;i<data.length;++i)data[i]=i%96<48?.16:-.16;
    }
    const audio=context.createBufferSource();
    audio.buffer=buffer;audio.connect(context.destination);audio.start();
});
</script>)HTML";
        const auto initial=fixture_?
            "data:text/html;base64,"+CefBase64Encode(resumeFixture_?resumeFixture:fixture,
                resumeFixture_?sizeof(resumeFixture)-1:sizeof(fixture)-1).ToString():std::string("https://www.youtube.com/");
        CefWindowInfo win;win.SetAsWindowless(nullptr);win.runtime_style=CEF_RUNTIME_STYLE_ALLOY;
        CefBrowserSettings settings;settings.windowless_frame_rate=30;
        settings.background_color=CefColorSetARGB(255,20,25,29);
        auto context=CefRequestContext::GetGlobalContext();
        if(context)context->SetChromeColorScheme(CEF_COLOR_VARIANT_DARK,0);
        Mail::store(ui_.startupStage,4);
#if defined(ARMIX_CEF_PREARM_QUALIFICATION)
        // Only a runtime compiled with the pinned CEF patch will send packets
        // before a page plays. Stock runtimes can't accidentally pass this.
        if(!CefBrowserHost::CreateBrowser(win,new WorkspaceClient(ui_,audio_,parent_,initial),"",settings,nullptr,context))CefQuitMessageLoop();
#else
        bool startFilter=false;
#if defined(ARMIX_BROWSER_AD_FILTER)
        startFilter=filterOnLaunch_&&!fixture_;
#elif defined(ARMIX_BROWSER_NETWORK_PRIVACY)
        startFilter=filterOnLaunch_&&!fixture_;
#endif
        CefRefPtr<CefDictionaryValue> extra;
#if defined(ARMIX_BROWSER_BRAVE_STANDARD)
        extra=CefDictionaryValue::Create();
        const auto exclusions=siteExceptions_.serialize();
        extra->SetString("armix-early-exceptions",std::string(exclusions.view()));
        extra->SetBool("armix-early-scriptlets",siteExceptions_.anyEnabled(startFilter));
        extra->SetBool("armix-early-default",startFilter);
#endif
        if(!CefBrowserHost::CreateBrowser(win,new WorkspaceClient(ui_,audio_,parent_,{},startFilter
#if defined(ARMIX_BROWSER_AD_FILTER)
             ,siteExceptions_,fixture_,blockedLog_
#endif
             ),
#if defined(ARMIX_BROWSER_AD_FILTER)
            (startFilter||(!fixture_&&siteExceptions_.anyEnabled(false)))?std::string("about:blank"):initial,
#else
            initial,
#endif
            settings,extra,context))CefQuitMessageLoop();
#endif
    }
private:
    Mail& ui_;Pcm& audio_;HANDLE parent_;bool fixture_,resumeFixture_;
    [[maybe_unused]] bool filterOnLaunch_;
#if defined(ARMIX_BROWSER_AD_FILTER)
    SiteExceptions siteExceptions_;
    armix::browser::BrowserBlockedRequestsMailbox* blockedLog_{};
#endif
    IMPLEMENT_REFCOUNTING(WorkspaceApp);
};
}
CEF_BOOTSTRAP_EXPORT int RunWinMain(HINSTANCE instance,LPWSTR,int,void* sandbox,cef_version_info_t*){
    if(!sandbox)return 2;
    CefMainArgs args(instance);
#if defined(ARMIX_BROWSER_DOCUMENT_FILTER)
    const int child=CefExecuteProcess(args,new DocumentFilterRenderApp,sandbox);
#else
    const int child=CefExecuteProcess(args,nullptr,sandbox);
#endif
    if(child>=0)return child;
    auto cmd=CefCommandLine::CreateCommandLine();cmd->InitFromString(GetCommandLineW());
    armix::browser::BrowserViewportMapping viewport;armix::browser::BrowserPcmMapping pcm;
    if(!viewport.open(cmd->GetSwitchValue("armix-ui-map").ToWString().c_str())||
       !pcm.open(cmd->GetSwitchValue("armix-pcm-map").ToWString().c_str()))return 3;
    Mail::store(viewport.get()->startupStage,1);
#if defined(ARMIX_BROWSER_AD_FILTER)
    armix::browser::BrowserBlockedRequestsMapping blockedLog;
    (void)blockedLog.open(cmd->GetSwitchValue("armix-ui-map").ToWString().c_str());
#endif
    const auto pidText=cmd->GetSwitchValue("armix-parent-pid").ToWString();
    wchar_t* end=nullptr;const auto pid=wcstoul(pidText.c_str(),&end,10);
    if(!pid||!end||*end)return 3;
    auto parent=OpenProcess(SYNCHRONIZE,FALSE,pid);if(!parent)return 4;
    CefSettings settings;settings.no_sandbox=false;settings.windowless_rendering_enabled=true;
    const auto log=cmd->GetSwitchValue("armix-log-file");
    if(!log.empty()){CefString(&settings.log_file)=log;settings.log_severity=LOGSEVERITY_INFO;}
    const auto profile=cmd->GetSwitchValue("armix-profile");
    if(!profile.empty()){CefString(&settings.root_cache_path)=profile;CefString(&settings.cache_path)=profile;}
#if defined(ARMIX_BROWSER_AD_FILTER)
    const auto startupSitePolicy=readSiteExceptions(profile);
#endif
#if defined(ARMIX_BROWSER_BRAVE_STANDARD)
    if(startupSitePolicy.anyEnabled(cmd->HasSwitch("armix-block-ads")))armix_ad_filter_begin();
#endif
    Mail::store(viewport.get()->startupStage,2);
    if(!CefInitialize(args,settings,new WorkspaceApp(*viewport.get(),*pcm.get(),parent,cmd->HasSwitch("armix-workspace-fixture"),
        cmd->HasSwitch("armix-workspace-resume-fixture"),cmd->HasSwitch("armix-block-ads")
#if defined(ARMIX_BROWSER_AD_FILTER)
        ,startupSitePolicy,blockedLog.get()
#endif
        ),sandbox)){CloseHandle(parent);return 5;}
    CefRunMessageLoop();CefShutdown();CloseHandle(parent);return 0;
}

