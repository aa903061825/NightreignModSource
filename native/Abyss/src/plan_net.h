// Optional plan service. Local plan files work without any network configuration.
#include "online_config.h"
#pragma once
#include <windows.h>
#include <winhttp.h>
#include <atomic>
#include <ctime>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#pragma comment(lib, "winhttp.lib")

namespace plan_net {

struct Link { std::wstring site; std::string pass; bool ok = false; std::wstring ini; std::string cache; };
// Ignore missing, truncated or nearly expired settings.
inline Link ReadLink(const std::wstring& ini) {
    Link l;
    if (!abyss_online::Enabled(ini, L"Plans")) return l;
    wchar_t site[256]{}, pass[4096]{}, exp[32]{};
    if (GetPrivateProfileStringW(L"Plans", L"site", L"", site, 256, ini.c_str()) >= 256-1) return l;
    if (GetPrivateProfileStringW(L"Plans", L"pass", L"", pass, 4096, ini.c_str()) >= 4096-1) return l;
    if (GetPrivateProfileStringW(L"Plans", L"expires", L"0", exp, 32, ini.c_str()) >= 32-1) return l;
    const long long until = _wtoi64(exp);
    if (!site[0] || !pass[0] || until <= static_cast<long long>(time(nullptr)) + 60) return l;
    if (wcsncmp(site, L"https://", 8) != 0) return l;
    l.site = site;
    for (const wchar_t* p = pass; *p; ++p) {   // base64url + '.' + hex: anything else is not a pass
        const wchar_t c = *p;
        if (!((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L'-' || c == L'_' || c == L'.')) return Link{};
        l.pass.push_back(char(c));
    }
    wchar_t key[34]{};
    if (GetPrivateProfileStringW(L"Plans", L"cache", L"", key, 34, ini.c_str()) == 32 &&
        wcsspn(key, L"0123456789abcdef") == 32)
        for (int i=0;i<32;++i) l.cache.push_back(static_cast<char>(key[i]));
    l.ini = ini;
    l.ok = true;
    return l;
}

// One POST to the community site (<site>/api/plans/<route>) on a worker thread; the page polls Take() each frame.
//   save: 上传 a plan as a draft of the account;  game: the account's plans and favourites, "m|f<TAB>code<TAB>title" lines.
class Post {
public:
    bool Busy() const { return job_ && job_->state.load(std::memory_order_acquire) == 1; }
    // Starts the POST; false when one is running.
    bool Start(const Link& link, const wchar_t* route, std::string body) {
        if (Busy() || !link.ok) return false;
        auto job = std::make_shared<Job>();
        job->state = 1;
        job_ = job;
        std::thread([job, link, at = std::wstring(route), body = std::move(body)] {
            Run(*job, link.site, at, body);
            // LAN may block WinHTTP in the game. Only the read route may fall back to this session's cache.
            if (at == L"game" && !link.cache.empty()) {
                if (job->status == 0) ReadCache(*job, link);
                if (ReadLink(link.ini).cache != link.cache) {
                    job->reply.clear();
                    job->status = 200; // signed out or switched while the request was in flight
                }
            }
            job->state.store(2, std::memory_order_release);
        }).detach();
        return true;
    }
    // The finished request's HTTP status (0 = no answer), once; -1 while none has finished. reply: its body (at most 256 KB).
    int Take(std::string* reply = nullptr) {
        if (!job_ || job_->state.load(std::memory_order_acquire) != 2) return -1;
        const int s = job_->status;
        if (reply) *reply = std::move(job_->reply);
        job_.reset();
        return s;
    }
private:
    struct Job { std::atomic<int> state{0}; int status = 0; std::string reply; };
    std::shared_ptr<Job> job_;
    static void ReadCache(Job& job, const Link& link) {
        FILE* f = nullptr;
        if (_wfopen_s(&f, (link.ini + L".cache").c_str(), L"rb") || !f) return;
        char prefix[33]{};
        if (fread(prefix, 1, sizeof prefix, f) == sizeof prefix && prefix[32] == '\n'
            && link.cache.compare(0, 32, prefix, 32) == 0) {
            constexpr size_t cap = 256u << 10;
            std::string data(cap + 1, '\0');
            const auto n = fread(data.data(), 1, data.size(), f);
            if (n <= cap && !ferror(f)) { data.resize(n); job.reply = std::move(data); job.status = 200; }
        }
        fclose(f);
    }
    struct H { HINTERNET h = nullptr; ~H() { if (h) WinHttpCloseHandle(h); } };
    static void Run(Job& job, const std::wstring& site, const std::wstring& route, const std::string& body) {
        URL_COMPONENTS u{sizeof u};
        wchar_t host[256]{}, path[1024]{};
        u.lpszHostName = host; u.dwHostNameLength = 256; u.lpszUrlPath = path; u.dwUrlPathLength = 1024;
        if (!WinHttpCrackUrl(site.c_str(), 0, 0, &u) || u.nScheme != INTERNET_SCHEME_HTTPS) return;
        std::wstring at = path;
        while (!at.empty() && at.back() == L'/') at.pop_back();
        at += L"/api/plans/" + route;
        H s, c, r;
        s.h = WinHttpOpen(L"EldenNR-Abyss/1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!s.h) return;
        WinHttpSetTimeouts(s.h, 8000, 8000, 10000, 10000);
        c.h = WinHttpConnect(s.h, host, u.nPort, 0);
        if (!c.h) return;
        r.h = WinHttpOpenRequest(c.h, L"POST", at.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (!r.h) return;
        DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        if (!WinHttpSetOption(r.h, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof redirects)) return;
        static const wchar_t kHead[] = L"Content-Type: application/json\r\n";
        if (!WinHttpSendRequest(r.h, kHead, DWORD(-1), const_cast<char*>(body.data()), DWORD(body.size()), DWORD(body.size()), 0)) return;
        if (!WinHttpReceiveResponse(r.h, nullptr)) return;
        DWORD status = 0, len = sizeof status;
        if (!WinHttpQueryHeaders(r.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &len, WINHTTP_NO_HEADER_INDEX)) return;
        std::string reply;
        for (DWORD n = 0; WinHttpQueryDataAvailable(r.h, &n) && n > 0 && reply.size() < (256u << 10);) {
            const size_t at0 = reply.size();
            reply.resize(at0 + n);
            DWORD got = 0;
            if (!WinHttpReadData(r.h, reply.data() + at0, n, &got)) { reply.resize(at0); break; }
            reply.resize(at0 + got);
            if (!got) break;
        }
        job.reply = std::move(reply);
        job.status = int(status);
    }
};
// The bodies: the pass, and for 上传 the plan (a 方案码 is [0-9A-Za-z], nothing to escape)
inline std::string SaveBody(const Link& l, const std::string& code) { return "{\"pass\":\"" + l.pass + "\",\"code\":\"" + code + "\",\"state\":\"draft\",\"from\":\"game\"}"; }
inline std::string PassBody(const Link& l) { return "{\"pass\":\"" + l.pass + "\"}"; }

}  // namespace plan_net
