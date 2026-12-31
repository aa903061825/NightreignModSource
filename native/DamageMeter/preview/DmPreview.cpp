// 伤害统计预览：不用开游戏，双击就能看实时面板、结算面板、设置和伤害数字。和游戏里是同一套界面代码。
// 参数 --shot <目录>：按脚本把各种状态存成 PNG，然后退出。--size 宽x高 改分辨率。
// --net：只看联机延迟（队友 20 秒一轮：卡、断开、重连）。--bg 图片.png 换成真实游戏截图当背景，--hud-scale 1.6 对齐截图里放大了的 HUD。
#include <windows.h>
#include "DmLanLink.h"
#include <shellapi.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wincodec.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <functional>
#include <random>
#include <string>
#include <vector>
#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_impl_dx12.h"
#undef small
#include "DmUi.h"
#include "DxIcons.h"

using namespace dm;
using namespace dm::ui;
namespace {
constexpr UINT kFrames = 2, kHeap = 64;
HWND gWindow{};
ID3D12Device* gDevice{}; ID3D12CommandQueue* gQueue{}; IDXGISwapChain3* gSwap{};
ID3D12DescriptorHeap* gRtvHeap{}; ID3D12DescriptorHeap* gSrvHeap{};
ID3D12CommandAllocator* gAllocator[kFrames]{}; ID3D12GraphicsCommandList* gList{};
ID3D12Resource* gBack[kFrames]{}; D3D12_CPU_DESCRIPTOR_HANDLE gRtv[kFrames]{};
ID3D12Fence* gFence{}; HANDLE gFenceEvent{}; UINT64 gFenceValue = 0;
UINT gSrvSize = 0; UINT64 gSrvUsed[1]{}; UINT gWidth = 1600, gHeight = 900; bool gResize = false;
struct Tex { ID3D12Resource* tex = nullptr; D3D12_GPU_DESCRIPTOR_HANDLE gpu{}; };
Tex gAtlas{}, gBg{}; bool gBgReal = false;
ImFont* gBody = nullptr; ImFont* gBold = nullptr; ImFont* gNumber = nullptr;

ImVec2 gShotMouse{-1, -1}; bool gShotDown = false;   // 截图脚本模拟鼠标
struct Pending { ImVec2 mouse{-1, -1}; bool pressed = false; float wheel = 0; bool up = false, dn = false, left = false, right = false, confirm = false, back = false, prevPage = false, nextPage = false; std::vector<int> keys; } gIn;

void WaitGpu() { const UINT64 v = ++gFenceValue; gQueue->Signal(gFence, v); if (gFence->GetCompletedValue() < v) { gFence->SetEventOnCompletion(v, gFenceEvent); WaitForSingleObject(gFenceEvent, 5000); } }
void AllocSrv(ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE* cpu, D3D12_GPU_DESCRIPTOR_HANDLE* gpu) {
    for (UINT i = 0; i < kHeap; ++i) if (!(gSrvUsed[0] & (1ull << i))) {
        gSrvUsed[0] |= 1ull << i;
        *cpu = gSrvHeap->GetCPUDescriptorHandleForHeapStart(); cpu->ptr += SIZE_T(i) * gSrvSize;
        *gpu = gSrvHeap->GetGPUDescriptorHandleForHeapStart(); gpu->ptr += UINT64(i) * gSrvSize;
        return;
    }
    *cpu = {}; *gpu = {};
}
void FreeSrv(ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE cpu, D3D12_GPU_DESCRIPTOR_HANDLE) {
    const SIZE_T base = gSrvHeap->GetCPUDescriptorHandleForHeapStart().ptr;
    if (cpu.ptr >= base) { const SIZE_T i = (cpu.ptr - base) / gSrvSize; if (i < kHeap) gSrvUsed[0] &= ~(1ull << i); }
}
void CreateTargets() {
    D3D12_CPU_DESCRIPTOR_HANDLE h = gRtvHeap->GetCPUDescriptorHandleForHeapStart();
    const UINT step = gDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    for (UINT i = 0; i < kFrames; ++i) { gSwap->GetBuffer(i, IID_PPV_ARGS(&gBack[i])); gDevice->CreateRenderTargetView(gBack[i], nullptr, h); gRtv[i] = h; h.ptr += step; }
}
void ReleaseTargets() { for (auto*& b : gBack) if (b) { b->Release(); b = nullptr; } }
bool InitDx() {
    if (FAILED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&gDevice)))) return false;
    D3D12_COMMAND_QUEUE_DESC q{}; q.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    if (FAILED(gDevice->CreateCommandQueue(&q, IID_PPV_ARGS(&gQueue)))) return false;
    IDXGIFactory4* factory = nullptr; if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return false;
    DXGI_SWAP_CHAIN_DESC1 sd{}; sd.Width = gWidth; sd.Height = gHeight; sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.BufferCount = kFrames; sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    IDXGISwapChain1* one = nullptr;
    const HRESULT hr = factory->CreateSwapChainForHwnd(gQueue, gWindow, &sd, nullptr, nullptr, &one);
    factory->MakeWindowAssociation(gWindow, DXGI_MWA_NO_ALT_ENTER); factory->Release();
    if (FAILED(hr) || FAILED(one->QueryInterface(IID_PPV_ARGS(&gSwap)))) return false;
    one->Release();
    D3D12_DESCRIPTOR_HEAP_DESC rtv{}; rtv.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV; rtv.NumDescriptors = kFrames;
    D3D12_DESCRIPTOR_HEAP_DESC srv{}; srv.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; srv.NumDescriptors = kHeap; srv.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(gDevice->CreateDescriptorHeap(&rtv, IID_PPV_ARGS(&gRtvHeap))) || FAILED(gDevice->CreateDescriptorHeap(&srv, IID_PPV_ARGS(&gSrvHeap)))) return false;
    gSrvSize = gDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    for (auto*& a : gAllocator) if (FAILED(gDevice->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&a)))) return false;
    if (FAILED(gDevice->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, gAllocator[0], nullptr, IID_PPV_ARGS(&gList)))) return false;
    if (FAILED(gDevice->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gFence)))) return false;
    gFenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    CreateTargets();
    return true;
}
std::wstring ExeDir() { wchar_t path[MAX_PATH]{}; GetModuleFileNameW(nullptr, path, MAX_PATH); std::wstring d(path); return d.substr(0, d.find_last_of(L"\\/")); }
std::wstring g_assetRoot;
std::wstring FindAsset(const std::wstring& rel) {
    for (const std::wstring& dir : {g_assetRoot, ExeDir() + L"\\assets\\", ExeDir() + L"\\..\\assets\\"}) {
        if (dir.empty()) continue;
        const std::wstring file = dir + rel;
        if (GetFileAttributesW(file.c_str()) != INVALID_FILE_ATTRIBUTES) return file;
    }
    return L"";
}
void LoadTextures(const std::wstring& bgFile) {
    std::vector<ID3D12Resource*> uploads;
    auto load = [&](const std::wstring& rel, Tex& out) {
        const std::wstring file = FindAsset(rel); if (file.empty()) return;
        D3D12_CPU_DESCRIPTOR_HANDLE cpu; D3D12_GPU_DESCRIPTOR_HANDLE gpu; AllocSrv(nullptr, &cpu, &gpu);
        ID3D12Resource* tex = nullptr; ID3D12Resource* up = nullptr;
        if (cpu.ptr && RecordPngTexture(gDevice, gList, file.c_str(), cpu, &tex, &up)) { out = {tex, gpu}; uploads.push_back(up); }
    };
    load(L"ui\\dm_ui.png", gAtlas);
    if (bgFile.empty()) load(L"ui\\preview_bg.png", gBg);
    else {   // 真实截图当背景
        D3D12_CPU_DESCRIPTOR_HANDLE cpu; D3D12_GPU_DESCRIPTOR_HANDLE gpu; AllocSrv(nullptr, &cpu, &gpu);
        ID3D12Resource* tex = nullptr; ID3D12Resource* up = nullptr;
        if (cpu.ptr && RecordPngTexture(gDevice, gList, bgFile.c_str(), cpu, &tex, &up)) { gBg = {tex, gpu}; gBgReal = true; uploads.push_back(up); }
    }
    gList->Close(); ID3D12CommandList* lists[] = {gList}; gQueue->ExecuteCommandLists(1, lists); WaitGpu();
    for (auto* u : uploads) u->Release();
}
LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_SIZE: if (w != SIZE_MINIMIZED) { gWidth = LOWORD(l); gHeight = HIWORD(l); gResize = true; } return 0;
    case WM_MOUSEMOVE: gIn.mouse = ImVec2(float(short(LOWORD(l))), float(short(HIWORD(l)))); return 0;
    case WM_LBUTTONDOWN: gIn.pressed = true; return 0;
    case WM_MOUSEWHEEL: gIn.wheel += float(GET_WHEEL_DELTA_WPARAM(w)) / WHEEL_DELTA; return 0;
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
        if (w == VK_UP || w == 'W') gIn.up = true; else if (w == VK_DOWN || w == 'S') gIn.dn = true;
        else if (w == VK_LEFT || w == 'A') gIn.left = true; else if (w == VK_RIGHT || w == 'D') gIn.right = true;
        else if (w == VK_RETURN || w == VK_SPACE) gIn.confirm = true; else if (w == VK_ESCAPE) gIn.back = true;
        else if (w == 'Q') gIn.prevPage = true; else if (w == 'E') gIn.nextPage = true;
        gIn.keys.push_back(int(w));
        return m == WM_SYSKEYDOWN && w == VK_F10 ? 0 : (m == WM_SYSKEYDOWN ? DefWindowProcW(h, m, w, l) : 0);
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
bool SavePng(const std::wstring& path, const unsigned char* bgra, UINT w, UINT h, UINT pitch) {
    IWICImagingFactory* factory = nullptr; IWICStream* stream = nullptr; IWICBitmapEncoder* enc = nullptr; IWICBitmapFrameEncode* frame = nullptr;
    bool ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(factory->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
        SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) && SUCCEEDED(enc->Initialize(stream, WICBitmapEncoderNoCache)) &&
        SUCCEEDED(enc->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->SetSize(w, h));
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    ok = ok && SUCCEEDED(frame->SetPixelFormat(&fmt)) && SUCCEEDED(frame->WritePixels(h, pitch, pitch * h, const_cast<BYTE*>(bgra))) && SUCCEEDED(frame->Commit()) && SUCCEEDED(enc->Commit());
    if (frame) frame->Release(); if (enc) enc->Release(); if (stream) stream->Release(); if (factory) factory->Release();
    return ok;
}

