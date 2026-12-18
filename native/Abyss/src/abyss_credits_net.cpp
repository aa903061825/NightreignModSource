#include "abyss_credits.h"
#include "online_config.h"
#include <winhttp.h>
#include <array>
#include <algorithm>
#include <atomic>
#pragma comment(lib, "winhttp.lib")

namespace abyss_credits {
namespace {
struct Handle {
    HINTERNET h=nullptr;
    ~Handle(){if(h)WinHttpCloseHandle(h);}
};
struct Request {
    HANDLE wake=CreateEventW(nullptr,FALSE,FALSE,nullptr),closed=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    std::atomic<DWORD> status{0},count{0};
    ULONGLONG deadline=GetTickCount64()+8000;
    ~Request(){if(wake)CloseHandle(wake);if(closed)CloseHandle(closed);}
    static void CALLBACK Callback(HINTERNET,DWORD_PTR context,DWORD status,void* info,DWORD length) {
        auto* self=reinterpret_cast<Request*>(context);if(!self)return;
        if(status==WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING){SetEvent(self->closed);return;}
        if(status==WINHTTP_CALLBACK_STATUS_DATA_AVAILABLE&&length==sizeof(DWORD))self->count=*static_cast<DWORD*>(info);
        if(status==WINHTTP_CALLBACK_STATUS_READ_COMPLETE)self->count=length;
        if(status==WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE||status==WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE||
           status==WINHTTP_CALLBACK_STATUS_DATA_AVAILABLE||status==WINHTTP_CALLBACK_STATUS_READ_COMPLETE||status==WINHTTP_CALLBACK_STATUS_REQUEST_ERROR){
            self->status.store(status,std::memory_order_release);SetEvent(self->wake);
        }
    }
    bool Wait(DWORD expected) {
        for(;;){
            DWORD have=status.load(std::memory_order_acquire);
            if(have==expected){status=0;return true;}
            if(have==WINHTTP_CALLBACK_STATUS_REQUEST_ERROR)return false;
            const ULONGLONG now=GetTickCount64();if(now>=deadline)return false;
            if(WaitForSingleObject(wake,DWORD(deadline-now))!=WAIT_OBJECT_0)return false;
        }
    }
};
bool Get(const wchar_t* host,INTERNET_PORT port,const wchar_t* path,std::vector<Supporter>& out) {
    // Only the worker touches WinHTTP. One absolute eight-second deadline covers
    // DNS, TLS, headers and the entire bounded body, including a trickling server.
    Handle session{WinHttpOpen(L"EldenNR-Abyss-Credits/1",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,WINHTTP_FLAG_ASYNC)};
    if(!session.h)return false;
    WinHttpSetTimeouts(session.h,8000,8000,8000,8000);
    Handle connection{WinHttpConnect(session.h,host,port,0)};if(!connection.h)return false;
    HINTERNET request=WinHttpOpenRequest(connection.h,L"GET",path,nullptr,
        WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE);
    if(!request)return false;
    Request state;
    if(!state.wake||!state.closed){WinHttpCloseHandle(request);return false;}
    DWORD redirects=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(request,WINHTTP_OPTION_REDIRECT_POLICY,&redirects,sizeof(redirects));
    DWORD_PTR context=reinterpret_cast<DWORD_PTR>(&state);
    if(!WinHttpSetOption(request,WINHTTP_OPTION_CONTEXT_VALUE,&context,sizeof(context))||
       WinHttpSetStatusCallback(request,&Request::Callback,WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS|WINHTTP_CALLBACK_FLAG_HANDLES,0)==WINHTTP_INVALID_STATUS_CALLBACK){WinHttpCloseHandle(request);return false;}
    bool ok=false;
    std::string body;
    std::array<char,16384> buf{};
    do{
        if(!WinHttpSendRequest(request,WINHTTP_NO_ADDITIONAL_HEADERS,0,WINHTTP_NO_REQUEST_DATA,0,0,context)||!state.Wait(WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE))break;
        if(!WinHttpReceiveResponse(request,nullptr)||!state.Wait(WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE))break;
        DWORD code=0,bytes=sizeof(code);
        if(!WinHttpQueryHeaders(request,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,WINHTTP_HEADER_NAME_BY_INDEX,&code,&bytes,WINHTTP_NO_HEADER_INDEX)||code!=200)break;
        for(;;){
            if(!WinHttpQueryDataAvailable(request,nullptr)||!state.Wait(WINHTTP_CALLBACK_STATUS_DATA_AVAILABLE))break;
            const DWORD available=state.count.load();
            if(!available){ok=Parse(body,out);break;}
            const DWORD want=std::min<DWORD>(available,DWORD(buf.size()));
            if(!WinHttpReadData(request,buf.data(),want,nullptr)||!state.Wait(WINHTTP_CALLBACK_STATUS_READ_COMPLETE))break;
            DWORD got=state.count.load();if(!got||body.size()+got>1024*1024)break;
            body.append(buf.data(),got);
        }
    }while(false);
    WinHttpCloseHandle(request);
    // HANDLE_CLOSING is the last callback: buffers and context must outlive it,
    // including when the deadline cancelled a request still in DNS/TLS/read.
    WaitForSingleObject(state.closed,INFINITE);
    return ok;
}
}
bool FetchLive(std::vector<Supporter>& out) {
    out.clear();
    const auto url = abyss_online::HttpsUrl(L"Credits");
    if (url.empty()) return false;
    URL_COMPONENTS u{sizeof u};
    wchar_t host[256]{}, path[2048]{}, extra[2048]{};
    u.lpszHostName=host; u.dwHostNameLength=256;
    u.lpszUrlPath=path; u.dwUrlPathLength=2048;
    u.lpszExtraInfo=extra; u.dwExtraInfoLength=2048;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &u) || u.nScheme!=INTERNET_SCHEME_HTTPS || !host[0]) return false;
    const auto resource = std::wstring(path[0] ? path : L"/") + extra;
    return Get(host,u.nPort,resource.c_str(),out);
}
}
