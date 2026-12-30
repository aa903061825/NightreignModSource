#include "sites.h"
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <cctype>

namespace fl {
struct Config {
    float enter=160.f, exit=180.f;
    bool operator==(const Config&) const = default;
};
static char* trim(char* s) {
    while (*s && isspace((unsigned char)*s)) ++s;
    char* end=s+strlen(s);
    while (end>s && isspace((unsigned char)end[-1])) *--end=0;
    return s;
}
bool readConfig(const wchar_t* path,Config& result) {
    HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,
                            nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file==INVALID_HANDLE_VALUE) return false;
    char buf[4097]{};
    DWORD got=0;
    bool ok=ReadFile(file,buf,sizeof(buf),&got,nullptr)!=FALSE;
    CloseHandle(file);
    if (!ok || got==sizeof(buf) || memchr(buf,0,got)) return false;
    Config tmp;
    unsigned mask=0;
    char* ctx=nullptr;
    auto p=buf+(!memcmp(buf,"\xef\xbb\xbf",3)?3:0);
    for (char* line=strtok_s(p,"\n",&ctx);line;line=strtok_s(nullptr,"\n",&ctx)) {
        if (auto hash=strchr(line,'#')) *hash=0;
        if (!*trim(line)) continue;
        auto equal=strchr(line,'=');
        if (!equal) return false;
        *equal++=0;
        auto name=trim(line);
        unsigned bit=!strcmp(name,"enter_m")?1u:(!strcmp(name,"exit_m")?2u:0u);
        if (!bit || (mask&bit)) return false;
        mask|=bit;
        auto value=trim(equal);
        if (!*value || strspn(value,"0123456789.")!=strlen(value)) return false;
        char* end=nullptr;
        float v=strtof(value,&end);
        if (*end || !std::isfinite(v) || v<0.001f) return false;
        (bit==1?tmp.enter:tmp.exit)=v;
    }
    if (mask!=3 || tmp.enter>=tmp.exit || tmp.enter>230.4f || tmp.exit>253.44f) return false;
    result=tmp;
    return true;
}

enum Kind { Enter, Stay, Start, Toggle, Reload, Invalid, Overflow, Fault };
struct Event {
    ULONGLONG tick;
    Kind kind;
    Config cfg;
    bool active, reset;
    uint32_t d2, original2;
};
constexpr unsigned capacity=4096;
struct State {
    SRWLOCK mutex=SRWLOCK_INIT;
    Config cfg;
    uint32_t enter2=0, exit2=0;
    bool reset=false, valid=false, stopped=false;
    // The comparisons run every grid update (each frame while near the block):
    // log only when a path starts skipping, not every frame it keeps skipping.
    bool skipping[2]{};
    Event q[capacity]{};
    unsigned count=0;