// ---------------------------------------------------------------- 模拟数据
struct MockMember { U64 id; const char* name; int hero; bool local; double weight; };
const MockMember kNormal[6] = {{0x0110000100000101ULL, "队长", 0, true, 1.0}, {0x0110000100000102ULL, "队员乙", 3, false, 0.82}, {0x0110000100000103ULL, "PeerC", 6, false, 0.55}, {0x0110000100000104ULL, "队员丁", 9, false, 0.68}, {0x0110000100000105ULL, "测试队员戊", 2, false, 0.47}, {0x0110000100000106ULL, "P06", 5, false, 0.36}};
const MockMember kLong[6] = {{0x0110000100000101ULL, "灰烬之下永不熄灭的守夜人", 1, true, 1.0}, {0x0110000100000102ULL, "TheLongestNameInTheWholeLobby", 4, false, 0.9}, {0x0110000100000103ULL, "ロングネーム・テスト", 7, false, 0.6}, {0x0110000100000104ULL, "一二三四五六七八九十十一", 8, false, 0.3}, {0x0110000100000105ULL, "SleeplessUntilTheNightlordFalls", 2, false, 0.75}, {0x0110000100000106ULL, "超长名字·第六人", 5, false, 0.5}};
const char* const kBossNames[] = {"黑夜野兽 格拉狄乌斯", "黄金河马", "百足恶魔", "古龙 格兰萨克斯", "坩埚骑士", "黑夜之王 艾德雷"};
// 每人常打的异常（演示用）：出血、冻伤、中毒、腐败、睡眠、发狂、咒死
const int kMockAil[6][2] = {{0, 1}, {2, -1}, {5, 4}, {3, 0}, {1, -1}, {6, 2}};
struct Mock {
    int party = 1; bool longNames = false, big = false, unattr = false, leftMember = false;
    int synced = -1;   // -1 = 全部连上
    bool boss = true;
};
Mock gMock;
LockedPoise gLockedPoise;
HudState::Pause gPause{1};   // 全队暂停：预览里设置第一页按暂停／继续切本机暂停，Z 切队友暂停
HudState::Speed gSpeed{1};   // 缩圈速度：对局页第三行
HudState::Pause gShrink{1};  // 暂停缩圈：对局页第二行切本机，X 切队友
// 示意的原生血条：几条 Boss 血条（0 = 没有，按原生布局从下往上排），普通敌人头顶血条锚点（原生 1920×1080 坐标）
int gBossBars = -1;          // -1 = 跟随“这场是不是 Boss 战”（1 条）
const float kTagX = 951, kTagY = 300;
FightRecord MakeRecord(const Mock& m, double progress, std::uint32_t serial, U64 durationMs) {
    FightRecord r; r.serial = serial; r.startMs = 0; r.endMs = durationMs; r.boss = m.boss; r.bossMaxHp = 42000;
    const MockMember* src = m.longNames ? kLong : kNormal;
    const double scale = (m.big ? 1850000.0 : 23800.0) * progress;
    std::mt19937 rng(serial * 7 + 3);
    for (int i = 0; i < m.party; ++i) {
        Row row; row.id = src[i].id; row.local = src[i].local; row.inParty = !(m.leftMember && i == m.party - 1); row.hero = src[i].hero;
        std::snprintf(row.name, sizeof row.name, "%s", src[i].name);
        const U64 d = U64(scale * src[i].weight);
        row.delta[Damage] = d; row.delta[Hits] = U64(progress * (40 + rng() % 60)); row.delta[Kills] = U64(progress * (rng() % 9));
        row.delta[Taken] = U64((m.big ? 21000.0 : 2600.0) * progress * (0.3 + double(rng() % 100) / 100.0));
        const double ph = 0.45 + double(rng() % 30) / 100.0;
        row.delta[Phys] = U64(double(d) * ph);
        row.delta[(i % 2) ? Fire : Magic] = U64(double(d) * (0.85 - ph) * 0.7);
        row.delta[(i % 3) ? Light : Holy] = U64(double(d) * (0.85 - ph) * 0.3);
        for (int k = 0; k < 2; ++k) {
            const int ail = kMockAil[i][k]; if (ail < 0) continue;
            const U64 procs = U64(progress * double((m.big ? 9 : 3) + rng() % 3) / double(k + 1));
            row.delta[ProcBleed + ail] = procs; row.delta[BuildBleed + ail] = procs * 120 + U64(progress * 80);
        }
        r.rows.push_back(row);
    }
    if (m.unattr) r.unattributed = U64((m.big ? 64000 : 1830) * progress);
    std::stable_sort(r.rows.begin(), r.rows.end(), [](const Row& a, const Row& b) { return a.delta[Damage] > b.delta[Damage]; });
    return r;
}
std::vector<Row> PartyOf(const Mock& m) { FightRecord r = MakeRecord(m, 0, 1, 0); for (auto& row : r.rows) row.delta = Counters{}; return r.rows; }

