// NightreignTitleArt.dll：游戏标题画面的背景换成启动器首页的图（启动器主题），可以轮播、推移。
//
// 标题背景是一段循环视频（movie/00001010.bk2），游戏用 bink2w64 解码到自己登记的 YUV 平面（BinkRegisterFrameBuffers），
// 再自己画。这里钩 bink2w64 的导出：标题视频每解完一帧（BinkDoFrameAsyncWait 返回完成），把图写进当前那组平面。
// 别的视频、读不到的图、布局不对都不碰，标题照常放原视频。
//
// 图从哪来：环境变量 ELDENNR_TITLE_ART（启动器写的 Data/Themes/_title.txt），没有就用 DLL 旁边的 TitleArt.txt：
//   pan=0|1  rotate=<秒，0 不轮播>  shade=<0–1，压暗的下限>  file=<绝对路径>（可多行）
// 菜单那块按图的亮度自动压暗（Picture.h Mask），菜单自带的两条暗条才看不出来。
// 启动器只有在首页有图时才加载这个 DLL。日志 NightreignTitleArt.log 在 DLL 旁边。
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "MinHook.h"
#include "Picture.h"

namespace titleart {
namespace {

// ---- 游戏登记的帧缓冲----
// 平面 {指针, 分配标记, 步长} 16 字节，一组 Y/cR/cB/A/H 五个平面；标题视频 3 组（totalFrames），
// 每解完一帧 frameNum 指向刚解好的那组（0→1→2 循环）。HBINK 开头 {宽, 高, 帧数, 当前帧号, …}。
using HBINK = void*;
struct BinkPlane { void* buffer; int32_t allocate; uint32_t pitch; };
struct BinkPlaneSet { BinkPlane y, cr, cb, a, h; };
struct BinkFrameBuffers {
    int32_t totalFrames;
    uint32_t yaWidth, yaHeight, crcbWidth, crcbHeight;
    uint32_t frameNum;
    BinkPlaneSet frames[4];
};

constexpr char kTitleMovie[] = "00001010";
constexpr double kPanMargin = 1.12;   // 推移时图比画面大这么多
constexpr double kPanSweep = 12.0;    // 一趟秒数（和启动器一样）
constexpr double kFade = 0.9;         // 换图淡入秒数（和启动器一样）

wchar_t g_dir[MAX_PATH];
FILE* g_log = nullptr;
std::mutex g_logLock;

void Log(const char* fmt, ...) {
    std::lock_guard<std::mutex> lock(g_logLock);
    if (!g_log) return;
    SYSTEMTIME st; GetLocalTime(&st);
    fprintf(g_log, "%02d:%02d:%02d.%03d ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list ap; va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
}

std::string Narrow(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s(n ? n - 1 : 0, '\0');
    if (n) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring Wide(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n ? n - 1 : 0, L'\0');
    if (n) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
    return w;
}

double Now() {
    static const auto t0 = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

// ---- 配置 ----
struct Config {
    bool pan = false;
    int rotate = 0;
    double shade = 1;
    std::vector<std::wstring> files;
};
Config g_cfg;

bool ReadConfig() {
    wchar_t env[1024];
    std::wstring path;
    DWORD n = GetEnvironmentVariableW(L"ELDENNR_TITLE_ART", env, 1024);
    if (n > 0 && n < 1024) path = env;
    else path = std::wstring(g_dir) + L"\\TitleArt.txt";
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) { Log("no list at %s", Narrow(path).c_str()); return false; }
    char line[2048];
    while (fgets(line, sizeof line, f)) {
        std::string s(line);
        if (s.size() >= 3 && (uint8_t)s[0] == 0xEF && (uint8_t)s[1] == 0xBB && (uint8_t)s[2] == 0xBF) s.erase(0, 3);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
        const auto eq = s.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = s.substr(0, eq), v = s.substr(eq + 1);
        if (k == "pan") g_cfg.pan = v == "1";
        else if (k == "rotate") g_cfg.rotate = std::clamp(atoi(v.c_str()), 0, 600);
        else if (k == "shade") g_cfg.shade = std::clamp(atof(v.c_str()), 0.0, 1.0);
        else if (k == "file" && g_cfg.files.size() < 24) {
            std::wstring w = Wide(v);
            if (GetFileAttributesW(w.c_str()) != INVALID_FILE_ATTRIBUTES) g_cfg.files.push_back(w);
        }
    }
    fclose(f);
    Log("list %s: %zu pictures, pan=%d rotate=%d shade=%.2f", Narrow(path).c_str(), g_cfg.files.size(), g_cfg.pan, g_cfg.rotate, g_cfg.shade);
    return !g_cfg.files.empty();
}

// ---- 图：后台线程读，读好了交给画的那边 ----
struct Shown {
    std::shared_ptr<Picture> pic;
    double since = 0;       // 开始显示（淡入起点）
    double angle = 0;       // 推移方向
};

std::mutex g_picLock;
std::condition_variable g_picWake;
int g_wantIndex = -1;                // 要读哪张（-1 没有）
uint32_t g_wantW = 0, g_wantH = 0;   // 按多大的画面读
std::shared_ptr<Picture> g_ready;    // 读好了等着上
std::vector<bool> g_bad;             // 读不了的图
std::mt19937 g_rng{ std::random_device{}() };

int PickNext(int current) {
    std::vector<int> pool;
    for (int i = 0; i < int(g_cfg.files.size()); i++) if (!g_bad[i] && i != current) pool.push_back(i);
    if (pool.empty()) return current >= 0 && !g_bad[current] ? current : -1;
    return pool[std::uniform_int_distribution<size_t>(0, pool.size() - 1)(g_rng)];
}

void RequestLocked(int index, uint32_t w, uint32_t h) {
    g_wantIndex = index; g_wantW = w; g_wantH = h;
    g_picWake.notify_all();
}

void Loader() {
    for (;;) {
        int index; uint32_t w, h;
        {
            std::unique_lock<std::mutex> lock(g_picLock);
            g_picWake.wait(lock, [] { return g_wantIndex >= 0; });
            index = g_wantIndex; w = g_wantW; h = g_wantH;
            g_wantIndex = -1;
        }
        const double margin = g_cfg.pan ? kPanMargin : 1.0;
        const uint32_t cw = (uint32_t(std::lround(w * margin)) + 1) & ~1u, ch = (uint32_t(std::lround(h * margin)) + 1) & ~1u;
        auto pic = std::make_shared<Picture>();
        std::string error;
        if (LoadPicture(g_cfg.files[index], cw, ch, *pic, error)) {
            Log("loaded #%d %s (%ux%u) in %.0f ms, menu luma %.0f -> dark %.2f", index, Narrow(pic->file).c_str(), cw, ch, pic->load_ms,
                pic->menu_luma, DarkFor(*pic, g_cfg.shade));
            std::lock_guard<std::mutex> lock(g_picLock);
            g_ready = pic;
        } else {
            Log("cannot read #%d %s: %s", index, Narrow(g_cfg.files[index]).c_str(), error.c_str());
            std::lock_guard<std::mutex> lock(g_picLock);
            g_bad[index] = true;
            const int next = PickNext(index);
            if (next >= 0 && next != index) RequestLocked(next, w, h);
        }
    }
}

// ---- 标题视频 ----
struct Title {
    HBINK h = nullptr;
    BinkFrameBuffers* fb = nullptr;
    uint32_t w = 0, h_ = 0, sets = 0;
    uint32_t paintedFrame = 0xffffffff;   // 同一帧游戏会等好几次，只写一次
    bool sane = false, checked = false;
    Shown cur, prev;
    int curIndex = -1;
    bool loading = false;
    std::vector<uint8_t> tmpY, tmpCb, tmpCr;
    Mask mask;
    // tmp 里已经是这张图、这个位置、这么暗（不动的时候不用重画）
    std::shared_ptr<Picture> cachePic;
    double cacheOx = -1, cacheOy = -1, cacheDark = -1;
    uint64_t frames = 0;
    double costMs = 0;
};
std::mutex g_titleLock;
Title g_title;

uint32_t ReadU32(const void* p) { uint32_t v = 0xffffffff; __try { v = *static_cast<const uint32_t*>(p); } __except (EXCEPTION_EXECUTE_HANDLER) {} return v; }
bool ReadSet(const BinkPlaneSet* src, BinkPlaneSet* out) { __try { *out = *src; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }

bool CheckLayout(Title& t) {
    BinkFrameBuffers* fb = t.fb;
    const uint32_t yw = ReadU32(&fb->yaWidth), yh = ReadU32(&fb->yaHeight), cw = ReadU32(&fb->crcbWidth), ch = ReadU32(&fb->crcbHeight);
    t.sets = ReadU32(&fb->totalFrames);
    bool ok = t.sets >= 1 && t.sets <= 4 && t.w >= 64 && t.h_ >= 64 && yw >= t.w && yh >= t.h_ && yw < 16384 && yh < 16384 &&
              cw >= t.w / 2 && cw <= yw / 2 + 32 && ch >= t.h_ / 2 && ch <= yh / 2 + 32;
    for (uint32_t i = 0; i < t.sets && ok; i++) {
        BinkPlaneSet s;
        ok = ReadSet(&fb->frames[i], &s) && s.y.buffer && s.cr.buffer && s.cb.buffer &&
             s.y.pitch >= t.w && s.y.pitch < 65536 && s.cr.pitch >= t.w / 2 && s.cb.pitch >= t.w / 2;
    }
    Log("title frame buffers %s: movie %ux%u, %u sets, ya %ux%u, crcb %ux%u", ok ? "ok" : "look wrong, leaving the movie alone", t.w, t.h_, t.sets, yw, yh, cw, ch);
    return ok;
}

// 推移：沿一个方向来回，两头缓（smoothstep），12 秒一趟
void PanOffset(const Shown& s, double now, const Picture& pic, uint32_t w, uint32_t h, double& ox, double& oy) {
    const double mx = (double(pic.y.w) - w) / 2, my = (double(pic.y.h) - h) / 2;
    if (!g_cfg.pan) { ox = mx; oy = my; return; }
    const double u = std::fmod((now - s.since) / kPanSweep, 2.0);
    const double tri = u < 1 ? u : 2 - u;
    const double k = (tri * tri * (3 - 2 * tri)) * 2 - 1;   // -1..1
    ox = mx + std::cos(s.angle) * mx * k;
    oy = my + std::sin(s.angle) * my * k;
}

bool WriteFrameSafe(const BinkPlaneSet& set, const uint8_t* y, uint32_t yp, const uint8_t* cb, const uint8_t* cr, uint32_t cp, uint32_t w, uint32_t h) {
    __try {
        Store(y, yp, { static_cast<uint8_t*>(set.y.buffer), set.y.pitch, w, h });
        Store(cr, cp, { static_cast<uint8_t*>(set.cr.buffer), set.cr.pitch, w / 2, h / 2 });
        Store(cb, cp, { static_cast<uint8_t*>(set.cb.buffer), set.cb.pitch, w / 2, h / 2 });
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void Paint(Title& t) {
    if (!t.checked) { t.checked = true; t.sane = CheckLayout(t); }
    if (!t.sane) return;
    const uint32_t frame = ReadU32(static_cast<uint32_t*>(t.h) + 3), idx = ReadU32(&t.fb->frameNum);
    if (idx >= t.sets) return;
    const uint32_t key = frame * 4 + idx;
    if (key == t.paintedFrame) return;
    const double now = Now();
    // 换上读好的图；到时间要下一张
    {
        std::lock_guard<std::mutex> lock(g_picLock);
        if (g_ready && g_ready->y.w >= t.w && g_ready->y.h >= t.h_) {
            t.prev = t.cur;
            t.cur = { g_ready, now, std::uniform_real_distribution<double>(0, 6.2831853)(g_rng) };
            for (int i = 0; i < int(g_cfg.files.size()); i++) if (g_cfg.files[i] == g_ready->file) t.curIndex = i;
            g_ready.reset();
            t.loading = false;
            if (!t.prev.pic) t.prev = {};   // 第一张不淡入（原视频的帧读不出来）
        }
        if (!t.loading && t.cur.pic && g_cfg.rotate > 0 && g_cfg.files.size() > 1 && now - t.cur.since >= g_cfg.rotate) {
            const int next = PickNext(t.curIndex);
            if (next >= 0 && next != t.curIndex) { t.loading = true; RequestLocked(next, t.w, t.h_); }
        }
    }
    if (!t.cur.pic) return;
    const double fade = t.prev.pic ? (now - t.cur.since) / kFade : 1;
    if (fade >= 1) t.prev = {};

    const uint32_t w = t.w & ~1u, h = t.h_ & ~1u;
    const auto t0 = std::chrono::steady_clock::now();
    const double a = std::clamp(fade, 0.0, 1.0), blend = a * a * (3 - 2 * a);
    // 压暗跟着淡入从上一张的过渡到这一张的
    const double darkCur = DarkFor(*t.cur.pic, g_cfg.shade);
    const double dark = t.prev.pic ? DarkFor(*t.prev.pic, g_cfg.shade) * (1 - blend) + darkCur * blend : darkCur;
    double ox, oy;
    PanOffset(t.cur, now, *t.cur.pic, w, h, ox, oy);
    const bool cached = !t.prev.pic && t.cachePic == t.cur.pic && t.cacheOx == ox && t.cacheOy == oy && t.cacheDark == dark;
    if (!cached) {
        if (t.mask.w != w || t.mask.h != h) BuildMask(w, h, t.mask);
        t.tmpY.resize(size_t(w) * h); t.tmpCb.resize(size_t(w / 2) * (h / 2)); t.tmpCr.resize(size_t(w / 2) * (h / 2));
        auto draw = [&](const Shown& s, int alpha) {
            double sx, sy;
            PanOffset(s, now, *s.pic, w, h, sx, sy);
            Sample(s.pic->y, sx, sy, t.tmpY.data(), w, w, h, alpha);
            Sample(s.pic->cb, sx / 2, sy / 2, t.tmpCb.data(), w / 2, w / 2, h / 2, alpha);
            Sample(s.pic->cr, sx / 2, sy / 2, t.tmpCr.data(), w / 2, w / 2, h / 2, alpha);
        };
        if (t.prev.pic) {
            draw(t.prev, 256);
            draw(t.cur, std::clamp(int(blend * 256), 0, 256));
        } else draw(t.cur, 256);
        ApplyMask(t.tmpY.data(), w, t.tmpCb.data(), t.tmpCr.data(), w / 2, t.mask, dark);
        t.cachePic = t.prev.pic ? nullptr : t.cur.pic;
        t.cacheOx = ox; t.cacheOy = oy; t.cacheDark = dark;
    }
    BinkPlaneSet set;
    if (!ReadSet(&t.fb->frames[idx], &set) || !WriteFrameSafe(set, t.tmpY.data(), w, t.tmpCb.data(), t.tmpCr.data(), w / 2, w, h)) {
        Log("writing the frame failed (frameNum %u), leaving the movie alone", idx);
        t.sane = false;
        return;
    }
    t.paintedFrame = key;
    t.costMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (++t.frames == 1 || t.frames % 900 == 0) Log("title frames %llu, %.2f ms each", (unsigned long long)t.frames, t.costMs / t.frames);
}

// ---- 钩子 ----
using Open_t = HBINK (*)(const char*, uint32_t);
using Fb_t = void (*)(HBINK, void*);
using AsyncWait_t = int32_t (*)(HBINK, int32_t);
using Void_t = void (*)(HBINK);
Open_t oOpen; Fb_t oRegister; AsyncWait_t oAsyncWait; Void_t oClose;

void NameInto(const char* name, uint32_t flags, char* buf, size_t size) {
    __try {
        if (flags & 0x00800000) {  // BINKFILEHANDLE
            wchar_t w[520] = {};
            if (GetFinalPathNameByHandleW((HANDLE)name, w, 512, 0)) WideCharToMultiByte(CP_UTF8, 0, w, -1, buf, int(size) - 1, nullptr, nullptr);
        } else if (name) {
            strncpy_s(buf, size, name, _TRUNCATE);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { buf[0] = 0; }
}

HBINK hkOpen(const char* name, uint32_t flags) {
    char buf[600] = {};
    NameInto(name, flags, buf, sizeof buf);
    HBINK h = oOpen(name, flags);
    if (h && strstr(buf, kTitleMovie)) {
        std::lock_guard<std::mutex> lock(g_titleLock);
        Title fresh;
        fresh.h = h;
        fresh.w = ReadU32(h);
        fresh.h_ = ReadU32(static_cast<uint32_t*>(h) + 1);
        // 上次的图留着（回到标题画面不用重读）
        fresh.cur = g_title.cur; fresh.curIndex = g_title.curIndex;
        if (fresh.cur.pic && (fresh.cur.pic->y.w < fresh.w || fresh.cur.pic->y.h < fresh.h_)) fresh.cur = {};
        fresh.cur.since = Now();
        g_title = std::move(fresh);
        Log("title movie open %ux%u (%s)", g_title.w, g_title.h_, buf);
        std::lock_guard<std::mutex> pl(g_picLock);
        if (!g_title.cur.pic && !(g_ready && g_ready->y.w >= g_title.w && g_ready->y.h >= g_title.h_)) {
            const int first = PickNext(-1);
            if (first >= 0) { g_title.loading = true; RequestLocked(first, g_title.w, g_title.h_); }
        }
    }
    return h;
}

void hkRegister(HBINK h, void* fb) {
    oRegister(h, fb);
    std::lock_guard<std::mutex> lock(g_titleLock);
    if (h == g_title.h) { g_title.fb = static_cast<BinkFrameBuffers*>(fb); g_title.checked = false; }
}

int32_t hkAsyncWait(HBINK h, int32_t us) {
    const int32_t done = oAsyncWait(h, us);
    if (done && h == g_title.h) {
        std::lock_guard<std::mutex> lock(g_titleLock);
        if (h == g_title.h && g_title.fb) Paint(g_title);
    }
    return done;
}

void hkClose(HBINK h) {
    {
        std::lock_guard<std::mutex> lock(g_titleLock);
        if (h == g_title.h) {
            Log("title movie closed after %llu frames (%.2f ms each)", (unsigned long long)g_title.frames, g_title.frames ? g_title.costMs / g_title.frames : 0.0);
            g_title.h = nullptr; g_title.fb = nullptr; g_title.prev = {};
            g_title.tmpY = {}; g_title.tmpCb = {}; g_title.tmpCr = {};
            g_title.mask = {}; g_title.cachePic = nullptr;
        }
    }
    oClose(h);
}

struct HookInstallLock {
    HANDLE held = nullptr;
    explicit HookInstallLock(DWORD waitMs = 3000) {
        static const HANDLE shared = CreateMutexW(nullptr, FALSE, (L"Local\\EldenNR-HookInstall-" + std::to_wstring(GetCurrentProcessId())).c_str());
        const DWORD w = shared ? WaitForSingleObject(shared, waitMs) : WAIT_FAILED;
        if (w == WAIT_OBJECT_0 || w == WAIT_ABANDONED) held = shared;
    }
    ~HookInstallLock() { if (held) ReleaseMutex(held); }
};

// 建好排队，四个一起启用（MinHook 每次启用都要停一遍全部线程，游戏线程多，一个一个来要一两秒）
template <class T> bool Hook(HMODULE mod, const char* name, void* detour, T* orig) {
    void* target = reinterpret_cast<void*>(GetProcAddress(mod, name));
    if (!target) { Log("%s missing", name); return false; }
    MH_STATUS s = MH_CreateHook(target, detour, reinterpret_cast<void**>(orig));
    if (s == MH_OK) s = MH_QueueEnableHook(target);
    if (s != MH_OK) Log("hook %s: %s", name, MH_StatusToString(s));
    return s == MH_OK;
}

DWORD WINAPI Init(void*) {
    if (!ReadConfig()) return 0;
    g_bad.assign(g_cfg.files.size(), false);
    std::thread(Loader).detach();
    {   // 先按 4K 读第一张，进标题时多半已经好了
        std::lock_guard<std::mutex> lock(g_picLock);
        const int first = PickNext(-1);
        if (first >= 0) RequestLocked(first, 3840, 2160);
    }
    HMODULE bink = nullptr;
    for (int i = 0; i < 600 && !(bink = GetModuleHandleW(L"bink2w64.dll")); i++) Sleep(50);
    if (!bink) { Log("bink2w64.dll not loaded"); return 0; }
    HookInstallLock lock(10000);
    if (MH_Initialize() != MH_OK) { Log("MH_Initialize failed"); return 0; }
    // 四个都建好才启用，少一个就全不装
    const bool ok = Hook(bink, "BinkOpen", (void*)hkOpen, &oOpen) && Hook(bink, "BinkRegisterFrameBuffers", (void*)hkRegister, &oRegister) &&
                    Hook(bink, "BinkDoFrameAsyncWait", (void*)hkAsyncWait, &oAsyncWait) && Hook(bink, "BinkClose", (void*)hkClose, &oClose);
    const MH_STATUS applied = ok ? MH_ApplyQueued() : MH_UNKNOWN;
    if (applied != MH_OK) { MH_Uninitialize(); Log("hooks not installed (%s), title keeps its movie", MH_StatusToString(applied)); return 0; }
    Log("ready%s", lock.held ? "" : " (hook lock was busy)");
    return 0;
}

}  // namespace
}  // namespace titleart

BOOL APIENTRY DllMain(HMODULE mod, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(mod);
        GetModuleFileNameW(mod, titleart::g_dir, MAX_PATH);
        if (wchar_t* slash = wcsrchr(titleart::g_dir, L'\\')) *slash = 0;
        titleart::g_log = _wfopen((std::wstring(titleart::g_dir) + L"\\NightreignTitleArt.log").c_str(), L"w");
        titleart::Log("NightreignTitleArt loaded, pid %lu", GetCurrentProcessId());
        if (HANDLE t = CreateThread(nullptr, 0, titleart::Init, nullptr, 0, nullptr)) CloseHandle(t);
    }
    return TRUE;
}