    // All mutations and event insertion share this lock. Never do file I/O or
    // formatting here. The consumer copies the entire batch before writing it.
    void record(Kind kind,uint32_t d2=0,uint32_t orig=0) {
        if (count>=capacity-1) {
            InterlockedExchange(&Active,0);
            stopped=true;
            if (count==capacity) return;
            kind=Overflow;
        }
        q[count++]={GetTickCount64(),kind,cfg,Active!=0,reset,d2,orig};
    }
    static uint32_t squared(float metres) {
        float units=metres/256.f;
        return std::bit_cast<uint32_t>(units*units);
    }
    void configure(const Config* c, bool first=false) {
        AcquireSRWLockExclusive(&mutex);
        if (!c) {
            if (first || valid) record(Invalid);
            valid=false; // keep last good pair, or built-in defaults on first read
        } else {
            const bool changed=*c!=cfg;
            cfg=*c;
            if (!first && (changed || !valid)) {record(Reload); skipping[0]=skipping[1]=false;}
            valid=true;
        }
        enter2=squared(cfg.enter);
        exit2=squared(cfg.exit);
        if (first) {
            InterlockedExchange(&Active,1);
            record(Start);
        }
        ReleaseSRWLockExclusive(&mutex);
    }
    void toggle() {
        AcquireSRWLockExclusive(&mutex);
        if (!stopped) {
            // An existing vanilla request at 162 m must not immediately latch
            // the 180 m keep band. Re-arm it only after entering the inner ring.
            reset=!Active;
            InterlockedExchange(&Active,reset?1:0);
            skipping[0]=skipping[1]=false;
            record(Toggle);
        }
        ReleaseSRWLockExclusive(&mutex);
    }
    int decide(bool stay,uint32_t d2,uint32_t orig) {
        // XMM1 is a sum of squares in grid units. Finite nonnegative IEEE-754
        // bit patterns sort as unsigned ints. Fail open on unexpected input.
        if (!Active || d2>=0x7f800000 || orig>=0x7f800000 || d2>orig || stopped) return 0;
        bool& was=skipping[stay?1:0];
        if (d2<=enter2) {reset=false; was=false; return 0;}
        if (stay && !reset && d2<=exit2) {was=false; return 0;}
        if (!was) record(stay?Stay:Enter,d2,orig);
        was=true;
        return stopped?0:1;
    }
    unsigned take(Event* out) {
        AcquireSRWLockExclusive(&mutex);
        unsigned n=count;
        if (n) memcpy(out,q,n*sizeof(Event));
        count=0;
        ReleaseSRWLockExclusive(&mutex);
        return n;
    }
} state;

struct Key {
    bool held;
    bool press(bool down,bool allowed) {
        const bool fire=down && !held && allowed;
        held=down;
        return fire;
    }
};
static double metres(uint32_t bits) {return 256.0*std::sqrt(double(std::bit_cast<float>(bits)));}
int format(char (&out)[320],const Event& e) {
    const char* mode=e.active?"late":"original";
    if (e.kind==Enter || e.kind==Stay) {
        const bool stay=e.kind==Stay;
        return sprintf_s(out,"tick=%llu pid=%lu mode=%s m60_42_37_60 %s d=%.4fm native=%.4fm limit=%.4fm reset=%d\r\n",
            e.tick,GetCurrentProcessId(),mode,stay?"EXIT keep->exit":"ENTER request->skip",metres(e.d2),
            metres(e.original2),double(stay && !e.reset?e.cfg.exit:e.cfg.enter),int(e.reset));
    }
    constexpr const char* messages[]={"","","READY End","KEY End","CFG reload",
        "CFG invalid/missing (retained distances)","ERROR log queue full; disabled","ERROR decision fault; disabled"};
    return sprintf_s(out,"tick=%llu pid=%lu %s mode=%s enter_m=%.4f exit_m=%.4f reset=%d\r\n",
        e.tick,GetCurrentProcessId(),messages[e.kind],mode,double(e.cfg.enter),double(e.cfg.exit),int(e.reset));
}
}

extern "C" int Decide(unsigned stay,uint32_t d2,uint32_t native2) {
    auto& s=fl::state;
    int result=0;
    AcquireSRWLockExclusive(&s.mutex);
    __try { result=s.decide(stay!=0,d2,native2); }
    __except(EXCEPTION_EXECUTE_HANDLER) {
        InterlockedExchange(&Active,0);
        s.stopped=true;
        s.record(fl::Fault);
        result=0;
    }
    ReleaseSRWLockExclusive(&s.mutex);
    return result;
}