// ---------------------------------------------------------------- 联机延迟（--net）：队友 20 秒一轮
// 0 一直很好；1 偶尔丢一点包；2 第 4 秒变卡（亮一下）、第 10 秒恢复；3 前 3 秒连接中；4 第 6 秒断开、第 9 秒重连、第 11 秒连上
const char* const kNetNames[5] = {"测试队员甲", "队员乙", "队员丙", "队员名称示例", "SleeplessUntilTheNightlordFalls"};
const char* const kNetShotNames[3] = {"Player A", "Player B", "Player C"};   // 四人场景的三个示例
link::Reading NetAt(int who, float t) {
    const float u = std::fmod(t, 20.0f);
    auto up = [](int ping, float loss) { link::Reading r; r.state = link::Connected; r.ping = ping; r.lossIn = loss; r.lossOut = loss * 0.6f; return r; };
    auto down = [](int state) { link::Reading r; r.state = state; return r; };
    auto wob = [&](float base, float amp, float hz) { return int(base + amp * std::sin(t * hz)); };
    switch (who) {
    case 0: return up(wob(38, 3, 1.3f), 0);
    case 1: return up(wob(104, 8, 0.9f), u > 8 && u < 11 ? 0.012f : 0);
    case 2: return u < 4 ? up(wob(176, 6, 1.1f), 0) : u < 10 ? up(wob(318, 14, 1.7f), 0.094f) : up(wob(142, 5, 1.0f), 0);
    case 3: return u < 3 ? down(link::Connecting) : up(wob(64, 4, 1.2f), 0);
    default: return u < 6 ? up(wob(212, 9, 0.8f), 0.03f) : u < 9 ? down(link::ProblemLocal) : u < 11 ? down(link::FindingRoute) : up(wob(236, 9, 0.8f), 0.041f);
    }
}
// 示意的原生队友面板（01_000_fe.gfx RemotePCTag：原点 (52, 162+94k)，头像、名字 18 号字、血条到 +310）
void DrawMockPanels(ImDrawList* d, ImVec2 size, const char* const* names, int count) {
    float ns, nx, ny; NativeCanvas(size, ns, nx, ny);
    auto P = [&](float x, float y) { return ImVec2(nx + x * ns, ny + y * ns); };
    const ImU32 strip[5] = {IM_COL32(70, 120, 200, 255), IM_COL32(190, 70, 60, 255), IM_COL32(200, 170, 70, 255), IM_COL32(90, 170, 110, 255), IM_COL32(150, 110, 200, 255)};
    for (int k = 0; k < count; ++k) {
        const float x = 52, y = 162 + 94.0f * float(k);
        d->AddRectFilledMultiColor(P(x, y), P(x + 330, y + 80), IM_COL32(8, 10, 18, 170), IM_COL32(8, 10, 18, 0), IM_COL32(8, 10, 18, 0), IM_COL32(8, 10, 18, 170));
        d->AddRectFilled(P(x, y + 2), P(x + 2, y + 76), strip[k % 5]);
        d->AddRectFilled(P(x + 14, y + 4), P(x + 92, y + 78), IM_COL32(46, 44, 50, 255));
        d->AddCircleFilled(P(x + 53, y + 30), 15 * ns, IM_COL32(90, 86, 92, 255));
        d->AddRectFilled(P(x + 30, y + 50), P(x + 76, y + 78), IM_COL32(90, 86, 92, 255), 12 * ns);
        d->AddText(gBody, 18 * ns, P(154, y + 6), IM_COL32(232, 226, 214, 255), names[k]);
        d->AddRectFilled(P(156, y + 32), P(362, y + 40), IM_COL32(30, 12, 12, 230));
        d->AddRectFilled(P(156, y + 32), P(156 + 206 * (0.95f - 0.18f * float(k % 3)), y + 40), IM_COL32(150, 30, 28, 245));
        for (int b = 0; b < 1 + k % 3; ++b) d->AddRectFilled(P(156 + 30.0f * float(b), y + 48), P(156 + 30.0f * float(b) + 26, y + 74), IM_COL32(60, 70, 64, 230));
    }
}
// ---------------------------------------------------------------- 背景：示意的游戏画面（暗场 + 玩家血条 + Boss 血条 + 敌人轮廓）
void DrawBackdrop(ImDrawList* d, ImVec2 size, int bossBars, bool enemyTag) {
    if (gBg.tex && gBgReal) { d->AddImage(ImTextureRef(ImTextureID(gBg.gpu.ptr)), ImVec2(0, 0), size); return; }   // 真实截图：原样
    if (gBg.tex) d->AddImage(ImTextureRef(ImTextureID(gBg.gpu.ptr)), ImVec2(0, 0), size, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(150, 150, 160, 255));
    const float s = std::min(size.x / 1920.0f, size.y / 1080.0f);
    d->AddRectFilledMultiColor(ImVec2(0, 0), size, IM_COL32(20, 24, 40, 60), IM_COL32(20, 24, 40, 60), IM_COL32(0, 0, 0, 170), IM_COL32(0, 0, 0, 170));
    // 左上自己的血条、蓝条
    d->AddRectFilled(ImVec2(60 * s, 50 * s), ImVec2(520 * s, 64 * s), IM_COL32(20, 10, 10, 200));
    d->AddRectFilled(ImVec2(60 * s, 50 * s), ImVec2(430 * s, 64 * s), IM_COL32(160, 30, 30, 230));
    d->AddRectFilled(ImVec2(60 * s, 72 * s), ImVec2(380 * s, 80 * s), IM_COL32(40, 70, 170, 220));
    // 敌人轮廓（伤害数字跳在这里）
    const ImVec2 c(size.x * 0.5f, size.y * 0.52f);
    d->AddCircleFilled(ImVec2(c.x, c.y - 150 * s), 46 * s, IM_COL32(10, 10, 14, 200));
    d->AddRectFilled(ImVec2(c.x - 80 * s, c.y - 105 * s), ImVec2(c.x + 80 * s, c.y + 120 * s), IM_COL32(10, 10, 14, 200), 30 * s);
    // 按 01_000_fe.gfx 的原生位置画示意血条：Boss 第 i 条血条 (461, 855-90i) 宽 1000 高 12，名字在左上；敌人头顶血条在锚点 (-94,-4) 宽 206
    float ns, nx, ny; NativeCanvas(size, ns, nx, ny);
    auto P = [&](float x, float y) { return ImVec2(nx + x * ns, ny + y * ns); };
    auto hpBar = [&](float x, float y, float w, float frac) {
        d->AddRectFilled(P(x - 1, y - 1), P(x + w + 1, y + 13), IM_COL32(0, 0, 0, 200));
        d->AddRectFilled(P(x, y), P(x + w, y + 12), IM_COL32(34, 12, 12, 230));
        d->AddRectFilled(P(x, y), P(x + w * frac, y + 12), IM_COL32(150, 26, 24, 245));
        d->AddRectFilled(P(x, y), P(x + w * frac, y + 3), IM_COL32(196, 64, 56, 200));
    };
    for (int i = 0; i < bossBars; ++i) {
        const float top = 855.0f - 90.0f * float(i);
        d->AddText(gBody, 22 * ns, P(461, top - 34), IM_COL32(230, 226, 214, 255), kBossNames[(i * 2) % 6]);
        hpBar(461, top, 1000, 0.82f - 0.21f * float(i));
    }
    if (enemyTag) {
        d->AddText(gBody, 18 * ns, P(kTagX - 92, kTagY - 48), IM_COL32(230, 226, 214, 255), "示意敌人");
        hpBar(kTagX - 94, kTagY - 4, 206, 0.64f);
    }
}
// 14 秒一轮：1.5 秒破韧 → 10 秒窗口（条下面渗雾、向左收，韧性照样会被打掉）→ 恢复；最上面一条在第 6 秒再次破韧，换成 15 秒。头顶只有锁定的那个有韧性条
void DrawBreakScene(ImDrawList* d, ImVec2 size, float t, HudState& state) {
    float ns, nx, ny; NativeCanvas(size, ns, nx, ny);
    auto P = [&](float x, float y) { return ImVec2(nx + x * ns, ny + y * ns); };
    auto hpBar = [&](float x, float y, float w, float frac) {
        d->AddRectFilled(P(x - 1, y - 1), P(x + w + 1, y + 13), IM_COL32(0, 0, 0, 200));
        d->AddRectFilled(P(x, y), P(x + w, y + 12), IM_COL32(34, 12, 12, 230));
        d->AddRectFilled(P(x, y), P(x + w * frac, y + 12), IM_COL32(150, 26, 24, 245));
        d->AddRectFilled(P(x, y), P(x + w * frac, y + 3), IM_COL32(196, 64, 56, 200));
    };
    static const char* const names[3] = {"格拉狄乌斯", "英雄石像鬼", "古达"};
    const float poise = t < 1.5f ? 240.0f * (1.0f - std::floor(t / 0.3f) / 5.0f) : t < 2.7f ? 0.0f : t < 4 ? 240.0f : 240.0f - 24.0f * std::floor((t - 4) / 1.2f);
    for (int i = 0; i < 3; ++i) {
        const int slot = 2 - i;
        const bool twice = i == 0 && t >= 6.0f;
        const float hp = 0.90f - 0.26f * float(i) - 0.015f * t, left = twice ? 21.0f - t : 11.5f - t;
        const float top = 855.0f - 90.0f * float(slot), tx = 480.0f + 480.0f * float(i), ty = 250;
        d->AddText(gBody, 22 * ns, P(461, top - 34), IM_COL32(230, 226, 214, 255), names[i]);
        hpBar(461, top, 1000, hp); hpBar(tx - 94, ty - 4, 206, hp);
        auto& bar = state.poiseBars[size_t(slot)];
        bar.valid = true; bar.anchor = BossBarAnchor(size, slot); bar.key = U64(100 + slot); bar.remaining = poise; bar.maximum = 240; if (t >= 1.5f && left > 0) { bar.breakLeft = left; bar.breakTotal = twice ? 15.0f : 10.0f; }
        if (i == 1) { auto& p = state.poiseBars[3]; p.valid = true; p.anchor = EnemyTagAnchor(size, tx, ty); p.key = 77; p.remaining = poise; p.maximum = 240; p.breakLeft = bar.breakLeft; p.breakTotal = bar.breakTotal; }
    }
}
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    int argc = 0; LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring shotDir, bgFile, benchFile;
    bool breakMode = false; float breakT = 0;
    bool netMode = false, lanReview = false, speedMode = false; float hudScale = 1;
    for (int i = 1; i < argc; ++i) {
        const std::wstring a = argv[i];
        if (a == L"--net") netMode = true;
        if (a == L"--speed") speedMode = true;   // 直接打开 F7「对局」页，停在缩圈速度
        if (a == L"--lan-review") lanReview = true;
        if (a == L"--break") breakMode = true;   // 破韧破免窗口：Boss 血条和头顶血条
        if (i + 1 >= argc) continue;
        if (a == L"--shot") shotDir = argv[i + 1];
        if (a == L"--assets") g_assetRoot = std::wstring(argv[i + 1]) + L"\\";
        if (a == L"--bg") bgFile = argv[i + 1];
        if (a == L"--bench") benchFile = argv[i + 1];   // 每个截图步骤的界面 CPU 耗时（NewFrame→RenderDrawData），写成 TSV
        if (a == L"--hud-scale") hudScale = std::clamp(float(_wtof(argv[i + 1])), 0.5f, 3.0f);
    }
    const bool shooting = !shotDir.empty();
    if (shooting) { gWidth = 1920; gHeight = 1080; }
    for (int i = 1; i + 1 < argc; ++i) if (std::wstring(argv[i]) == L"--size") { unsigned w = 0, h = 0; if (swscanf_s(argv[i + 1], L"%ux%u", &w, &h) == 2 && w >= 640 && h >= 360) { gWidth = w; gHeight = h; } }
    WNDCLASSEXW wc{sizeof wc}; wc.lpfnWndProc = WndProc; wc.hInstance = inst; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW); wc.lpszClassName = L"DamageMeterPreview";
    RegisterClassExW(&wc);
    RECT rc{0, 0, LONG(gWidth), LONG(gHeight)}; AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    gWindow = CreateWindowExW(0, wc.lpszClassName, L"伤害统计预览（不需要开游戏）", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, rc.right - rc.left, rc.bottom - rc.top, nullptr, nullptr, inst, nullptr);
    if (!gWindow || !InitDx()) { MessageBoxW(nullptr, L"无法创建 DirectX 12 窗口。", L"伤害统计预览", MB_ICONERROR); return 1; }
    if (!shooting) ShowWindow(gWindow, SW_SHOWNORMAL);
    IMGUI_CHECKVERSION(); ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO(); io.IniFilename = nullptr; io.LogFilename = nullptr;
    auto addFont = [&](const std::wstring& file) -> ImFont* {
        if (file.empty() || GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES) return nullptr;
        char utf8[MAX_PATH * 3]{}; WideCharToMultiByte(CP_UTF8, 0, file.c_str(), -1, utf8, sizeof utf8, nullptr, nullptr);
        return io.Fonts->AddFontFromFileTTF(utf8, 21.0f);
    };
    wchar_t windows[MAX_PATH]{}; GetWindowsDirectoryW(windows, MAX_PATH);
    auto addFallback = [&]() {   // 名字里思源宋体没有的字（日文假名以外的少见字、符号）退回系统雅黑
        ImFontConfig merge; merge.MergeMode = true;
        char utf8[MAX_PATH * 3]{}; WideCharToMultiByte(CP_UTF8, 0, (std::wstring(windows) + L"\\Fonts\\msyh.ttc").c_str(), -1, utf8, sizeof utf8, nullptr, nullptr);
        if (GetFileAttributesA(utf8) != INVALID_FILE_ATTRIBUTES) io.Fonts->AddFontFromFileTTF(utf8, 21.0f, &merge);
    };
    auto addMore = [&](const std::wstring& file) {   // the DLL's Traditional / Japanese supplement
        if (file.empty() || GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES) return;
        ImFontConfig merge; merge.MergeMode = true;
        char utf8[MAX_PATH * 3]{}; WideCharToMultiByte(CP_UTF8, 0, file.c_str(), -1, utf8, sizeof utf8, nullptr, nullptr);
        io.Fonts->AddFontFromFileTTF(utf8, 21.0f, &merge);
    };
    gBody = addFont(FindAsset(L"fonts\\NotoSerifSC-Regular.ttf")); if (gBody) { addMore(FindAsset(L"fonts\\NotoSerifSC-Regular-i18n.ttf")); addFallback(); }
    gBold = addFont(FindAsset(L"fonts\\NotoSerifSC-SemiBold.ttf")); if (gBold) { addMore(FindAsset(L"fonts\\NotoSerifSC-Semibold-i18n.ttf")); addFallback(); }
    gNumber = addFont(FindAsset(L"fonts\\Cinzel-Bold.ttf"));   // 伤害数字
    if (!gBody) gBody = addFont(std::wstring(windows) + L"\\Fonts\\msyh.ttc");
    if (!gBody) gBody = io.Fonts->AddFontDefault();
    io.FontDefault = gBody;
    ImGui_ImplDX12_InitInfo info{}; info.Device = gDevice; info.CommandQueue = gQueue; info.NumFramesInFlight = int(kFrames);
    info.RTVFormat = DXGI_FORMAT_R8G8B8A8_UNORM; info.SrvDescriptorHeap = gSrvHeap; info.SrvDescriptorAllocFn = AllocSrv; info.SrvDescriptorFreeFn = FreeSrv;
    ImGui_ImplDX12_Init(&info);
    LoadTextures(bgFile);

    Hud hud;
    // 「按键」页：三个 MOD 都在、每个键都是默认（各 MOD 读空 ini 的结果）
    auto mockKeys = [] { hotkeys::State k; for (bool& o : k.owner) o = true; hotkeys::ReadWardrobe("", k); hotkeys::ReadEmote("", k); hotkeys::ReadAbyss("", k); return k; };
    hud.keys = mockKeys();
    bool lanLossShot = false;
    RunTracker tracker;
    std::vector<RunRecord> runs;
    bool fighting = false; double fightT = 0; std::uint32_t serial = 0; int bossIndex = 0;
    U64 simMs = 600000;            // 模拟的游戏时钟
    PopupCache popups; float nextPopup = 0;          // 跳字缓存：和游戏里同一份代码
    int dotLeft[kAilments]{}; float dotNext[kAilments]{};   // 交互预览：中毒、腐败触发后还要跳几下
    bool fastDot = false; float fastNext = 0;                // J：快速持续伤害（每 0.15 秒一下，中毒每 0.3 秒一跳），看合并的数字是否一直亮着
    int restageLeft = 0; float restageNext = 0;              // Y：女爵重演（约 2.5 秒里陆续重放十几段，合成一条）
    float ailBuild[kAilments]{};   // 模拟敌人身上的异常积累
    std::mt19937 rng(7);
    float clock = 0;
    auto nowMs = [&] { return U64(clock * 1000.0f) + 100000; };
    const std::int64_t now0 = std::int64_t(std::time(nullptr));
    auto addFight = [&](const Mock& m, double seconds, bool manualOnly) {
        const U64 dur = U64(seconds * 1000);
        FightRecord r = MakeRecord(m, std::min(1.0, seconds / 60.0), ++serial, dur);
        r.startMs = simMs > dur ? simMs - dur : 0; r.endMs = simMs;
        if (r.boss) std::snprintf(r.bossName, sizeof r.bossName, "%s", kBossNames[bossIndex++ % 6]);
        tracker.AddFight(r, now0);
        hud.FightFinished(r, &tracker.Current(), manualOnly);
    };
    auto endFight = [&](bool manualOnly = false) {
        if (!fighting) return;
        addFight(gMock, fightT, manualOnly);
        fighting = false; fightT = 0;
    };
    auto endRun = [&](RunOutcome outcome, bool pop) {
        simMs += 30000;
        tracker.End(simMs, outcome);
        RunRecord r;
        if (tracker.TakeFinished(r)) { runs.push_back(std::move(r)); if (runs.size() > 20) runs.erase(runs.begin()); if (pop) hud.RunFinished(runs.back()); }
        bossIndex = 0;
    };
    // 一整局：若干场小战斗 + 若干场 Boss 战
    auto playRun = [&](Mock m, int minor, int bosses, double scale, RunOutcome outcome, std::int64_t wall, bool pop) {
        tracker.Begin(simMs, wall);
        for (int i = 0; i < minor + bosses; ++i) {
            Mock f = m; f.boss = i >= minor;
            const double secs = (f.boss ? 70.0 + 25.0 * i : 18.0 + 7.0 * i) * scale;
            simMs += U64(secs * 1000) + 40000;
            addFight(f, secs, true);
        }
        endRun(outcome, pop);
    };
    auto startFight = [&]() { fighting = true; fightT = 0.0; if (!tracker.InRun()) tracker.Begin(simMs, now0); };
    // ago：往前推多少秒（截图摆拍用）
    auto spawnPopup = [&](U64 amount, bool kill, float ago = 0) { popups.Damage(1, amount, kill, false, nowMs() - U64(ago * 1000), U64(Settings::kMergeMs[std::clamp(hud.settings.popupMerge, 0, 3)])); };
    auto spawnStatus = [&](int ail, float add, float ago = 0) {   // 这一下打出的异常积累；积满触发后清零，出血、冻伤带触发伤害
        const U64 t = nowMs() - U64(ago * 1000);
        ailBuild[ail] += add;
        if (ailBuild[ail] >= 1.0f) {
            popups.Status(1, ail, 1.0f, true, t);
            // 和游戏一样：出血、冻伤、发狂紧接着结算一下异常伤害；中毒、腐败之后每 1.3 秒跳一下
            if (ail == 0 || ail == 1 || ail == 5) popups.AilmentDamage(1, ail, 900 + rng() % 700, t + 30);
            if (ail == 2 || ail == 3) { dotLeft[ail] = 8; dotNext[ail] = clock + 1.3f; }
            ailBuild[ail] = 0;
        }
        else popups.Status(1, ail, ailBuild[ail], false, t);
    };
    // 摆拍：ticks 跳异常伤害，最后一跳在 ago 秒前，每跳间隔 1.3 秒
    // 叠层的几层错开着跳：spacing 秒一跳
    auto spawnDot = [&](int ail, int ticks, U64 each, float ago, float spacing = 1.3f) { for (int k = ticks - 1; k >= 0; --k) popups.AilmentDamage(1, ail, each + U64(k % 3) * 7, nowMs() - U64((ago + spacing * float(k)) * 1000)); };
    // 摆拍：重演 n 段重放，最后一段在 ago 秒前、每段隔 spacing 秒
    auto spawnRestage = [&](int n, float ago, float spacing = 0.14f) { for (int k = n - 1; k >= 0; --k) popups.SkillDamage(1, SkillRestage, 90 + U64((k * 37) % 160), false, false, nowMs() - U64((ago + spacing * float(k)) * 1000)); };
    auto seedHistory = [&]() {
        Mock a{3}; playRun(a, 4, 2, 1.0, RunOutcome::Defeat, now0 - 86400 - 3600 * 3, false);
        Mock b{4}; b.unattr = true; playRun(b, 6, 3, 1.3, RunOutcome::Victory, now0 - 3600 * 2, false);
    };

    // 截图脚本：每步一个准备动作 + 跑若干帧 + 截图名
    struct Step { std::function<void()> act; int frames; const wchar_t* shot; };
    auto reset = [&](Mock m) { std::fill(std::begin(ailBuild), std::end(ailBuild), 0.0f); std::fill(std::begin(dotLeft), std::end(dotLeft), 0); hud = Hud{}; gLockedPoise = {}; gPause = HudState::Pause{1}; gShrink = HudState::Pause{1}; gSpeed = HudState::Speed{1}; gBossBars = -1; tracker = RunTracker{}; runs.clear(); fighting = false; fightT = 0; popups.Clear(); gMock = m; gShotMouse = ImVec2(-1, -1); gShotDown = false; serial = 0; bossIndex = 0; hud.keys = mockKeys(); hud.settings.shrinkAllow = 1; };
    auto fightFor = [&](double seconds) { startFight(); fightT = seconds; };
    std::vector<Step> script;
    float netT = 0;   // --net：队友状态循环的时钟
    if (shooting && netMode) {
        // 每张图：把时钟拨到那一秒，跑一小会儿（淡入、闪烁、变卡的亮光）再截
        auto at = [&](float t) { return [&netT, t] { netT = t; }; };
        script = {
            {at(1.0f), 30, L"net-01-连接中-其他人正常"},
            {at(3.6f), 30, L"net-02-都连上"},
            {at(4.0f), 20, L"net-03-一人变卡-亮一下-写出丢包"},
            {at(7.5f), 30, L"net-04-一人断开"},
            {at(9.5f), 30, L"net-05-重连中"},
            {at(12.0f), 30, L"net-06-恢复"},
            {[&] { hud.settings.netStatus = 0; }, 40, L"net-07-设置里关掉"},
        };
    } else if (shooting) {
        script = {
            {[&] { reset(Mock{1}); fightFor(37); }, 40, L"01-实时面板-单人"},
            {[&] { reset(Mock{4}); fightFor(83); }, 40, L"02-实时面板-四人Boss战"},
            {[&] { reset(Mock{6}); fightFor(96); }, 40, L"02b-实时面板-六人Boss战"},
            {[&] { Mock m{4}; m.longNames = true; m.big = true; reset(m); fightFor(312); }, 40, L"03-实时面板-长名字大数字"},
            {[&] { Mock m{6}; m.longNames = true; m.big = true; m.unattr = true; m.synced = 3; reset(m); fightFor(312); }, 40, L"03b-实时面板-六人长名字-两人没连上"},
            {[&] { Mock m{3}; m.unattr = true; m.synced = 1; m.boss = false; reset(m); fightFor(41); hud.settings.showTaken = 1; }, 40, L"04-实时面板-未归属-队友没连上-显示承伤"},
            {[&] { reset(Mock{3}); fightFor(45); }, 1, nullptr},
            {[&] { endFight(true); }, 60, L"05-打完后-面板停留几秒显示已结束"},
            {[] {}, 240, L"06-打完5秒后-实时面板收起"},
            {[&] { reset(Mock{3}); hud.settings.live = 1; }, 40, L"07-一直显示-等待战斗"},
            {[&] { reset(Mock{4}); hud.settings.size = 2; hud.settings.position = 2; fightFor(64); }, 40, L"08-面板大号-左侧"},
            {[&] { reset(Mock{1}); playRun(Mock{1}, 3, 1, 1.0, RunOutcome::Victory, now0, true); }, 50, L"09-一局结束弹出-单人"},
            {[&] { reset(Mock{4}); playRun(Mock{4}, 7, 3, 1.4, RunOutcome::Victory, now0, true); }, 50, L"10-一局结束弹出-四人-全局"},
            {[&] { reset(Mock{6}); playRun(Mock{6}, 7, 3, 1.4, RunOutcome::Victory, now0, true); }, 50, L"10b-一局结束弹出-六人-全局"},
            {[&] { Mock m{4}; m.longNames = true; m.big = true; m.unattr = true; m.leftMember = true; reset(m); playRun(m, 5, 2, 3.0, RunOutcome::Defeat, now0, true); }, 50, L"11-一局结束弹出-长名字大数字未归属有人离队"},
            {[&] { reset(Mock{4}); seedHistory(); Mock c{4}; c.unattr = true; playRun(c, 8, 4, 1.2, RunOutcome::Victory, now0 - 600, false); hud.ToggleHistory(HudState{nullptr, &runs, nullptr}); }, 40, L"12-查看结算-本局全局"},
            {[&] { gIn.nextPage = true; }, 30, L"13-按E-第1场Boss战"},
            {[&] { gIn.nextPage = true; }, 4, nullptr}, {[&] { gIn.nextPage = true; }, 30, L"14-按E-第3场Boss战"},
            {[&] { gIn.left = true; }, 30, L"15-按左-上一局"},
            {[&] { gIn.left = true; }, 30, L"16-按左-再上一局-失败的局"},
            {[&] { reset(Mock{3}); seedHistory(); Mock c{3}; tracker.Begin(simMs, now0); for (int i = 0; i < 3; ++i) { Mock f = c; f.boss = i == 2; simMs += 90000; addFight(f, f.boss ? 96.0 : 25.0, true); } hud.ToggleHistory(HudState{nullptr, &runs, &tracker.Current()}); }, 40, L"17-局中按F9-本局战况进行中"},
            {[&] { reset(Mock{3}); hud.ToggleSettings(); }, 4, nullptr},
            {[&] { gIn.prevPage = true; }, 30, L"17a-F7-最后一页对局-暂停"},
            {[&] { gPause.paused = true; gPause.mine = true; gPause.frozen = 1; gPause.heldSeconds = 42; }, 30, L"17b-对局-自己暂停了-继续"},
            {[&] { gPause.mine = false; std::snprintf(gPause.by, sizeof gPause.by, "灰烬旅人"); }, 30, L"17c-对局-队友暂停了"},
            {[&] { hud.ToggleSettings(); }, 40, L"17d-队友暂停-屏幕上方横幅"},
            {[&] { gPause.mine = true; }, 30, L"17e-自己暂停-横幅"},
            {[&] { gPause = HudState::Pause{2}; hud.ToggleSettings(); }, 30, L"17f-对局-不在出征中"},
            {[&] { reset(Mock{3}); hud.ToggleSettings(); }, 4, nullptr},
            {[&] { gIn.prevPage = true; }, 4, nullptr}, {[&] { gIn.dn = true; }, 30, L"17g-对局-暂停缩圈"},
            {[&] { gIn.right = true; }, 4, nullptr}, {[&] { gShrink.heldSeconds = 12; }, 30, L"17h-对局-自己暂停了缩圈-继续"},
            {[&] { gShrink.mine = false; std::snprintf(gShrink.by, sizeof gShrink.by, "灰烬旅人"); }, 30, L"17h2-对局-队友暂停了缩圈"},
            {[&] { hud.ToggleSettings(); }, 30, L"17i-队友暂停缩圈-横幅"},
            {[&] { gShrink.heldSeconds = 75; }, 300, L"17j-缩圈小提示"},
            {[&] { gShrink.mine = true; }, 30, L"17j2-自己暂停缩圈-小提示"},
            {[&] { gPause.paused = true; gPause.mine = false; std::snprintf(gPause.by, sizeof gPause.by, "灰烬旅人"); }, 30, L"17j3-两种都停-只显示全队暂停"},
            {[&] { gPause = HudState::Pause{1}; gShrink.paused = false; gShrink.mine = false; gShrink.reason = 0; }, 30, L"17k-队友恢复了缩圈"},
            {[] {}, 200, L"17l-恢复提示收起"},
            {[&] { gShrink = HudState::Pause{0}; hud.ToggleSettings(); }, 4, nullptr}, {[&] { gIn.prevPage = true; }, 4, nullptr}, {[&] { gIn.dn = true; }, 30, L"17m-对局-没有无缝联机"},
            {[&] { reset(Mock{3}); hud.ToggleSettings(); }, 4, nullptr}, {[&] { gIn.prevPage = true; }, 4, nullptr}, {[&] { gIn.dn = true; }, 4, nullptr}, {[&] { gIn.dn = true; }, 30, L"17s1-对局-缩圈速度-原速"},
            {[&] { gIn.left = true; }, 40, L"17s2-对局-缩圈速度-按左一档"},
            {[&] { gShotMouse = hud.SpeedStopCenter(60); }, 6, nullptr}, {[&] { gShotDown = true; gIn.pressed = true; }, 3, nullptr}, {[&] { gShotDown = false; }, 40, L"17s3-对局-缩圈速度-点最右一下到60倍"},
            {[&] { gShotDown = true; gIn.pressed = true; }, 3, nullptr}, {[&] { gShotMouse = hud.SpeedStopCenter(-10); }, 40, L"17s4-对局-缩圈速度-拖到十分之一"},
            {[&] { gShotDown = false; }, 4, nullptr}, {[&] { gShotMouse = hud.SpeedStopCenter(10); }, 20, L"17s4b-对局-缩圈速度-鼠标指着10倍"},
            {[&] { gShotMouse = ImVec2(-1, -1); gIn.confirm = true; }, 40, L"17s4c-对局-缩圈速度-回车回原速"},
            {[&] { gSpeed.value = 60; gSpeed.mine = true; }, 4, nullptr},
            {[&] { hud.ToggleSettings(); }, 30, L"17s5-缩圈速度-自己调的-小提示"},
            {[&] { gSpeed.value = -10; gSpeed.mine = false; std::snprintf(gSpeed.by, sizeof gSpeed.by, "灰烬旅人"); }, 30, L"17s6-缩圈速度-队友调的-小提示"},
            {[&] { gSpeed.value = 0; }, 30, L"17s7-缩圈速度-恢复提示"},
            {[&] { gSpeed = HudState::Speed{2}; hud.ToggleSettings(); }, 30, L"17s8-对局-缩圈速度-不在出征中"},
            // 允许调整缩圈：自己的开关、队员看房主的、联机出征途中隐藏
            {[&] { reset(Mock{3}); hud.settings.shrinkAllow = 0; hud.ToggleSettings(); }, 4, nullptr}, {[&] { gIn.prevPage = true; }, 4, nullptr}, {[&] { gIn.dn = true; }, 4, nullptr}, {[&] { gIn.dn = true; }, 30, L"17t1-对局-自己关着-缩圈速度不可用"},
            {[&] { gIn.right = true; }, 20, L"17t2-对局-自己关着-速度按了没反应"},
            {[&] { gIn.dn = true; }, 30, L"17t3-对局-允许调整缩圈-关"},
            {[&] { gIn.right = true; }, 40, L"17t4-对局-允许调整缩圈-开"},
            {[&] { gShrink.ruled = true; gShrink.rule = 0; }, 30, L"17u1-队员-房主关着"},
            {[&] { gIn.right = true; }, 30, L"17u2-队员-按了也不变"},
            {[&] { gIn.up = true; }, 30, L"17u3-队员-缩圈速度不可用"},
            {[&] { gShrink.rule = 1; }, 40, L"17u4-队员-房主开了"},
            {[&] { gIn.dn = true; }, 30, L"17u5-队员-房主开了-规则行"},
            {[&] { gShrink.ruleHidden = true; }, 40, L"17v1-联机出征-允许-隐藏规则行"},
            {[&] { gShrink.rule = 0; }, 40, L"17v2-联机出征-禁止-隐藏规则行"},
            {[&] { reset(Mock{3}); hud.dualGuard = 0; hud.ToggleSettings(); }, 4, nullptr}, {[&] { gIn.prevPage = true; }, 4, nullptr}, {[&] { gIn.prevPage = true; }, 30, L"17n-战斗-左手防御"},
            {[&] { gIn.right = true; }, 30, L"17n2-战斗-左手防御-开"},
            {[&] { hud.dualGuard = -1; }, 30, L"17o-战斗-没有永夜"},
            {[&] { hud.dualGuard = 0; hud.dodgeReady = true; gIn.dn = true; }, 30, L"17p-战斗-按下即翻滚-关"},
            {[&] { gIn.right = true; }, 30, L"17q-战斗-按下即翻滚-开"},
            {[&] { hud.dodgeReady = false; }, 30, L"17r-战斗-按下即翻滚-不可用"},
            {[&] { hud.dodgeReady = true; gIn.dn = true; }, 30, L"17w1-战斗-长按优先锁定倒地队友-关"},
            {[&] { gIn.right = true; }, 30, L"17w2-战斗-长按优先锁定倒地队友-开"},
            {[&] { reset(Mock{3}); hud.ToggleSettings(); }, 30, L"18-F7-第一页画面特效"},
            {[&] { gIn.up = true; }, 30, L"18-0-按类别调整-入口-原样"},
            {[&] { gIn.confirm = true; }, 6, L"18-1a-按类别调整-进页动画"}, {[] {}, 30, L"18-1-按类别调整-默认"},
            {[&] { gIn.back = true; }, 30, nullptr}, {[&] { gIn.dn = true; }, 4, nullptr},
            {[&] { gIn.right = true; }, 30, L"18a-一键设置-省性能"},
            {[&] { gIn.right = true; }, 30, L"18b-一键设置-不刺眼"},
            {[&] { gIn.dn = true; }, 4, nullptr}, {[&] { gIn.right = true; }, 30, L"18c-精简队友-少量-变成自定义"},
            {[&] { gIn.dn = true; }, 4, nullptr}, {[&] { gIn.dn = true; }, 4, nullptr}, {[] {}, 30, L"18c3-按类别调整-入口-数量"},
            {[&] { gIn.confirm = true; }, 6, nullptr}, {[] {}, 30, L"18c4-不刺眼-队友很淡-自己半透明"},
            {[&] { gIn.dn = true; }, 4, nullptr}, {[&] { gIn.right = true; }, 4, nullptr}, {[&] { gIn.right = true; }, 4, nullptr}, {[&] { gIn.right = true; }, 4, nullptr}, {[] {}, 20, L"18c4b-光标移到队友隐藏"}, {[&] { gIn.confirm = true; }, 5, L"18c5a-改档动画"}, {[] {}, 30, L"18c5-潜在能力-队友-隐藏"},
            {[&] { gIn.dn = true; }, 4, nullptr}, {[&] { gIn.left = true; }, 4, nullptr}, {[&] { gIn.left = true; }, 4, nullptr}, {[&] { gIn.confirm = true; }, 30, L"18c6-魔法与祷告-队友-半透明"},
            {[&] { gIn.dn = true; }, 4, nullptr}, {[&] { gIn.dn = true; }, 4, nullptr}, {[&] { gIn.dn = true; }, 4, nullptr}, {[&] { gIn.dn = true; }, 4, nullptr}, {[&] { gIn.dn = true; }, 4, nullptr}, {[&] { gIn.dn = true; }, 4, nullptr}, {[&] { gIn.right = true; }, 4, nullptr}, {[&] { gIn.right = true; }, 4, nullptr}, {[&] { gIn.right = true; }, 4, nullptr}, {[&] { gIn.right = true; }, 4, nullptr}, {[&] { gIn.right = true; }, 4, nullptr}, {[&] { gIn.confirm = true; }, 30, L"18c7-普通攻击-自己-很淡-说明"},
            {[&] { gIn.dn = true; }, 4, nullptr}, {[] {}, 30, L"18c8-身上与武器-说明"},
            {[&] { gIn.dn = true; }, 4, nullptr}, {[] {}, 30, L"18c8b-刀光-说明"},
            {[&] { gIn.dn = true; }, 4, nullptr}, {[] {}, 30, L"18c9-全部-自己-档位不一"},
            {[&] { gIn.confirm = true; }, 5, L"18c9a-全部-整列动画"}, {[] {}, 30, L"18c9b-全部-自己-整列很淡"},
            {[&] { gShotMouse = ImVec2(604, 722); }, 20, L"18c9c-鼠标悬停-刀光-队友半透明"},
            {[&] { gIn.pressed = true; }, 5, L"18c9d-鼠标点选动画"}, {[] {}, 30, L"18c9e-刀光-队友-半透明"},
            {[&] { gShotMouse = ImVec2(-1, -1); }, 2, nullptr},
            {[&] { gIn.back = true; }, 6, L"18c10a-返回动画"}, {[] {}, 30, L"18c10-返回画面特效-显示数量"},
            {[&] { gIn.dn = true; }, 30, L"18d-回到一键设置-自定义"},
            {[&] { gIn.nextPage = true; }, 6, L"18e-换页动画"},
            {[] {}, 30, L"18f-伤害统计页"},
            {[&] { gIn.nextPage = true; }, 40, L"18g-按键页"},
            {[&] { hud.pad.available = 1; gIn.nextPage = true; }, 30, L"18h-手柄页-扳机快速松开"},
            {[&] { gIn.dn = true; }, 30, L"18i-手柄-回弹多少算松开"},
            {[&] { gIn.right = true; }, 30, L"18j-回弹改成45%"},
            {[&] { gIn.dn = true; }, 30, L"18k-再压多少算按下"},
            {[&] { gIn.up = true; }, 4, nullptr}, {[&] { gIn.up = true; }, 4, nullptr}, {[&] { gIn.right = true; }, 30, L"18l-快速松开关掉-下面两项变暗"},
            {[&] { gIn.dn = true; }, 30, L"18m-关着时-深度项的说明"},
            {[&] { hud.pad = decltype(hud.pad){}; }, 30, L"18n-没加载表情轮盘-不可用"},
            {[&] { gIn.nextPage = true; }, 4, nullptr}, {[&] { gIn.nextPage = true; }, 4, nullptr}, {[&] { gIn.nextPage = true; }, 30, nullptr},
            {[&] { gIn.dn = true; }, 4, nullptr}, {[&] { gIn.dn = true; }, 4, nullptr}, {[&] { gIn.dn = true; }, 4, nullptr}, {[&] { gIn.right = true; }, 30, L"19-设置-改面板大小"},
            {[&] { reset(Mock{3}); hud.ToggleSettings(); }, 20, nullptr},
            {[&] { gShotMouse = ImVec2(1700, 160); gShotDown = true; gIn.pressed = true; }, 2, nullptr},
            {[&] { gShotMouse = ImVec2(1420, 560); }, 20, L"19a-设置开着-拖动面板"},
            {[&] { gShotDown = false; }, 20, L"19b-松手-面板位置变成自定义"},
            {[&] { reset(Mock{3}); hud.ToggleSettings(); }, 4, nullptr}, {[&] { gIn.nextPage = true; }, 4, nullptr},
            {[&] { gIn.nextPage = true; }, 40, L"40-按键页"},
            {[&] { gIn.confirm = true; }, 24, L"41-按键-等按键"},
            {[&] { gIn.keys.push_back('J'); }, 30, L"42-按键-衣柜改J-和任务互换"},
            {[&] { gIn.confirm = true; }, 12, nullptr}, {[&] { gIn.keys.push_back('G'); }, 30, L"43-按键-游戏在用的键"},
            {[&] { gIn.back = true; }, 6, nullptr}, {[&] { gIn.up = true; }, 4, nullptr}, {[&] { gIn.up = true; }, 4, nullptr},
            {[&] { gIn.confirm = true; }, 12, nullptr}, {[&] { gIn.keys.push_back('U'); }, 30, L"44-按键-局域网只收F键"},
            {[&] { gIn.keys.push_back(VK_F6); }, 30, L"45-按键-局域网改F6"},
            {[&] { gIn.dn = true; }, 4, nullptr}, {[&] { gIn.confirm = true; }, 30, L"46-按键-恢复默认"},
            {[&] { hud.keys.owner[hotkeys::Abyss] = false; gIn.up = true; }, 30, L"47-按键-没加载永夜"},
            // 遗物→设置里把任务改成了 F5，和衣柜撞了：两行标红
            {[&] { hud.keys.owner[hotkeys::Abyss] = true; hud.keys.vk[hotkeys::BQuest] = VK_F5; gIn.up = true; }, 4, nullptr},
            {[&] { gIn.up = true; }, 4, nullptr}, {[&] { gIn.up = true; }, 4, nullptr},
            {[&] { gIn.up = true; }, 30, L"48-按键-撞键标红"},
            {[&] { reset(Mock{1}); fightFor(12); hud.settings.popupMerge = 0; const U64 v[6] = {4210, 1460, 512, 157, 305, 231}; for (int i = 0; i < 6; ++i) spawnPopup(v[i], i == 1, 0.12f * float(i));
                   spawnStatus(1, 0.45f, 0.5f); spawnStatus(0, 0.72f, 0.12f); spawnStatus(0, 0.12f, 0.02f); }, 8, L"20-伤害数字和异常积累"},
            {[&] { reset(Mock{1}); fightFor(12); for (int i = 0; i < 7; ++i) spawnPopup(180 + 37 * U64(i), false, 0.9f - 0.15f * float(i)); spawnPopup(612, false, 0.6f); }, 8, L"20a-伤害缓存-连续7下合成一个"},
            {[&] { reset(Mock{1}); fightFor(12); spawnPopup(1880, false, 0.1f); spawnStatus(0, 0.8f, 0.3f); spawnStatus(0, 0.3f, 0.08f); }, 4, L"20b-出血积满-爆发"},
            {[] {}, 24, L"20c-出血积满-爆发后"},
            {[&] { reset(Mock{1}); fightFor(12); spawnStatus(4, 0.7f, 0.3f); spawnStatus(4, 0.4f, 0.1f); }, 4, L"20d-睡眠积满-没有伤害显示名字"},
            {[&] { reset(Mock{1}); fightFor(12); spawnPopup(1460, false, 0.15f); spawnStatus(1, 0.8f, 0.4f); spawnStatus(1, 0.3f, 0.1f); }, 4, L"20e-冻伤积满-爆发带冻伤伤害-白字不含"},
            {[] {}, 30, L"20f-冻伤爆发后"},
            {[&] { reset(Mock{1}); fightFor(12); popups.Status(1, 2, 1.0f, true, nowMs() - 400); spawnPopup(388, false, 0.2f); }, 4, L"20g-中毒积满-爆发显示名字"},
            {[&] { reset(Mock{1}); fightFor(12); spawnDot(2, 3, 31, 0.05f, 0.3f); spawnPopup(512, false, 0.3f); }, 4, L"20h-中毒每跳-异常颜色小字"},
            {[&] { reset(Mock{1}); fightFor(12); spawnDot(3, 2, 64, 0.2f, 0.4f); spawnDot(2, 3, 31, 0.05f, 0.3f); }, 4, L"20i-中毒和腐败同时在跳"},
            {[&] { reset(Mock{1}); fightFor(12); hud.settings.statusPopups = 0; spawnPopup(904, false, 0.25f); popups.AilmentDamage(1, 0, 1320, nowMs() - 100); }, 4, L"20j-异常数字关闭-只剩伤害数字"},
            {[&] { reset(Mock{1}); fightFor(12); hud.settings.popups = 0; spawnPopup(904, false, 0.25f); spawnStatus(0, 0.45f, 0.3f); spawnDot(2, 3, 31, 0.05f, 0.3f); }, 4, L"20j1-伤害数字关闭-只剩异常数字"},
            {[&] { reset(Mock{1}); fightFor(12); popups.SkillDamage(1, SkillRestage, 164, false, false, nowMs()); }, 9, L"20j2-重演-刚出现-残影收拢"},
            {[&] { reset(Mock{1}); fightFor(12); spawnPopup(904, false, 0.5f); spawnRestage(9, 0.02f); }, 4, L"20k-女爵重演-重放合成一条"},
            {[&] { popups.SkillDamage(1, SkillRestage, 214, false, false, nowMs()); }, 12, L"20l-重演-又并进一段-轻鼓"},
            {[] {}, 70, L"20m-重演-最后一段后淡出"},
            {[&] { reset(Mock{1}); fightFor(12); spawnPopup(386, false, 0.12f); popups.SkillDamage(1, SkillMark, 2350, false, false, nowMs() - 120); }, 4, L"20n-铁之眼破标-单独一条"},
            {[&] { reset(Mock{1}); fightFor(12); popups.SkillDamage(1, SkillMark, 2350, false, false, nowMs()); }, 3, L"20o-破标-刚出现"},
            {[&] { reset(Mock{1}); fightFor(12); hud.settings.popupMerge = 0; const U64 v[4] = {1460, 512, 157, 305}; for (int i = 0; i < 4; ++i) spawnPopup(v[i], false, 0.12f * float(i));
                   spawnStatus(0, 0.8f, 0.4f); spawnStatus(0, 0.3f, 0.2f); spawnStatus(2, 0.5f, 0.1f); spawnStatus(5, 0.4f, 0.05f); spawnRestage(10, 0.05f); popups.SkillDamage(1, SkillMark, 2350, false, false, nowMs() - 80); }, 4, L"20p-重演破标出血中毒发狂同时"},
            {[&] { reset(Mock{1}); fightFor(12); spawnPopup(2380, false, 0.02f); popups.SkillDamage(1, SkillCrit, 3150, false, false, nowMs() - 20); }, 3, L"20r-致命-刚出现"},
            {[&] { reset(Mock{1}); fightFor(12); spawnPopup(2380, false, 0.3f); popups.SkillDamage(1, SkillCrit, 3150, false, false, nowMs() - 300); }, 4, L"20s-致命-单独一条"},
            {[&] { reset(Mock{1}); fightFor(12); spawnPopup(4860, false, 0.3f); popups.SkillDamage(1, SkillCrit, 12650, true, false, nowMs() - 300); }, 4, L"20t-致命-打死"},
            {[&] { reset(Mock{1}); fightFor(12); hud.settings.popupMerge = 0; const U64 v[3] = {2380, 1512, 657}; for (int i = 0; i < 3; ++i) spawnPopup(v[i], false, 0.25f + 0.2f * float(i));
                   spawnStatus(0, 0.8f, 0.5f); spawnStatus(0, 0.3f, 0.3f); spawnStatus(1, 0.5f, 0.2f); spawnRestage(6, 0.05f); popups.SkillDamage(1, SkillMark, 2350, false, false, nowMs() - 200); popups.SkillDamage(1, SkillCrit, 3150, false, false, nowMs() - 250); }, 4, L"20u-致命重演破标出血同时"},
            {[&] { reset(Mock{1}); fightFor(12); spawnRestage(6, 0.1f); popups.SkillDamage(1, SkillRestage, 520, true, false, nowMs()); }, 6, L"20q-重演打死"},
            {[&] { reset(Mock{1}); hud.Toast("这次启动还没有战斗记录"); }, 20, L"21-提示条"},
            {[&] { reset(Mock{4}); playRun(Mock{4}, 7, 3, 1.4, RunOutcome::Victory, now0, true); }, 50, L"21a-结算自动弹出-F7翻看"},
            {[&] { Mock m{1}; m.boss = false; reset(m); fightFor(18); gLockedPoise = {true, 54.0f, 80.0f, 7, -1}; }, 30, L"22-锁定普通敌人-韧性在头顶血条下"},
            {[&] { gLockedPoise = {true, 30.0f, 80.0f, 7, -1}; }, 10, L"22a-普通敌人掉韧性-淡色残影"},
            {[&] { reset(Mock{4}); fightFor(83); gLockedPoise = {true, 156.0f, 240.0f, 1, 0}; }, 30, L"23-锁定Boss-韧性在Boss血条下"},
            {[&] { gBossBars = 2; gLockedPoise = {}; }, 30, L"23a-两个Boss-没锁定也都显示韧性"},
            {[&] { gBossBars = 3; gLockedPoise = {}; }, 30, L"23b-三个Boss-没锁定也都显示韧性"},
            {[&] { gBossBars = 3; hud.settings.poiseBars = 1; gLockedPoise = {true, 95.0f, 300.0f, 3, 2}; }, 30, L"23c-设置只看锁定-三个Boss只显示锁定的那条"},
            {[&] { hud.settings.poiseBars = 2; gBossBars = 1; gLockedPoise = {true, 54.0f, 80.0f, 7, -1}; }, 30, L"23d-Boss常显-同时锁定小兵"},
            {[&] { hud.settings.poiseNumbers = 0; }, 10, L"23e-韧性数值关闭-只剩细条"},
            {[&] { hud.settings.poiseNumbers = 1; }, 4, nullptr},
            {[&] { gBossBars = 1; gLockedPoise = {true, 6.0f, 240.0f, 1, 0}; }, 20, L"24-锁定Boss-韧性快空"},
            {[&] { gLockedPoise = {true, 0.0f, 240.0f, 1, 0}; }, 4, L"25-锁定Boss-破韧瞬间"},
            {[&] { gBossBars = 0; gLockedPoise = {}; }, 20, L"26-没有Boss也没锁定-不显示韧性"},
            {[&] { reset(Mock{3}); gLockedPoise = {true, 85.0f, 120.0f}; hud.ToggleSettings(); }, 20, nullptr},
            {[&] { gIn.nextPage = true; }, 20, nullptr}, {[&] { gIn.dn = true; }, 3, nullptr},
            {[&] { gIn.dn = true; }, 3, nullptr}, {[&] { gIn.dn = true; }, 3, nullptr},
            {[&] { gIn.dn = true; }, 3, nullptr}, {[&] { gIn.dn = true; }, 3, nullptr},
            {[&] { gIn.dn = true; }, 30, L"27-设置-韧性条默认Boss常显"},
            {[&] { gIn.left = true; }, 20, L"27a-设置-韧性条改成只看锁定"},
            {[&] { gIn.left = true; }, 20, L"27b-设置-韧性条关闭"},
            {[&] { gIn.right = true; }, 3, nullptr}, {[&] { gIn.right = true; }, 3, nullptr},
            {[&] { gIn.dn = true; }, 30, L"27c-设置-韧性数值"},
            {[&] { reset(Mock{3}); fightFor(60); gLockedPoise = {true, 85.0f, 120.0f, 1, 0}; hud.settings.position = 3; hud.settings.panelX = 0.53f; hud.settings.panelY = 0.45f; }, 20, L"28-自定义面板位置-韧性仍在血条下"},
            {[&] { gLockedPoise = {true, -1.0f, 120.0f, 1, 0}; }, 20, L"29-锁定读数无效-隐藏"},
        };
    } else if (!netMode) { seedHistory(); gLockedPoise = {true, 85.0f, 120.0f, 7, -1}; hud.pad.available = 1; hud.dualGuard = 0; hud.dodgeReady = true; }   // 双击预览：手柄页当作装了表情轮盘，战斗页当作有永夜
    if (shooting && !netMode) {
        const std::vector<Step> lanSteps = {
            {[&] { reset(Mock{2}); lanLossShot = true; }, 40, L"lan-01-62ms-丢包10%"},
            {[&] { reset(Mock{1}); lanLossShot = false; hud.Toast(T(link::LanBackendNotice(true)),15.0f); }, 60, L"lan-02-模拟器被拦提示"},
        };
        if (breakMode) script = {{[] {}, 60, L"b0-前"}, {[] {}, 39, L"b1-破韧"}, {[] {}, 8, L"b2-倒地"}, {[] {}, 103, L"b3-窗口"}, {[] {}, 163, L"b4-再次破韧"}, {[] {}, 300, L"b5-快结束"}, {[] {}, 130, L"b6-恢复"}};
        else if (lanReview) script = lanSteps;
        else script.insert(script.end(),lanSteps.begin(),lanSteps.end());
    }
    size_t stepAt = 0; int stepFrame = 0;
    FILE* bench = nullptr;
    if (!benchFile.empty() && _wfopen_s(&bench, benchFile.c_str(), L"w") == 0 && bench) std::fputs("step\tframes\tavg_us\tmax_us\tvertices\ttex_upload_frames\tbaked_sizes\tglyph_rects\n", bench);
    double benchSum = 0, benchMax = 0; int benchFrames = 0; int benchVerts = 0, benchUploads = 0; std::wstring benchStep;
    LARGE_INTEGER freq, last; QueryPerformanceFrequency(&freq); QueryPerformanceCounter(&last);
    MSG msg{};
    for (;;) {
        bool quit = false;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { if (msg.message == WM_QUIT) quit = true; TranslateMessage(&msg); DispatchMessageW(&msg); }
        if (quit) break;
        if (gResize && gWidth > 0 && gHeight > 0) { WaitGpu(); ReleaseTargets(); gSwap->ResizeBuffers(kFrames, gWidth, gHeight, DXGI_FORMAT_R8G8B8A8_UNORM, 0); CreateTargets(); gResize = false; }
        LARGE_INTEGER now; QueryPerformanceCounter(&now);
        float dt = float(double(now.QuadPart - last.QuadPart) / double(freq.QuadPart)); last = now;
        if (shooting) dt = 1.0f / 60.0f;
        const wchar_t* shotName = nullptr;
        if (shooting) {
            if (stepAt >= script.size()) break;
            Step& st = script[stepAt];
            if (stepFrame == 0 && st.act) st.act();
            if (++stepFrame >= st.frames) { shotName = st.shot; ++stepAt; stepFrame = 0; }
        }
        clock += dt; simMs += U64(dt * 1000.0f); netT += dt;
        // 预览自己的按键：和游戏一样只有 F7，另加模拟开关
        HudState state; state.runs = &runs; state.current = tracker.InRun() ? &tracker.Current() : nullptr;
        int captured = 0;
        for (int k : gIn.keys) {
            if (hud.Capturing()) { if (!captured && (hotkeys::Capturable(k) || k == VK_F7)) captured = k; continue; }
            switch (k) {
            case VK_F7: hud.ToggleSettings(); break;
            case '1': gMock.party = 1; break; case '2': gMock.party = 2; break; case '3': gMock.party = 3; break; case '4': gMock.party = 4; break; case '5': gMock.party = 5; break; case '6': gMock.party = 6; break;
            case 'L': gMock.longNames = !gMock.longNames; break;
            case 'J': fastDot = !fastDot; fastNext = clock; hud.Toast(fastDot ? "快速持续伤害：开（J 关）" : "快速持续伤害：关"); break;
            case 'Y': restageLeft = 16; restageNext = clock; break;
            case 'C': spawnPopup(U64(1500 + rng() % 2500), false); popups.SkillDamage(1, SkillCrit, U64(1800 + rng() % 3000), false, false, nowMs()); break;
            case 'M': spawnPopup(U64(300 + rng() % 500), false); popups.SkillDamage(1, SkillMark, U64(1800 + rng() % 900), false, false, nowMs()); break;
            case 'B': gMock.big = !gMock.big; break;
            case 'U': gMock.unattr = !gMock.unattr; break;
            case 'N': gMock.synced = gMock.synced < 0 ? 0 : -1; break;
            case 'H': gMock.boss = !gMock.boss; hud.Toast(gMock.boss ? "下一场：Boss 战" : "下一场：普通战斗"); break;
            case 'Z': gPause.paused = !gPause.paused; gPause.mine = false; gPause.heldSeconds = 0; std::snprintf(gPause.by, sizeof gPause.by, "灰烬旅人"); break;
            case 'X': gShrink.paused = !gShrink.paused; gShrink.mine = false; gShrink.reason = 0; gShrink.heldSeconds = 0; std::snprintf(gShrink.by, sizeof gShrink.by, "灰烬旅人"); break;
            case 'V': {   // 缩圈规则：自己的 → 队员（房主关、房主开）→ 联机出征隐藏（禁止、允许）→ 自己的
                static int step = 0; step = (step + 1) % 5;
                gShrink.ruled = step == 1 || step == 2; gShrink.ruleHidden = step >= 3; gShrink.rule = step == 2 || step == 4 ? 1 : 0;
                static const char* names[] = {"自己的开关", "队员：房主关着", "队员：房主开了", "联机出征：禁止", "联机出征：允许"};
                hud.Toast(names[step]); break;
            }
            case 'G': if (fighting) endFight(); else startFight(); break;
            case 'R': endFight(true); endRun(RunOutcome::Victory, true); break;
            case 'T': endFight(true); endRun(RunOutcome::Defeat, true); break;
            case 'P': gLockedPoise.valid = !gLockedPoise.valid; if (gLockedPoise.maximum <= 0) { gLockedPoise.remaining = 85; gLockedPoise.maximum = 120; } break;
            case 'O': gLockedPoise.remaining = gLockedPoise.remaining > 0 ? std::max(0.0f, gLockedPoise.remaining - 20) : gLockedPoise.maximum; break;
            case 'K': {   // 锁定对象轮换：普通敌人 → 1 个 Boss → 2 个 Boss 锁上面 → 3 个 Boss 锁最上面 → 3 个 Boss 锁最下面
                static int pick = 0; pick = (pick + 1) % 5;
                const int bars[5] = {0, 1, 2, 3, 3}, slots[5] = {-1, 0, 1, 2, 0};
                gBossBars = bars[pick]; gLockedPoise.bossSlot = slots[pick]; gLockedPoise.handle = U64(pick + 1); gLockedPoise.valid = true;
                if (gLockedPoise.maximum <= 0) { gLockedPoise.remaining = 85; gLockedPoise.maximum = 120; }
                break;
            }
            default: break;
            }
        }
        state.current = tracker.InRun() ? &tracker.Current() : nullptr;
        if (fighting) {
            fightT += dt;
            if (!shooting && clock >= nextPopup && hud.settings.popups) {
                nextPopup = clock + 0.25f + float(rng() % 40) / 100.0f; spawnPopup(U64(80 + rng() % (rng() % 5 == 0 ? 4000 : 900)), rng() % 13 == 0);
                static constexpr int kTryAil[4] = {0, 0, 1, 2};   // 出血、冻伤、中毒轮着积
                if (rng() % 2 == 0) spawnStatus(kTryAil[rng() % 4], 0.14f + float(rng() % 16) / 100.0f);
            }
            if (!shooting && fightT > 75) endFight();
        }
        if (!shooting && fastDot && clock >= fastNext) {
            const bool poison = int(fastNext / 0.15f) % 2 == 0;
            fastNext = clock + 0.15f; spawnPopup(U64(36 + rng() % 12), false);
            if (poison) popups.AilmentDamage(1, 2, U64(14 + rng() % 4), nowMs());
        }
        if (!shooting && restageLeft > 0 && clock >= restageNext) {   // 重演：重放的段隔得不匀，中间停一下（看停顿后再并进去不闪）
            popups.SkillDamage(1, SkillRestage, U64(60 + rng() % 220), false, false, nowMs()); --restageLeft;
            restageNext = clock + 0.08f + float(rng() % 18) / 100.0f + (restageLeft == 8 ? 1.4f : 0.0f);
        }
        if (!shooting) for (int k = 0; k < kAilments; ++k) if (dotLeft[k] > 0 && clock >= dotNext[k]) {
            popups.AilmentDamage(1, k, U64(k == 2 ? 28 + rng() % 9 : 60 + rng() % 15), nowMs()); --dotLeft[k]; dotNext[k] = clock + 1.3f;
        }
        popups.Expire(nowMs());
        FightRecord live;
        if (fighting) { live = MakeRecord(gMock, std::min(1.0, fightT / 60.0), serial + 1, U64(fightT * 1000)); state.live = &live; }
        state.lockedPoise = gLockedPoise;
        if (gPause.paused && !shooting) gPause.heldSeconds += dt;
        state.pause = gPause;
        if (gShrink.paused && !shooting) gShrink.heldSeconds += dt;
        {   // 房间规则照工作线程的算法：不是队员就看自己的设置，不允许时两行 available = 3
            auto shrink = gShrink; auto speed = gSpeed;
            if (!shrink.ruled && !shrink.ruleHidden) shrink.rule = hud.settings.shrinkAllow;
            if (!shrink.rule) {
                if (shrink.available) shrink.available = 3;
                if (speed.available) speed.available = 3;
                gShrink.paused = shrink.paused = false; gSpeed.value = speed.value = 0;
            }
            state.shrink = shrink; state.speed = speed;
        }
        state.party = PartyOf(gMock);
        state.status.party = gMock.party; state.status.synced = gMock.synced < 0 ? gMock.party - 1 : gMock.synced;
        LARGE_INTEGER benchBegin; QueryPerformanceCounter(&benchBegin);
        ImGui_ImplDX12_NewFrame();
        io.DisplaySize = ImVec2(float(gWidth), float(gHeight)); io.DeltaTime = std::max(dt, 1e-4f);
        ImGui::NewFrame();
        const int bossBars = gBossBars >= 0 ? gBossBars : (fighting && gMock.boss ? 1 : 0);
        const bool enemyTag = gLockedPoise.valid && gLockedPoise.bossSlot < 0;
        DrawBackdrop(ImGui::GetBackgroundDrawList(), io.DisplaySize, breakMode ? 0 : bossBars, enemyTag && !breakMode);
        if (breakMode) { breakT = std::fmod(breakT + dt, 14.0f); hud.settings.live = 2; DrawBreakScene(ImGui::GetBackgroundDrawList(), io.DisplaySize, breakT, state); }
        if (netMode || lanLossShot) {   // 联机延迟：真实截图里是三个队友（1、2、3），示意画面五个
            const bool real = gBgReal;
            const int count = lanLossShot ? 1 : real ? 3 : 5;
            const char* const* names = real ? kNetShotNames : kNetNames;
            if (!real) DrawMockPanels(ImGui::GetBackgroundDrawList(), io.DisplaySize, names, count);
            static constexpr int kRealWho[3] = {0, 2, 4};
            for (int k = 0; k < count; ++k) {
                NetTag tag; tag.id = U64(k + 1); tag.rank = k; std::snprintf(tag.name, sizeof tag.name, "%s", names[k]);
                tag.link = NetAt(real ? kRealWho[k] : k, netT);
                if (lanLossShot) {
                    link::Echo echo;
                    const auto seq = echo.Ping(1000,1000000);
                    (void)echo.Pong(seq,1000000,1082000,1082);
                    tag.link = echo.Read(1100);
                    const auto data = link::ParseLanLink("EldenNR-LanLink 1 100000\n1 100 999\n",100000);
                    tag.link.lossIn = tag.link.lossOut = static_cast<float>(data.LossFor(tag.id,1,100000)) / 1000.0f;
                }
                state.netTags.push_back(tag);
            }
            state.hudScale = hudScale;
        }
        // 和游戏覆盖层同样的规则：Boss 常显时每条 Boss 血条都有（示意读数），锁定的那条用锁定读数；锁定普通敌人放头顶血条下
        const float mockRem[3] = {156, 410, 95}, mockMax[3] = {240, 600, 300};
        for (int i = 0; !breakMode && i < bossBars && i < 3; ++i) {
            const bool lockedHere = gLockedPoise.Valid() && gLockedPoise.bossSlot == i;
            if (!lockedHere && hud.settings.poiseBars != 2) continue;
            auto& bar = state.poiseBars[size_t(i)];
            bar.valid = true; bar.anchor = BossBarAnchor(io.DisplaySize, i); bar.key = U64(100 + i);
            bar.remaining = lockedHere ? gLockedPoise.remaining : mockRem[i]; bar.maximum = lockedHere ? gLockedPoise.maximum : mockMax[i];
        }
        if (!breakMode && gLockedPoise.Valid() && gLockedPoise.bossSlot < 0) {
            auto& bar = state.poiseBars[3];
            bar.valid = true; bar.anchor = EnemyTagAnchor(io.DisplaySize, kTagX, kTagY); bar.key = gLockedPoise.handle;
            bar.remaining = gLockedPoise.remaining; bar.maximum = gLockedPoise.maximum;
        }
        const float s = std::min(io.DisplaySize.x / 1920.0f, io.DisplaySize.y / 1080.0f);
        for (const auto& e : popups.Entries()) state.popups.push_back({e.id, io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.52f - 200 * s, float(nowMs() - e.lastMs) / 1000.0f, e.amount, e.kill, e.summon, e.ailment, e.build, e.proc, e.dot, e.hits, float(nowMs() - (e.bornMs ? e.bornMs : e.lastMs)) / 1000.0f, e.fromAmount, float(e.gapMs) / 1000.0f, e.skill});
        if (!shooting && speedMode) {
            static int n = 0; ++n;
            if (n == 10) hud.ToggleSettings();
            if (n == 14) gIn.prevPage = true;
            if (n == 18 || n == 22) gIn.dn = true;
        }
        UiInput in{}; in.dt = dt; in.mouse = shooting ? gShotMouse : gIn.mouse; in.mouseValid = in.mouse.x >= 0; in.mousePressed = gIn.pressed;
        in.mouseDown = shooting ? gShotDown : (GetForegroundWindow() == gWindow && (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0); in.wheel = gIn.wheel;
        in.up = gIn.up; in.down = gIn.dn; in.left = gIn.left; in.right = gIn.right; in.confirm = gIn.confirm; in.back = gIn.back; in.prevPage = gIn.prevPage; in.nextPage = gIn.nextPage; in.key = captured;
        const ImVec2 savedMouse = gIn.mouse; gIn = Pending{}; gIn.mouse = savedMouse;
        UiAssets assets; assets.atlas = gAtlas.tex ? ImTextureID(gAtlas.gpu.ptr) : ImTextureID{}; assets.body = gBody; assets.bold = gBold; assets.number = gNumber;
        hud.Frame(ImGui::GetForegroundDrawList(), io.DisplaySize, in, state, assets);
        if (hud.TakePauseRequest()) { gPause.paused = !gPause.paused; gPause.mine = true; gPause.frozen = gPause.paused ? 1 : 0; gPause.heldSeconds = 0; }
        if (const int v = hud.TakeSpeedRequest(); v != speed::kNone) { gSpeed.value = v; gSpeed.mine = true; gSpeed.reason = 0; }
        if (hud.TakeShrinkRequest()) { gShrink.paused = !gShrink.paused; gShrink.mine = true; gShrink.reason = 0; gShrink.heldSeconds = 0; }
        { int written[hotkeys::kBinds]{}; (void)hud.TakeKeyWrites(written); }   // 预览不写 ini
        if (!shooting && netMode) {
            char note[200]; std::snprintf(note, sizeof note, "联机延迟预览：队友 20 秒一轮（变卡、断开、重连）  现在 %.1f 秒   F7 设置里可以关掉", std::fmod(netT, 20.0f));
            const float w = gBody->CalcTextSizeA(17 * s, FLT_MAX, 0, note).x;
            ImGui::GetForegroundDrawList()->AddText(gBody, 17 * s, ImVec2((io.DisplaySize.x - w) * 0.5f, io.DisplaySize.y - 30 * s), IM_COL32(170, 166, 156, 220), note);
        } else if (!shooting && !breakMode) {
            char note[800];
            std::snprintf(note, sizeof note, "预览（画面是示意）  G 开打/打完   P 锁定/解锁   O 减少韧性   K 换锁定对象(小兵/多Boss)   H 下一场是否 Boss   R 本局胜利结束   T 本局失败结束   1-6 人数(%d)   L 长名字   B 大数字   U 未归属   N 队友没连上   J 快速持续伤害   Y 女爵重演   M 铁之眼破标   C 致命一击   Z 队友暂停/继续  ——  F7 设置  F8 显示/隐藏  F9 本局结算  F10 伤害数字  F12 清空本场", gMock.party);
            const float w = gBody->CalcTextSizeA(17 * s, FLT_MAX, 0, note).x;
            ImGui::GetForegroundDrawList()->AddText(gBody, 17 * s, ImVec2((io.DisplaySize.x - w) * 0.5f, io.DisplaySize.y - 30 * s), IM_COL32(170, 166, 156, 220), note);
        }
        ImGui::Render();
        if (bench && ImGui::GetDrawData()->Textures)
            for (ImTextureData* tex : *ImGui::GetDrawData()->Textures) if (tex->Status != ImTextureStatus_OK) { ++benchUploads; break; }
        const UINT bi = gSwap->GetCurrentBackBufferIndex();
        gAllocator[bi]->Reset(); gList->Reset(gAllocator[bi], nullptr);
        D3D12_RESOURCE_BARRIER b{}; b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; b.Transition.pResource = gBack[bi];
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES; b.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT; b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
        gList->ResourceBarrier(1, &b);
        const float clear[4] = {0.05f, 0.05f, 0.07f, 1};
        gList->ClearRenderTargetView(gRtv[bi], clear, 0, nullptr);
        gList->OMSetRenderTargets(1, &gRtv[bi], FALSE, nullptr);
        ID3D12DescriptorHeap* heaps[] = {gSrvHeap}; gList->SetDescriptorHeaps(1, heaps);
        ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), gList);
        if (bench) {
            LARGE_INTEGER benchEnd; QueryPerformanceCounter(&benchEnd);
            const double us = double(benchEnd.QuadPart - benchBegin.QuadPart) * 1e6 / double(freq.QuadPart);
            benchSum += us; benchMax = std::max(benchMax, us); ++benchFrames; benchVerts = std::max(benchVerts, ImGui::GetDrawData()->TotalVtxCount);
            if (shotName) {
                char name[256]{}; WideCharToMultiByte(CP_UTF8, 0, shotName, -1, name, sizeof name, nullptr, nullptr);
                const ImFontAtlasBuilder* builder = io.Fonts->Builder;
                std::fprintf(bench, "%s\t%d\t%.1f\t%.1f\t%d\t%d\t%d\t%d\n", name, benchFrames, benchSum / benchFrames, benchMax, benchVerts,
                    benchUploads, builder ? builder->BakedMap.Data.Size : -1, builder ? builder->RectsPackedCount : -1);
                benchSum = benchMax = 0; benchFrames = 0; benchVerts = 0; benchUploads = 0;
            }
        }
        ID3D12Resource* readback = nullptr; D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
        if (shotName) {
            D3D12_RESOURCE_DESC bd = gBack[bi]->GetDesc(); UINT64 bytes = 0;
            gDevice->GetCopyableFootprints(&bd, 0, 1, 0, &fp, nullptr, nullptr, &bytes);
            D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_READBACK;
            D3D12_RESOURCE_DESC rd{}; rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; rd.Width = bytes; rd.Height = 1; rd.DepthOrArraySize = 1; rd.MipLevels = 1; rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            gDevice->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readback));
            b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET; b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE; gList->ResourceBarrier(1, &b);
            D3D12_TEXTURE_COPY_LOCATION src{}; src.pResource = gBack[bi]; src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            D3D12_TEXTURE_COPY_LOCATION dst{}; dst.pResource = readback; dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; dst.PlacedFootprint = fp;
            gList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
            b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE; b.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
        } else { b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET; b.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT; }
        gList->ResourceBarrier(1, &b);
        gList->Close(); ID3D12CommandList* lists[] = {gList}; gQueue->ExecuteCommandLists(1, lists);
        gSwap->Present(1, 0);
        WaitGpu();
        if (readback) {
            unsigned char* data = nullptr; D3D12_RANGE range{0, SIZE_T(fp.Footprint.RowPitch) * fp.Footprint.Height};
            if (SUCCEEDED(readback->Map(0, &range, reinterpret_cast<void**>(&data)))) {
                std::vector<unsigned char> bgra(size_t(fp.Footprint.RowPitch) * fp.Footprint.Height);
                for (size_t i = 0; i + 3 < bgra.size(); i += 4) { bgra[i] = data[i + 2]; bgra[i + 1] = data[i + 1]; bgra[i + 2] = data[i]; bgra[i + 3] = 255; }
                readback->Unmap(0, nullptr);
                SavePng(shotDir + L"\\" + shotName + L".png", bgra.data(), fp.Footprint.Width, fp.Footprint.Height, fp.Footprint.RowPitch);
            }
            readback->Release();
        }
    }
    WaitGpu();
    if (bench) std::fclose(bench);
    ImGui_ImplDX12_Shutdown(); ImGui::DestroyContext();
    return 0;
}