#ifndef FARLOAD_CHECK
namespace fl {
static wchar_t cfgPath[1100],logPath[1100];
static Event batch[capacity];
static void append(const char* data,DWORD len) {
    HANDLE h=CreateFileW(logPath,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                          nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    DWORD written=0;
    if (h!=INVALID_HANDLE_VALUE) {
        WriteFile(h,data,len,&written,nullptr);
        CloseHandle(h);
    }
    if (written!=len) OutputDebugStringA(data);
}
void skip(const char* why) {
    char line[256];
    auto len=sprintf_s(line,"tick=%llu pid=%lu SKIP %s\r\n",GetTickCount64(),GetCurrentProcessId(),why);
    append(line,DWORD(len));
}
void drain() {
    const auto n=state.take(batch);
    static char buf[8192];
    DWORD used=0;
    for (unsigned i=0;i<n;++i) {
        char line[320];
        const DWORD len=DWORD(format(line,batch[i]));
        if (used+len>=sizeof(buf)) {buf[used]=0; append(buf,used); used=0;}
        memcpy(buf+used,line,len);
        used+=len;
    }
    if (used) {buf[used]=0; append(buf,used);}
}
bool keyDown(int vk) {return (GetAsyncKeyState(vk)&0x8000)!=0;}
bool permitted(HANDLE capture) {
    DWORD pid=0;
    GetWindowThreadProcessId(GetForegroundWindow(),&pid);
    return pid==GetCurrentProcessId() && !keyDown(VK_CONTROL) && !keyDown(VK_MENU) && !keyDown(VK_SHIFT)
        && !keyDown(VK_LWIN) && !keyDown(VK_RWIN) && capture && WaitForSingleObject(capture,0)==WAIT_TIMEOUT;
}
static DWORD WINAPI worker(void*) {
    wchar_t path[1024];
    DWORD n=GetModuleFileNameW(nullptr,path,_countof(path));
    if (!n || n>=_countof(path) || !wcsrchr(path,L'\\') || _wcsicmp(wcsrchr(path,L'\\')+1,L"nightreign.exe")
        || !sites::identity(path)) {skip("host name, size or SHA256 mismatch / file unavailable"); return 0;}
    Byte* image=reinterpret_cast<Byte*>(GetModuleHandleW(nullptr));
    if (!sites::matches(image)) {skip("PE or live instruction mismatch");return 0;}
    wchar_t eventName[80];
    swprintf_s(eventName,L"Local\\EldenNR-KeyCapture-%lu",GetCurrentProcessId());
    HANDLE capture=CreateEventW(nullptr,TRUE,FALSE,eventName);
    if (!capture) {skip("key capture event unavailable");return 0;}
    sites::Patch patch;
    if (!patch.install(image)) {
        CloseHandle(capture);
        skip(patch.words[0].live || patch.words[1].live?"inactive relay after rollback conflict":"patch unavailable or live mismatch");
        return 0;
    }
    Key key{keyDown(VK_END)};
    ULONGLONG next=0;
    for (;;) {
        auto now=GetTickCount64();
        if (now>=next) {
            Config c;
            state.configure(readConfig(cfgPath,c)?&c:nullptr,next==0);
            next=now+400;
        }
        bool down=keyDown(VK_END);
        if (key.press(down,down && permitted(capture))) state.toggle();
        drain();
        Sleep(15);
    }
}
}
BOOL WINAPI DllMain(HINSTANCE self,DWORD reason,LPVOID) {
    if (reason!=DLL_PROCESS_ATTACH) return TRUE;
    using namespace fl;
    wchar_t path[1024];
    DWORD n=GetModuleFileNameW(self,path,_countof(path));
    auto sep=(n && n<_countof(path))?wcsrchr(path,L'\\'):nullptr;
    if (!sep) { OutputDebugStringA("BeluratFarLoad SKIP module path\n"); return TRUE; }
    *sep=0;
    swprintf_s(cfgPath,L"%ls\\farload.cfg",path);
    swprintf_s(logPath,L"%ls\\farload.log",path);
    HMODULE pinned=nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN|GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                            reinterpret_cast<LPCWSTR>(self),&pinned)) {
        skip("cannot pin DLL");return TRUE;
    }
    HANDLE t=CreateThread(nullptr,0,worker,nullptr,0,nullptr);
    if (t) CloseHandle(t); else skip("thread creation failed");
    return TRUE;
}
#endif
