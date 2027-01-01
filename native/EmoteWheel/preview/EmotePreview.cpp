// 表情轮盘预览: a mock game screen running the real wheel, popups and the
// in-game settings panel (wheel's last tab) with the same UI, sticker library,
// GIF decoder and GPU cache as the game DLL. For review and scripted checks;
// players use the panel inside the game.
// Party chat runs the same way: quick phrases on the wheel, Enter on the open
// wheel types a line, 4 makes a teammate say something.
//   EmotePreview.exe                      interactive
//   EmotePreview.exe --shot <dir>         scripted run, saves PNG keyframes
//   --root <dir>  sticker/settings root (default: exe directory)   --size WxH
//   --sortie <png>  the 出击 screen  with the 「联机大厅」 entry over it; hover and click it.
//                   With --shot: idle and hover keyframes of the entry instead of the wheel run.
#include "EmoteConfig.h"
#include "EmoteGpu.h"
#include "EmoteLibrary.h"
#include "EmoteMute.h"
#include "EmotePages.h"
#include "EmotePicker.h"
#include "EmoteSettingsUi.h"
#include "EmoteUi.h"
#include "EmoteWheelInput.h"
#include "EmoteSerifFont.h"
#include <Windows.h>
#include <shellapi.h>
#include <Xinput.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wincodec.h>
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
#include "imgui.h"
#include "imgui_impl_dx12.h"
#include "imgui_impl_win32.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace ew {
static FILE* g_traceFile = nullptr;
void Trace(const char* stage, const char* format, ...) noexcept {
    char text[1024]{}; va_list args; va_start(args, format); vsnprintf(text, sizeof(text), format, args); va_end(args);
    std::printf("%s|%s\n", stage, text);
    if (g_traceFile) { std::fprintf(g_traceFile, "%s|%s\n", stage, text); std::fflush(g_traceFile); }
}
}

namespace {
using U64 = std::uint64_t;
namespace cfg = ew::config;
namespace pad = ew::config::pad;
template<class T> void Release(T*& p) noexcept { if (p) p->Release(); p = nullptr; }
constexpr UINT Frames = 3;
struct FrameContext { ID3D12CommandAllocator* allocator = nullptr; ID3D12Resource* target = nullptr; D3D12_CPU_DESCRIPTOR_HANDLE rtv{}; U64 fence = 0; };
HWND g_window = nullptr;
bool g_escDown = false; // scripted Esc for the settings panel self-test
ID3D12Device* g_device = nullptr; ID3D12CommandQueue* g_queue = nullptr; IDXGISwapChain3* g_swap = nullptr;
ID3D12DescriptorHeap* g_rtvHeap = nullptr; ID3D12GraphicsCommandList* g_list = nullptr; ID3D12Fence* g_fence = nullptr; HANDLE g_fenceEvent = nullptr;
FrameContext g_frames[Frames]{}; U64 g_fenceValue = 0;
ew::gpu::DescriptorPool g_pool; ew::gpu::StickerCache g_cache;
UINT g_width = 1920, g_height = 1080, g_pendingW = 0, g_pendingH = 0;
float g_mouseDx = 0, g_mouseDy = 0; int g_scroll = 0; bool g_leftClick = false, g_rightClick = false;
bool g_typing = false; // the chat box is open: its clicks are 指着屏蔽's, not ImGui's (they would take the text field's focus)
using XInputStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
XInputStateFn g_xinput = nullptr;

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_INPUT) {
        RAWINPUT raw{}; UINT size = sizeof(raw);
        if (GetRawInputData(reinterpret_cast<HRAWINPUT>(l), RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) != UINT(-1) && raw.header.dwType == RIM_TYPEMOUSE) {
            if (!(raw.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE)) { g_mouseDx += static_cast<float>(raw.data.mouse.lLastX); g_mouseDy += static_cast<float>(raw.data.mouse.lLastY); }
            const USHORT b = raw.data.mouse.usButtonFlags;
            if (b & RI_MOUSE_LEFT_BUTTON_DOWN) g_leftClick = true;
            if (b & RI_MOUSE_RIGHT_BUTTON_DOWN) g_rightClick = true;
            if (b & RI_MOUSE_WHEEL) g_scroll += static_cast<SHORT>(raw.data.mouse.usButtonData) < 0 ? 1 : -1;
        }
    }
    if (msg == WM_SIZE && w != SIZE_MINIMIZED) { g_pendingW = LOWORD(l); g_pendingH = HIWORD(l); }
    const bool button = msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || msg == WM_LBUTTONDBLCLK || msg == WM_RBUTTONDOWN || msg == WM_RBUTTONUP || msg == WM_RBUTTONDBLCLK;
    if (!(g_typing && button) && ImGui_ImplWin32_WndProcHandler(hwnd, msg, w, l)) return 1;
    if (msg == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(hwnd, msg, w, l);
}
void WaitGpu() {
    const U64 v = ++g_fenceValue; g_queue->Signal(g_fence, v);
    if (g_fence->GetCompletedValue() < v) { g_fence->SetEventOnCompletion(v, g_fenceEvent); WaitForSingleObject(g_fenceEvent, INFINITE); }
}
bool CreateTargets() {
    const UINT inc = g_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    auto handle = g_rtvHeap->GetCPUDescriptorHandleForHeapStart();
    for (UINT i = 0; i < Frames; ++i) {
        if (FAILED(g_swap->GetBuffer(i, IID_PPV_ARGS(&g_frames[i].target)))) return false;
        g_device->CreateRenderTargetView(g_frames[i].target, nullptr, handle); g_frames[i].rtv = handle; handle.ptr += inc;
    }
    return true;
}
bool InitD3D() {
    if (FAILED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&g_device)))) return false;
    D3D12_COMMAND_QUEUE_DESC q{}; q.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    if (FAILED(g_device->CreateCommandQueue(&q, IID_PPV_ARGS(&g_queue)))) return false;
    D3D12_DESCRIPTOR_HEAP_DESC rtv{}; rtv.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV; rtv.NumDescriptors = Frames;
    if (FAILED(g_device->CreateDescriptorHeap(&rtv, IID_PPV_ARGS(&g_rtvHeap))) || !g_pool.Create(g_device, 256)) return false;
    IDXGIFactory4* factory = nullptr; IDXGISwapChain1* swap1 = nullptr;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return false;
    DXGI_SWAP_CHAIN_DESC1 sd{}; sd.Width = g_width; sd.Height = g_height; sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.BufferCount = Frames; sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    const bool ok = SUCCEEDED(factory->CreateSwapChainForHwnd(g_queue, g_window, &sd, nullptr, nullptr, &swap1)) && SUCCEEDED(swap1->QueryInterface(IID_PPV_ARGS(&g_swap)));
    Release(swap1); Release(factory);
    if (!ok) return false;
    for (UINT i = 0; i < Frames; ++i)
        if (FAILED(g_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&g_frames[i].allocator)))) return false;
    if (!CreateTargets()) return false;
    if (FAILED(g_device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, g_frames[0].allocator, nullptr, IID_PPV_ARGS(&g_list)))) return false;
    g_list->Close();
    if (FAILED(g_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g_fence)))) return false;
    g_fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    return true;
}
void ApplyResize() {
    if (!g_pendingW || !g_pendingH || (g_pendingW == g_width && g_pendingH == g_height)) return;
    WaitGpu();
    for (auto& f : g_frames) Release(f.target);
    if (SUCCEEDED(g_swap->ResizeBuffers(Frames, g_pendingW, g_pendingH, DXGI_FORMAT_UNKNOWN, 0))) { g_width = g_pendingW; g_height = g_pendingH; }
    CreateTargets();
}
std::string FontPath(const wchar_t* file) {
    wchar_t windows[MAX_PATH]{}; GetWindowsDirectoryW(windows, MAX_PATH);
    const std::wstring w = std::wstring(windows) + L"\\Fonts\\" + file;
    char out[MAX_PATH * 3]{}; WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, out, sizeof(out), nullptr, nullptr);
    return out;
}
bool SavePng(const std::wstring& path, const std::vector<std::uint8_t>& bgra, UINT w, UINT h) {
    IWICImagingFactory* f = nullptr; IWICStream* s = nullptr; IWICBitmapEncoder* e = nullptr; IWICBitmapFrameEncode* fr = nullptr;
    bool ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) && SUCCEEDED(f->CreateStream(&s)) &&
        SUCCEEDED(s->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) && SUCCEEDED(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &e)) &&
        SUCCEEDED(e->Initialize(s, WICBitmapEncoderNoCache)) && SUCCEEDED(e->CreateNewFrame(&fr, nullptr)) && SUCCEEDED(fr->Initialize(nullptr)) && SUCCEEDED(fr->SetSize(w, h));
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    ok = ok && SUCCEEDED(fr->SetPixelFormat(&fmt)) && IsEqualGUID(fmt, GUID_WICPixelFormat32bppBGRA) &&
        SUCCEEDED(fr->WritePixels(h, w * 4, static_cast<UINT>(bgra.size()), const_cast<BYTE*>(bgra.data()))) && SUCCEEDED(fr->Commit()) && SUCCEEDED(e->Commit());
    Release(fr); Release(e); Release(s); Release(f);
    return ok;
}
// --sortie: the screenshot becomes a texture drawn behind the entry. One-off upload, waited for.
bool LoadBackground(const std::wstring& path, ImTextureID& id) {
    IWICImagingFactory* f = nullptr; IWICBitmapDecoder* dec = nullptr; IWICBitmapFrameDecode* fr = nullptr; IWICFormatConverter* conv = nullptr;
    UINT w = 0, h = 0; std::vector<std::uint8_t> rgba;
    bool ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) &&
        SUCCEEDED(f->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)) && SUCCEEDED(dec->GetFrame(0, &fr)) &&
        SUCCEEDED(fr->GetSize(&w, &h)) && w && h && w <= 8192 && h <= 8192 && SUCCEEDED(f->CreateFormatConverter(&conv)) &&
        SUCCEEDED(conv->Initialize(fr, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom));
    if (ok) { rgba.resize(static_cast<std::size_t>(w) * h * 4); ok = SUCCEEDED(conv->CopyPixels(nullptr, w * 4, static_cast<UINT>(rgba.size()), rgba.data())); }
    Release(conv); Release(fr); Release(dec); Release(f);
    if (!ok) return false;
    D3D12_HEAP_PROPERTIES gpuHeap{}; gpuHeap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_HEAP_PROPERTIES uploadHeap{}; uploadHeap.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC td{}; td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; td.Width = w; td.Height = h; td.DepthOrArraySize = 1; td.MipLevels = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM; td.SampleDesc.Count = 1;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{}; U64 total = 0;
    g_device->GetCopyableFootprints(&td, 0, 1, 0, &fp, nullptr, nullptr, &total);
    D3D12_RESOURCE_DESC bd{}; bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = total; bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1;
    bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ID3D12Resource* texture = nullptr; ID3D12Resource* upload = nullptr; void* mapped = nullptr;
    ok = SUCCEEDED(g_device->CreateCommittedResource(&gpuHeap, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&texture))) &&
        SUCCEEDED(g_device->CreateCommittedResource(&uploadHeap, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload))) &&
        SUCCEEDED(upload->Map(0, nullptr, &mapped));
    if (ok) {
        for (UINT y = 0; y < h; ++y) std::memcpy(static_cast<std::uint8_t*>(mapped) + fp.Offset + static_cast<std::size_t>(y) * fp.Footprint.RowPitch, rgba.data() + static_cast<std::size_t>(y) * w * 4, static_cast<std::size_t>(w) * 4);
        upload->Unmap(0, nullptr);
        ok = SUCCEEDED(g_frames[0].allocator->Reset()) && SUCCEEDED(g_list->Reset(g_frames[0].allocator, nullptr));
    }
    if (ok) {
        D3D12_TEXTURE_COPY_LOCATION dst{}; dst.pResource = texture; dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        D3D12_TEXTURE_COPY_LOCATION src{}; src.pResource = upload; src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; src.PlacedFootprint = fp;
        g_list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        D3D12_RESOURCE_BARRIER b{}; b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; b.Transition.pResource = texture; b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST; b.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE; g_list->ResourceBarrier(1, &b);
        ok = SUCCEEDED(g_list->Close());
        if (ok) { ID3D12CommandList* lists[] = {g_list}; g_queue->ExecuteCommandLists(1, lists); WaitGpu(); }
    }
    Release(upload);
    D3D12_CPU_DESCRIPTOR_HANDLE cpu{}; D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
    if (ok) ok = g_pool.Allocate(&cpu, &gpu);
    if (!ok) { Release(texture); return false; }
    D3D12_SHADER_RESOURCE_VIEW_DESC sv{}; sv.Format = td.Format; sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D; sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; sv.Texture2D.MipLevels = 1;
    g_device->CreateShaderResourceView(texture, &sv, cpu);
    id = static_cast<ImTextureID>(gpu.ptr);   // kept until exit
    return true;
}
bool ReadPad(DWORD index, cfg::PadState& out) {
    // An empty slot is re-probed every 2 s (probing absent pads is slow).
    static U64 nextProbe[XUSER_MAX_COUNT]{}; static bool connected[XUSER_MAX_COUNT]{};
    out = {};
    if (!g_xinput || index >= XUSER_MAX_COUNT) return false;
    const U64 now = GetTickCount64();
    if (!connected[index] && now < nextProbe[index]) return false;
    XINPUT_STATE st{};
    connected[index] = g_xinput(index, &st) == ERROR_SUCCESS;
    if (!connected[index]) { nextProbe[index] = now + 2000; return false; }
    out.connected = true; out.buttons = cfg::PadBits(st.Gamepad.wButtons, st.Gamepad.bLeftTrigger, st.Gamepad.bRightTrigger);
    out.rx = cfg::Stick(st.Gamepad.sThumbRX); out.ry = cfg::Stick(st.Gamepad.sThumbRY);
    out.lx = cfg::Stick(st.Gamepad.sThumbLX); out.ly = cfg::Stick(st.Gamepad.sThumbLY);
    return true;
}
// ---- Mock scene --------------------------------------------------------------
struct Mock {
    std::vector<ew::ui::WheelPage> pages;
    std::vector<ew::ui::Member> members;
    std::vector<ew::ui::Popup> popups;
    std::map<ew::ui::Hash, U64> fakeTransfer;   // hash -> start time (simulated download)
    std::vector<ew::ui::Hash> fakeFailed;
    ew::ui::HudLayout hud;
    U64 serial = 1;
    bool teammateBOnScreen = false;
};
const char* kNames[] = {T("自己"), T("月下的旅人"), "Ashen_One", T("无名的骑士")};
void UpdateMembers(Mock& m, U64 now, float W, float H, float top) {
    m.members.resize(4);
    const float t = now / 1000.0f;
    auto& self = m.members[0]; self.id = 1; self.local = true; self.name = kNames[0]; self.headVisible = true; self.headX = W * 0.5f; self.headY = H * 0.47f; self.hudSlot = -1;
    auto& a = m.members[1]; a.id = 2; a.name = kNames[1]; a.headVisible = true; a.headX = W * (0.30f + 0.03f * std::sin(t * 0.7f)); a.headY = H * 0.43f; a.hudSlot = 0;
    auto& b = m.members[2]; b.id = 3; b.name = kNames[2]; b.headVisible = m.teammateBOnScreen; b.headX = W * 0.74f; b.headY = H * 0.40f; b.hudSlot = 1;
    auto& c = m.members[3]; c.id = 4; c.name = kNames[3]; c.headVisible = false; c.hudSlot = 2; // always out of view
    (void)top;
}
void Emit(Mock& m, U64 member, int gesture, const ew::ui::Hash* sticker, U64 now, U64 duration = 3000) {
    if (member != 1 && ew::mute::Hides(member, ew::mute::Emote)) return;
    ew::ui::Popup p; p.memberId = member; p.serial = m.serial++; p.gesture = gesture; p.hasSticker = sticker != nullptr; if (sticker) p.sticker = *sticker;
    p.receivedAtMs = now; p.expiresAtMs = now + duration; p.remote = member != 1;
    for (auto& old : m.popups) if (old.memberId == member) old = p;
    if (std::none_of(m.popups.begin(), m.popups.end(), [&](const ew::ui::Popup& x) { return x.memberId == member; })) m.popups.push_back(p);
}
void DrawFigure(ImDrawList* d, ImVec2 head, float s, ImU32 col) {
    d->AddCircleFilled(head, 13 * s, col);
    d->AddRectFilled(ImVec2(head.x - 17 * s, head.y + 16 * s), ImVec2(head.x + 17 * s, head.y + 82 * s), col, 8 * s);
    d->AddRectFilled(ImVec2(head.x - 14 * s, head.y + 80 * s), ImVec2(head.x - 3 * s, head.y + 140 * s), col, 4 * s);
    d->AddRectFilled(ImVec2(head.x + 3 * s, head.y + 80 * s), ImVec2(head.x + 14 * s, head.y + 140 * s), col, 4 * s);
}
void DrawScene(ImDrawList* d, const Mock& m, float W, float H, ImFont* font) {
    d->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(W, H * 0.58f), IM_COL32(52, 62, 84, 255), IM_COL32(64, 70, 88, 255), IM_COL32(120, 104, 92, 255), IM_COL32(104, 96, 90, 255));
    d->AddRectFilledMultiColor(ImVec2(0, H * 0.58f), ImVec2(W, H), IM_COL32(58, 56, 48, 255), IM_COL32(58, 56, 48, 255), IM_COL32(30, 30, 27, 255), IM_COL32(30, 30, 27, 255));
    for (int i = 0; i < 9; ++i) { // distant ruins
        const float x = W * (0.05f + i * 0.115f), h = H * (0.10f + 0.07f * ((i * 37) % 5) / 4.0f);
        d->AddRectFilled(ImVec2(x, H * 0.58f - h), ImVec2(x + W * 0.04f, H * 0.58f), IM_COL32(44, 46, 56, 255));
    }
    const float s = H / 1080.0f;
    for (const auto& member : m.members) if (member.headVisible) DrawFigure(d, ImVec2(member.headX, member.headY + 14 * s), s * (member.local ? 1.25f : 1.0f), member.local ? IM_COL32(26, 26, 30, 255) : IM_COL32(36, 38, 46, 255));
    // Mock HUD: own bars, then teammate rows ending where the native ones do,
    // with the ping text (signal bars + "62ms") right-aligned at that end.
    const float x0 = 0.153f * H;
    d->AddRectFilled(ImVec2(x0, 0.038f * H), ImVec2(x0 + 0.42f * H, 0.048f * H), IM_COL32(150, 30, 30, 230));
    d->AddRectFilled(ImVec2(x0, 0.055f * H), ImVec2(x0 + 0.30f * H, 0.062f * H), IM_COL32(50, 90, 180, 230));
    d->AddCircleFilled(ImVec2(0.08f * H, 0.06f * H), 0.045f * H, IM_COL32(20, 20, 24, 220));
    for (int i = 0; i < 3; ++i) {
        const float y = (m.hud.y + i * m.hud.spacing) * H, rowEnd = 0.335f * H;
        d->AddCircleFilled(ImVec2(0.075f * H, y), 0.018f * H, IM_COL32(20, 20, 24, 220));
        d->AddText(font, 15 * s, ImVec2(0.1f * H, y - 0.022f * H), IM_COL32(230, 226, 214, 255), kNames[i + 1]);
        d->AddRectFilled(ImVec2(0.1f * H, y + 0.002f * H), ImVec2(rowEnd, y + 0.009f * H), IM_COL32(150, 30, 30, 220));
        const char* ping = i == 1 ? "142ms" : "62ms";
        const float pw = font->CalcTextSizeA(13 * s, FLT_MAX, 0, ping).x, px = rowEnd - pw;
        d->AddText(font, 13 * s, ImVec2(px, y - 0.020f * H), IM_COL32(200, 196, 186, 255), ping);
        for (int b = 0; b < 4; ++b) d->AddRectFilled(ImVec2(px - (22 - b * 5) * s, y - 0.008f * H - (3 + b * 2) * s), ImVec2(px - (19 - b * 5) * s, y - 0.008f * H), IM_COL32(120, 200, 120, 230));
    }
}

// ---- Game mock: wheel + the in-game settings panel --------------------------------
const ImU32 kMuted = IM_COL32(168, 160, 146, 255);

const char* kTeammateLines[] = {T("好，马上来"), T("我在左边的据点，这里有个宝箱，快过来一起开，顺便把旁边的精英怪也打了"), T("收到"), T("先别打 Boss，等我把药捡了"), "nice!"};
struct App {
    Mock mock; ew::input::WheelState wheel; ew::ui::Renderer renderer; ImFont* regular = nullptr; ImFont* bold = nullptr;
    ew::settings::Panel panel;
    ew::ui::ChatInput chatInput; std::vector<ew::ui::ChatLine> chatLines; U64 chatSerial = 0, chatCooldownUntil = 0;
    bool pendingEnter = false, wasEnter = false, chatEscHeld = true; std::string composition;
    bool scriptedClick = false; // --shot: a click at io.MousePos this frame (指着屏蔽)
    std::vector<std::string> candidates; int candidateSelected = -1;   // the IME page the game draws in fullscreen
    U64 cooldownUntil = 0, lookupNow = 0;
    std::wstring root; cfg::Settings settings; ew::ui::Layout layout; bool canSave = true, chrome = true;
    std::vector<ew::library::Info> stickers;
    cfg::PadTracker playPad; bool playPadOpened = false, wasPrev = false, wasNext = false;
    // --sortie: the 出击 screenshot and the entry only (the same drawing as the game; the lobby panel is not part of it).
    ImFont* serif = nullptr; ImTextureID sortieBg = 0; float sortieHover = 0; U64 sortieClickAt = 0, sortieLast = 0; bool sortieWasLeft = false;
    const ew::ui::SortieEntryLook* sortieShot = nullptr;
    void SortieFrame(U64 now, ImVec2 display) {
        ImGui::GetBackgroundDrawList()->AddImage(ImTextureRef(sortieBg), ImVec2(0, 0), display);
        ew::ui::SortieEntryLook look;
        const std::string key = cfg::KeyName(settings.lobbyKey ? settings.lobbyKey : VK_F3);
        look.label = T("联机大厅"); look.key = key.c_str();
        if (sortieShot) { look.appear = sortieShot->appear; look.hover = sortieShot->hover; }
        else {
            POINT p{}; const bool focused = GetForegroundWindow() == g_window;
            const bool hot = focused && GetCursorPos(&p) && ScreenToClient(g_window, &p) && ew::ui::SortieEntryHit(display, ImVec2(static_cast<float>(p.x), static_cast<float>(p.y)));
            const float dt = sortieLast ? std::min(0.1f, (now - sortieLast) / 1000.0f) : 0; sortieLast = now;
            sortieHover = std::clamp(sortieHover + (hot ? dt : -dt) / 0.12f, 0.0f, 1.0f);
            const bool left = focused && (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
            if (hot && left && !sortieWasLeft) sortieClickAt = now;
            sortieWasLeft = left;
            look.hover = sortieHover;
        }
        ew::ui::DrawSortieEntry(ImGui::GetForegroundDrawList(), display, ew::ui::Fonts{regular, bold, serif}, look);
        if (sortieClickAt && now < sortieClickAt + 1600) {
            // Stand-in for the F3 panel, which needs the launcher.
            const float a = std::clamp(std::min((now - sortieClickAt) / 150.0f, (sortieClickAt + 1600 - now) / 300.0f), 0.0f, 1.0f);
            ImDrawList* d = ImGui::GetForegroundDrawList();
            d->AddRectFilled(ImVec2(0, 0), display, IM_COL32(0, 0, 0, static_cast<int>(120 * a)));
            const char* text = T("（这里会打开联机大厅，和按 F3 一样）");
            const float fs = 24 * display.y / 1080.0f; const ImVec2 size = regular->CalcTextSizeA(fs, FLT_MAX, 0, text);
            d->AddText(regular, fs, ImVec2((display.x - size.x) * 0.5f, (display.y - size.y) * 0.5f), IM_COL32(236, 220, 186, static_cast<int>(255 * a)), text);
        }
    }

    void Load() {
        settings = cfg::Load(root + L"\\EmoteWheel.ini");
        std::vector<ew::mute::Entry> mutes; (void)ew::mute::Load(root + L"\\" + ew::mute::FileName, mutes); ew::mute::Replace(std::move(mutes));
        stickers = ew::library::Wheel();
        LoadLayoutFile();
    }
    void LoadLayoutFile() {
        if (!ew::ui::LoadLayout(root + L"\\" + ew::ui::LayoutFileName, layout)) layout = {};
        RebuildPages();
    }
    void RebuildPages() {
        // Same pages as the game: layout file (or default) plus the settings tab.
        mock.pages = ew::ui::BuildPages(stickers, layout);
        ew::ui::AppendSettingsPage(mock.pages);
        playPad.Configure(settings.padWheel, settings.gamepad);
    }
    ew::ui::StickerRef Lookup(const ew::ui::Hash& h, U64 now) {
        for (const auto& f : mock.fakeFailed) if (f == h) { ew::ui::StickerRef r; r.state = ew::ui::StickerState::Failed; return r; }
        auto it = mock.fakeTransfer.find(h);
        if (it != mock.fakeTransfer.end() && now < it->second + 2600) {
            ew::ui::StickerRef r; r.state = ew::ui::StickerState::Loading; r.progress = std::clamp((now - it->second) / 2600.0f, 0.0f, 0.99f); return r;
        }
        return g_cache.Get(h, now);
    }
    ew::settings::Host Host() {
        ew::settings::Host host;
        host.root = root; host.canSave = canSave; host.modEmotes = true;
        host.lookup = [this](const ew::ui::Hash& h) { return Lookup(h, lookupNow); };
        host.keyDown = [](int vk) { return (vk == VK_ESCAPE && g_escDown) || (GetForegroundWindow() == g_window && (GetAsyncKeyState(vk) & 0x8000) != 0); };
        host.openCustomFolder = [] { ShellExecuteW(nullptr, L"open", ew::library::CustomDirectory().c_str(), nullptr, nullptr, SW_SHOWNORMAL); };
        host.pickImages = [] { ew::picker::Open(g_window); };
        host.takeNotice = [](std::string& text) { return ew::picker::TakeNotice(text); };
        host.recycleCustom = [](const std::wstring& file) { ew::picker::Recycle(file); };
        for (const auto& m : mock.members) if (!m.local) host.party.push_back({m.id, m.name});
        return host;
    }
    // A new mute takes that teammate's lines and bubbles off the screen (as in game).
    void PurgeMuted() {
        chatLines.erase(std::remove_if(chatLines.begin(), chatLines.end(), [](const ew::ui::ChatLine& l) { return !l.local && ew::mute::Hides(l.memberId, ew::mute::Chat); }), chatLines.end());
        mock.popups.erase(std::remove_if(mock.popups.begin(), mock.popups.end(), [](const ew::ui::Popup& p) {
            return p.remote && ew::mute::Hides(p.memberId, p.text.empty() ? ew::mute::Emote : ew::mute::Chat); }), mock.popups.end());
    }
    // 指着屏蔽: as in game (the simulated teammates 2-4 are kept in memory only, like the 屏蔽队友 page does).
    void ApplyPointMute(const ew::ui::MuteChange& change) {
        auto list = ew::mute::With(ew::mute::Snapshot(), change.memberId, change.flags, change.name);
        ew::mute::Replace(list);
        if (canSave && ew::mute::SteamPerson(change.memberId)) (void)ew::mute::Save(root + L"\\" + ew::mute::FileName, list);
        PurgeMuted();
    }
    ew::settings::PadInput Pads() const {
        ew::settings::PadInput out; cfg::PadState s;
        for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) if (ReadPad(i, s)) {
            ++out.connected; out.buttons |= s.buttons;
            if (std::fabs(s.rx) + std::fabs(s.ry) > std::fabs(out.rx) + std::fabs(out.ry)) { out.rx = s.rx; out.ry = s.ry; }
            if (std::fabs(s.lx) + std::fabs(s.ly) > std::fabs(out.lx) + std::fabs(out.ly)) { out.lx = s.lx; out.ly = s.ly; }
        }
        return out;
    }
    void OpenPanel(U64 now) { panel.Open(Host(), now); }
    // A chat line: into the log and as a bubble over the speaker (as in game).
    void AddLine(U64 member, const std::string& text, U64 now) {
        if (member != 1 && ew::mute::Hides(member, ew::mute::Chat)) return;
        ew::ui::ChatLine line; line.serial = ++chatSerial; line.atMs = now; line.memberId = member; line.local = member == 1;
        line.name = member == 1 ? T("褪色者") : kNames[std::min<U64>(member - 1, 3)]; line.text = ew::ui::ShowPhrase(text);
        chatLines.push_back(line);
        if (chatLines.size() > ew::chat::LineCount) chatLines.erase(chatLines.begin());
        ew::ui::Popup p; p.memberId = member; p.serial = mock.serial++; p.text = text; p.receivedAtMs = now;
        p.expiresAtMs = now + ew::ui::ChatBubbleMs(ew::chat::Codepoints(text.data(), text.size()), 3000); p.remote = member != 1;
        for (auto& old : mock.popups) if (old.memberId == member) old = p;
        if (std::none_of(mock.popups.begin(), mock.popups.end(), [&](const ew::ui::Popup& x) { return x.memberId == member; })) mock.popups.push_back(p);
    }
    void SendChat(const std::string& raw, U64 now) {
        const std::string text = ew::chat::Clean(raw.data(), raw.size());
        if (text.empty()) return;
        if (now < chatCooldownUntil) { renderer.Toast(T("发送太快了，请稍后再试"), now, true); return; }
        chatCooldownUntil = now + ew::protocol::ChatIntervalMs;
        AddLine(1, text, now);
    }
    void Send(int pageIndex, int slot, U64 now) {
        if (pageIndex < 0 || pageIndex >= static_cast<int>(mock.pages.size())) return;
        const auto& item = mock.pages[static_cast<std::size_t>(pageIndex)].items[static_cast<std::size_t>(slot)];
        if (!item.used) return;
        if (!item.phrase.empty()) { renderer.NotifySent(pageIndex, slot, now); SendChat(item.phrase, now); return; }
        if (now < cooldownUntil) { renderer.Toast(T("发送冷却中，请稍后再试"), now, true); return; }
        cooldownUntil = now + 1500;
        renderer.NotifySent(pageIndex, slot, now);
        Emit(mock, 1, item.sticker ? -1 : item.gesture, item.sticker ? &item.hash : nullptr, now);
    }

    void Frame(U64 now, const ew::input::WheelInputs* scripted, bool markers, const ew::settings::PadInput* scriptedPad = nullptr) {
        lookupNow = now;
        const ImVec2 display(static_cast<float>(g_width), static_cast<float>(g_height));
        if (sortieBg) { SortieFrame(now, display); return; }
        ew::input::WheelInputs in;
        bool chatKey = false;
        if (panel.IsOpen() || chatInput.IsOpen()) in.focused = true; // the panel or the chat box owns input; the wheel stays closed
        else if (scripted) { in = *scripted; chatKey = pendingEnter && wheel.open; }
        else {
            const bool focused = GetForegroundWindow() == g_window;
            auto key = [&](int vk) { return focused && vk && (GetAsyncKeyState(vk) & 0x8000) != 0; };
            const bool keyHeld = key(settings.wheel.key) && (!settings.wheel.modifier || key(settings.wheel.modifier));
            cfg::PadState ps; for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) if (ReadPad(i, ps)) break;
            const cfg::PadOutput po = playPad.Update(focused ? ps : cfg::PadState{}, now, wheel.open);
            if (!wheel.open) playPadOpened = po.held && !keyHeld;
            in.focused = focused; in.held = keyHeld || po.held;
            in.escape = key(VK_ESCAPE) || po.cancel; in.leftClick = g_leftClick || po.send; in.rightClick = g_rightClick;
            in.dx = g_mouseDx * settings.sensitivity; in.dy = g_mouseDy * settings.sensitivity; in.scroll = g_scroll;
            const bool p = key(settings.prevPageKey), n = key(settings.nextPageKey);
            if (p && !wasPrev) in.scroll = -1;
            if (n && !wasNext) in.scroll = 1;
            wasPrev = p; wasNext = n;
            if (po.page) in.scroll = po.page;
            if (po.aim) { in.dx = po.ax * ew::input::PointerRadius - wheel.px; in.dy = po.ay * ew::input::PointerRadius - wheel.py; }
            if (!wheel.open && !in.held) { in.leftClick = false; in.rightClick = false; in.scroll = 0; }
            const bool enter = key(VK_RETURN);
            chatKey = enter && !wasEnter; wasEnter = enter;
        }
        pendingEnter = false;
        if (chatKey) in.escape = true; // Enter on the open wheel: close it and type
        const bool clicked = scripted ? scriptedClick : (g_leftClick || g_rightClick);
        scriptedClick = false;
        g_mouseDx = g_mouseDy = 0; g_scroll = 0; g_leftClick = g_rightClick = false;
        in.pageCount = static_cast<int>(mock.pages.size());
        if (!scripted) in.validMask = mock.pages.empty() ? 0 : mock.pages[static_cast<std::size_t>(std::clamp(wheel.page, 0, in.pageCount - 1))].Mask();
        UpdateMembers(mock, now, display.x, display.y, 0);
        // As in game: a click on the wheel's last tab opens the settings panel.
        const bool settingsClick = wheel.open && in.leftClick && !mock.pages.empty() &&
            mock.pages[static_cast<std::size_t>(std::clamp(wheel.page, 0, in.pageCount - 1))].settings;
        const auto step = wheel.Update(in);
        if (step.sendSlot >= 0) Send(step.sendPage, step.sendSlot, now);
        if (settingsClick && step.closed) OpenPanel(now);
        if (chatKey && (step.closed || !wheel.open)) { chatInput.Open(now); chatEscHeld = true; }
        mock.popups.erase(std::remove_if(mock.popups.begin(), mock.popups.end(), [&](const ew::ui::Popup& p) { return now > p.expiresAtMs + 1000; }), mock.popups.end());
        ImDrawList* bg = ImGui::GetBackgroundDrawList();
        DrawScene(bg, mock, display.x, display.y, regular);
        ew::ui::Frame f; f.nowMs = now; f.display = display; f.scale = std::clamp(display.y / 1080.0f, 0.7f, 1.6f);
        f.wheel = &wheel; f.pages = &mock.pages; f.members = &mock.members; f.popups = &mock.popups; f.hud = mock.hud; f.showHudMarkers = markers;
        f.cooldown = now < cooldownUntil ? (cooldownUntil - now) / 1500.0f : 0.0f;
        f.lookup = [this, now](const ew::ui::Hash& h) { return Lookup(h, now); };
        f.chat = &chatLines; f.chatExpanded = wheel.open || chatInput.IsOpen();
        if (chatInput.IsOpen()) {
            const ImVec2 at = ImGui::GetIO().MousePos;
            f.pointing = ImGui::IsMousePosValid(&at); f.pointer = at; f.click = f.pointing && clicked; f.muted = &ew::mute::Flags;
        }
        f.actionHint = T("松开发送 · 左键立即发送 · 右键/Esc 取消 · 回车 打字");
        static std::string pageHint;
        if (playPadOpened) { f.selectHint = T("右摇杆选择"); f.pageHint = T("LB / RB 翻页"); f.actionHint = T("松开发送 · A 立即发送 · B 取消"); f.settingsHint = T("A 打开表情轮盘设置 · 松开关闭"); }
        else { pageHint = cfg::KeyName(settings.prevPageKey) + " / " + cfg::KeyName(settings.nextPageKey) + T(" 或滚轮 翻页"); f.pageHint = pageHint.c_str(); }
        renderer.Draw(panel.Visible(now) ? bg : ImGui::GetForegroundDrawList(), f); // under the panel backdrop
        for (ew::ui::MuteChange change; renderer.TakeMuteChange(change);) ApplyPointMute(change);
        if (panel.Visible(now)) {
            const ew::settings::Result r = panel.Draw(Host(), now, display, scriptedPad ? *scriptedPad : (scripted ? ew::settings::PadInput{} : Pads()));
            if (r.settingsSaved) { settings = cfg::Load(root + L"\\EmoteWheel.ini"); playPad.Configure(settings.padWheel, settings.gamepad); }
            if (r.layoutSaved) LoadLayoutFile();
            if (r.mutesChanged) PurgeMuted();
        }
        if (chatInput.Visible(now)) {
            const bool escDown = !scripted && GetForegroundWindow() == g_window && (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
            bool escape = escDown && !chatEscHeld; chatEscHeld = escDown;
            if (escape && renderer.MenuOpen()) { renderer.CloseMenu(); escape = false; } // the pointer menu first
            const auto r = chatInput.Draw(display, f.scale, now, escape, composition.c_str(), T("输入要发给队友的话，回车发送，Esc 取消"));
            if (r.submitted) { SendChat(r.text, now); chatInput.Close(now); }
            else if (r.cancelled) chatInput.Close(now);
        }
        g_typing = chatInput.IsOpen();
        if (chatInput.IsOpen() && !candidates.empty())
            ew::ui::DrawImeCandidates(ImGui::GetForegroundDrawList(), display, f.scale, ew::ui::Fonts{regular, bold, serif}, chatInput.caret, 44 * f.scale, candidates, candidateSelected);
        if (chrome && !panel.IsOpen() && !chatInput.IsOpen()) {
            const float ui = std::clamp(g_height / 900.0f, 0.8f, 1.6f);
            const std::string help = T("预览（和游戏里一样）：按住 ") + cfg::ComboName(settings.wheel) + T(" 打开轮盘，最后一页「设置」点左键打开设置，回车打字   ·   1 / 2 / 3 模拟队友表情   ·   4 队友说话   ·   B 队友进出视野   ·   H 队友栏锚点");
            bg->AddText(regular, 16 * ui, ImVec2(20 * ui, display.y - 34 * ui), kMuted, help.c_str());
        }
    }
};

bool RenderFrame(App& app, U64 now, const ew::input::WheelInputs* scripted, bool markers, const std::wstring* capture, const ew::settings::PadInput* scriptedPad = nullptr) {
    const UINT index = g_swap->GetCurrentBackBufferIndex();
    FrameContext& fc = g_frames[index];
    if (g_fence->GetCompletedValue() < fc.fence) { g_fence->SetEventOnCompletion(fc.fence, g_fenceEvent); WaitForSingleObject(g_fenceEvent, INFINITE); }
    g_cache.Retire(g_fence->GetCompletedValue());
    fc.allocator->Reset(); g_list->Reset(fc.allocator, nullptr);
    ImGui_ImplDX12_NewFrame(); ImGui_ImplWin32_NewFrame();
    ImGui::GetIO().DisplaySize = ImVec2(static_cast<float>(g_width), static_cast<float>(g_height));
    ImGui::NewFrame();
    ImGui::PushFont(app.regular, 17.0f);
    app.Frame(now, scripted, markers, scriptedPad);
    ImGui::PopFont();
    ImGui::Render();
    const U64 signal = g_fenceValue + 1;
    g_cache.Record(g_list, signal);
    D3D12_RESOURCE_BARRIER b{}; b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; b.Transition.pResource = fc.target; b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT; b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET; g_list->ResourceBarrier(1, &b);
    const float clear[4] = {0, 0, 0, 1};
    g_list->ClearRenderTargetView(fc.rtv, clear, 0, nullptr);
    g_list->OMSetRenderTargets(1, &fc.rtv, FALSE, nullptr);
    ID3D12DescriptorHeap* heaps[] = {g_pool.Heap()}; g_list->SetDescriptorHeaps(1, heaps);
    ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), g_list);
    ID3D12Resource* readback = nullptr; D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
    if (capture) {
        const auto desc = fc.target->GetDesc(); U64 total = 0;
        g_device->GetCopyableFootprints(&desc, 0, 1, 0, &fp, nullptr, nullptr, &total);
        D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC bd{}; bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = total; bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1; bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        g_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readback));
        b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET; b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE; g_list->ResourceBarrier(1, &b);
        D3D12_TEXTURE_COPY_LOCATION src{}; src.pResource = fc.target; src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        D3D12_TEXTURE_COPY_LOCATION dst{}; dst.pResource = readback; dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; dst.PlacedFootprint = fp;
        g_list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
    } else b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT; g_list->ResourceBarrier(1, &b);
    g_list->Close();
    ID3D12CommandList* lists[] = {g_list}; g_queue->ExecuteCommandLists(1, lists);
    g_queue->Signal(g_fence, ++g_fenceValue); fc.fence = g_fenceValue;
    bool saved = true;
    if (capture && readback) {
        WaitGpu();
        void* mapped = nullptr; D3D12_RANGE range{0, static_cast<SIZE_T>(fp.Offset + static_cast<U64>(fp.Footprint.RowPitch) * (g_height - 1) + static_cast<U64>(g_width) * 4)};   // the last row is not padded to RowPitch (1440 wide: 5760 -> 5888)
        std::vector<std::uint8_t> bgra(static_cast<std::size_t>(g_width) * g_height * 4);
        if (SUCCEEDED(readback->Map(0, &range, &mapped))) {
            for (UINT y = 0; y < g_height; ++y) {
                const auto* row = static_cast<const std::uint8_t*>(mapped) + fp.Offset + static_cast<std::size_t>(y) * fp.Footprint.RowPitch;
                auto* out = bgra.data() + static_cast<std::size_t>(y) * g_width * 4;
                for (UINT x = 0; x < g_width; ++x) { out[x * 4] = row[x * 4 + 2]; out[x * 4 + 1] = row[x * 4 + 1]; out[x * 4 + 2] = row[x * 4]; out[x * 4 + 3] = 255; }
            }
            readback->Unmap(0, nullptr);
            saved = SavePng(*capture, bgra, g_width, g_height);
            if (!saved) ew::Trace("SHOT_FAIL", "save_png");
        } else { saved = false; ew::Trace("SHOT_FAIL", "readback_map"); }
        Release(readback);
    }
    if (!capture) g_swap->Present(1, 0);
    return saved;
}

// Scripted timeline for --shot. Each step happens at a virtual time (ms).
struct Shot { U64 at; const wchar_t* name; };
// --sortie --shot: the entry idle, under the pointer, and half faded in with the screen.
int RunSortieShots(App& app, const std::wstring& dir) {
    struct Shot { const wchar_t* name; ew::ui::SortieEntryLook look; };
    Shot shots[3] = {{L"s01-idle.png", {}}, {L"s02-hover.png", {}}, {L"s03-appearing.png", {}}};
    shots[1].look.hover = 1; shots[2].look.appear = 0.5f;
    int failures = 0;
    for (const auto& shot : shots) {
        app.sortieShot = &shot.look;
        const std::wstring path = dir + L"\\" + shot.name;
        if (!RenderFrame(app, 1000, nullptr, false, &path)) { ++failures; ew::Trace("SHOT_FAIL", "sortie frame|device=0x%08lX", static_cast<unsigned long>(g_device->GetDeviceRemovedReason())); }
    }
    // The hit box sits on the icon and nowhere near the native tabs or F2.
    const ImVec2 display(static_cast<float>(g_width), static_cast<float>(g_height));
    const float s = std::min(display.x / 1920.0f, display.y / 1080.0f), ox = (display.x - 1920 * s) * 0.5f, oy = (display.y - 1080 * s) * 0.5f;
    auto hit = [&](float x, float y) { return ew::ui::SortieEntryHit(display, ImVec2(ox + x * s, oy + y * s)); };
    if (!hit(443, 187) || hit(327, 187) || hit(554, 187) || hit(443, 300)) { ++failures; ew::Trace("SHOT_FAIL", "sortie entry hit box"); }
    WaitGpu();
    std::printf("sortie shots=%zu failures=%d\n", std::size(shots), failures);
    return failures ? 1 : 0;
}
int RunShots(App& app, const std::wstring& dir) {
    CreateDirectoryW(dir.c_str(), nullptr);
    app.canSave = false; app.chrome = false;
    const auto& pages = app.mock.pages;
    if (pages.size() < 2) { std::printf("no pages\n"); return 2; }
    // Warm: decode and upload every wheel sticker before the timeline starts.
    U64 warm = 0;
    for (; warm < 60000; warm += 16) {
        bool all = true;
        for (const auto& pg : pages) for (const auto& it : pg.items) if (it.used && it.sticker && g_cache.Get(it.hash, warm).state != ew::ui::StickerState::Ready) all = false;
        ew::input::WheelInputs idle; idle.pageCount = static_cast<int>(pages.size());
        RenderFrame(app, warm, &idle, false, nullptr);
        if (all) break;
        Sleep(5);
    }
    const U64 t0 = warm + 1000;
    const int gesturePage = static_cast<int>(pages.size()) - 2; // the last tab is the settings entry
    const ew::ui::Hash* s1 = nullptr; const ew::ui::Hash* s2 = nullptr; const ew::ui::Hash* s3 = nullptr;
    std::vector<const ew::ui::Hash*> stickers;
    for (const auto& pg : pages) for (const auto& it : pg.items) if (it.used && it.sticker) stickers.push_back(&it.hash);
    if (!stickers.empty()) { s1 = stickers[std::min<std::size_t>(1, stickers.size() - 1)]; s2 = stickers[std::min<std::size_t>(2, stickers.size() - 1)]; s3 = stickers[std::min<std::size_t>(4, stickers.size() - 1)]; }
    ew::ui::Hash fake{}; fake[0] = 0xAB; fake[1] = 0xCD; ew::ui::Hash broken{}; broken[0] = 0xEE;
    const Shot shots[] = {
        {150, L"01-wheel-opening-50ms"}, {500, L"02-wheel-open-idle"}, {1000, L"03-wheel-hover-sticker"},
        {1310, L"04-wheel-page-switch-mid"}, {1700, L"05-wheel-gesture-page-hover"}, {2240, L"06-wheel-closing-sent"},
        {2420, L"07-popup-self-springing"}, {2700, L"08-popups-teammates-pop"}, {3300, L"09-popups-settled"},
        {4300, L"10-popup-receiving"}, {5200, L"11-popup-failed-and-toast"}, {6300, L"12-popups-leaving"}, {7000, L"13-hud-markers"},
    };
    std::size_t next = 0; int failures = 0;
    for (U64 t = 0; t <= 7100; t += 10) {
        const U64 now = t0 + t;
        ew::input::WheelInputs in; in.pageCount = static_cast<int>(pages.size());
        in.held = t >= 100 && t < 2200;
        in.validMask = pages[static_cast<std::size_t>(std::clamp(app.wheel.page, 0, in.pageCount - 1))].Mask();
        if (t >= 600 && t < 800) { in.dx = 1.6f; in.dy = -1.6f; }            // up-right: slot 1
        if (t == 1200) in.scroll = 1;                                          // next page
        if ((t == 1400 || t == 1410 || t == 1420) && app.wheel.page != gesturePage) in.scroll = -1; // wrap back to the gesture page
        if (t >= 1430 && t < 1630) { in.dx = 0.0f; in.dy = 3.2f; }            // swing to the bottom-right slot
        if (t == 2440) { app.mock.teammateBOnScreen = false; }
        if (t == 2500 && s1) Emit(app.mock, 2, -1, s1, now);
        if (t == 2560 && s2) Emit(app.mock, 3, -1, s2, now);
        if (t == 2620) Emit(app.mock, 4, 60, nullptr, now);
        if (t == 3900) { app.mock.fakeTransfer[fake] = now; Emit(app.mock, 2, -1, &fake, now, 4000); }
        if (t == 4900) { app.mock.fakeFailed.push_back(broken); Emit(app.mock, 3, -1, &broken, now); app.renderer.Toast(T("发送冷却中，请稍后再试"), now, true); }
        if (t == 4950 && s3) Emit(app.mock, 1, 70, nullptr, now, 1400);
        const bool markers = t >= 6900;
        app.mock.hud = ew::ui::HudLayout{};
        const std::wstring* capture = nullptr; std::wstring path;
        if (next < std::size(shots) && t >= shots[next].at) { path = dir + L"\\" + shots[next].name + L".png"; capture = &path; ++next; }
        if (!RenderFrame(app, now, &in, markers, capture)) ++failures;
    }
    // The wheel's settings tab, then a click on it opens the in-game panel.
    const U64 t2 = t0 + 7300;
    app.wheel = {}; app.mock.popups.clear();
    U64 t = 0;
    for (; t <= 900; t += 10) {
        ew::input::WheelInputs in; in.pageCount = static_cast<int>(pages.size()); in.held = true;
        in.validMask = pages[static_cast<std::size_t>(std::clamp(app.wheel.page, 0, in.pageCount - 1))].Mask();
        if (t == 300) in.scroll = -1; // page 0 -> last tab
        if (t == 700) in.leftClick = true;
        const bool shot = t == 600;
        std::wstring path = dir + L"\\16-wheel-settings-tab.png";
        if (!RenderFrame(app, t2 + t, &in, false, shot ? &path : nullptr) && shot) ++failures;
        if (shot) { if (!pages[static_cast<std::size_t>(app.wheel.page)].settings) { ++failures; ew::Trace("SHOT_FAIL", "settings tab not shown"); } ++next; }
        if (t == 790) { std::wstring mid = dir + L"\\17-settings-panel-opening.png"; if (!RenderFrame(app, t2 + t + 5, &in, false, &mid)) ++failures; ++next; }
    }
    if (!app.panel.IsOpen()) { ++failures; ew::Trace("SHOT_FAIL", "click on the settings tab did not open the panel"); }
    app.panel.selected = 3;
    const ew::input::WheelInputs released{};
    for (const auto& [tab, name] : {std::pair<ew::settings::Tab, const wchar_t*>{ew::settings::Tab::Layout, L"14-settings-layout"}, {ew::settings::Tab::Bindings, L"15-settings-bindings"}, {ew::settings::Tab::Mutes, L"32-settings-mutes"}}) {
        app.panel.tab = tab;
        // 屏蔽队友 with one teammate fully muted and one earlier mute who is not in this party (memory only).
        if (tab == ew::settings::Tab::Mutes) app.panel.mutes = {{2, ew::mute::Chat | ew::mute::Emote, ""}, {76561198000000042ULL, ew::mute::Emote, "Tarnished_42"}};
        for (U64 k = 0; k <= 600; k += 16) {
            std::wstring path = dir + L"\\" + name + L".png";
            if (!RenderFrame(app, t2 + 1000 + k, &released, false, k + 16 > 600 ? &path : nullptr) && k + 16 > 600) ++failures;
        }
        if (tab == ew::settings::Tab::Mutes) app.panel.mutes.clear();
        ++next;
    }
    {   // twelve pages: the tabs wrap, the name box and the page buttons stay under them
        const ew::ui::Layout kept = app.panel.layout; const int keptPage = app.panel.page; app.panel.tab = ew::settings::Tab::Layout;
        while (app.panel.layout.pages.size() < ew::ui::MaximumPages) { ew::ui::LayoutPage extra = app.panel.layout.pages.front(); extra.title = "表情 " + std::to_string(app.panel.layout.pages.size() + 1); app.panel.layout.pages.push_back(extra); } // i18n-ignore
        app.panel.page = static_cast<int>(ew::ui::MaximumPages) - 1; ew::input::WheelInputs idle; const U64 at = t2 + 1610;
        RenderFrame(app, at, &idle, false, nullptr);
        std::wstring path = dir + L"\\40-settings-12-pages.png"; if (!RenderFrame(app, at + 10, &idle, false, &path)) ++failures; ++next;
        app.panel.layout = kept; app.panel.page = keptPage;
    }
    // Panel self-test: real ImGui mouse events drive the editor inside the panel.
    {
        auto& panel = app.panel;
        panel.tab = ew::settings::Tab::Layout; panel.page = 0; panel.selected = -1;
        ImGuiIO& io = ImGui::GetIO(); U64 now = t2 + 3000; int steps = 0;
        auto frame = [&](ImVec2 pos, bool left, bool right = false) {
            io.AddMousePosEvent(pos.x, pos.y); io.AddMouseButtonEvent(0, left); io.AddMouseButtonEvent(1, right);
            RenderFrame(app, now += 16, &released, false, nullptr); ++steps;
        };
        auto click = [&](ImVec2 p) { frame(p, false); frame(p, true); frame(p, false); };
        auto drag = [&](ImVec2 from, ImVec2 to) {
            frame(from, false); frame(from, true);
            for (int k = 1; k <= 6; ++k) frame(ImVec2(from.x + (to.x - from.x) * k / 6, from.y + (to.y - from.y) * k / 6), true);
            frame(to, false); frame(to, false);
        };
        const ImVec2 away(4, static_cast<float>(g_height) - 4);
        for (int k = 0; k < 4; ++k) frame(away, false);
        using Kind = ew::ui::LayoutSlot::Kind;
        auto slot = [&](int i) -> const ew::ui::LayoutSlot& { return panel.layout.pages[0].slots[static_cast<std::size_t>(i)]; };
        int bad = 0;
        auto expect = [&](bool ok, const char* what) { if (!ok) { ++bad; ew::Trace("PANEL_SELFTEST_FAIL", "%s", what); } };
        expect(panel.probeTile.x > 0 && panel.probeGesture.x > 0, "palette tiles laid out");
        const ImVec2 libraryPoint = panel.probeTile; // inside the library list, for scrolling
        // "+" tile opens the add menu.
        expect(panel.probeAdd.x > 0, "add tile laid out");
        click(panel.probeAdd);
        { std::wstring path = dir + L"\\18-settings-add-menu.png"; if (!RenderFrame(app, now += 16, &released, false, &path)) ++failures; ++next; }
        expect(ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel), "click on + opens the add menu");
        click(away); frame(away, false);
        frame(panel.SlotPoint(5), false, true); frame(panel.SlotPoint(5), false, false);
        expect(slot(5).kind == Kind::Empty, "right click clears a slot");
        drag(panel.probeTile, panel.SlotPoint(5));
        expect(slot(5).kind == Kind::Sticker && !panel.stickers.empty() && slot(5).file == panel.stickers[0].file, "drag sticker from palette onto a slot");
        drag(panel.SlotPoint(5), panel.probeCenter);
        expect(slot(5).kind == Kind::Empty, "drag a slot off the wheel removes it");
        click(panel.SlotPoint(2));
        expect(panel.selected == 2, "click selects a slot");
        click(panel.probeGesture); frame(away, false);
        expect(slot(2).kind == Kind::Gesture && slot(2).gesture == ew::ui::GesturePage[0], "click palette fills the selected slot");
        const ew::ui::LayoutSlot before0 = slot(0);
        drag(panel.SlotPoint(2), panel.SlotPoint(0));
        expect(slot(0).kind == Kind::Gesture && slot(2).kind == before0.kind && slot(2).file == before0.file, "drag between slots swaps");
        expect(panel.layout.present && panel.editPages[0].items[0].used && !panel.editPages[0].items[0].sticker, "wheel pages follow the edited layout");
        // A teammate's sticker (only when the root has received ones): one click keeps and places it.
        if (!panel.received.empty()) {
            const ew::ui::Hash kept = panel.received[0].hash;
            panel.selected = 6;
            // The section sits below the gestures: scroll the library down first.
            const ImVec2 over = panel.probeTile;
            for (int k = 0; k < 6; ++k) { io.AddMouseWheelEvent(0, -3); frame(over, false); }
            { std::wstring path = dir + L"\\19-settings-received-section.png"; if (!RenderFrame(app, now += 16, &released, false, &path)) ++failures; ++next; }
            click(panel.probeReceived); frame(away, false);
            const auto* s = ew::ui::FindSticker(panel.stickers, slot(6).file);
            expect(slot(6).kind == Kind::Sticker && s && s->hash == kept && s->origin == ew::library::Origin::Custom, "click a teammate sticker keeps it and places it");
            std::wstring path = dir + L"\\20-settings-kept-received.png"; if (!RenderFrame(app, now += 16, &released, false, &path)) ++failures; ++next;
        }
        // Hide the first built-in sticker: x on its tile, then confirm.
        {
            for (int k = 0; k < 8; ++k) { io.AddMouseWheelEvent(0, 3); frame(libraryPoint, false); }
            frame(panel.probeTile, false); frame(panel.probeTile, false);
            std::wstring target;
            for (const auto& s : panel.stickers) if (s.origin == ew::library::Origin::Builtin && !ew::ui::Hidden(panel.layout, s)) { target = s.file; break; }
            panel.layout.pages[0].slots[7].kind = Kind::Sticker; panel.layout.pages[0].slots[7].file = target;
            const ImVec2 closeAt = panel.probeTileClose;
            frame(closeAt, false); click(closeAt);
            { std::wstring path = dir + L"\\21-settings-delete-confirm.png"; if (!RenderFrame(app, now += 16, &released, false, &path)) ++failures; ++next; }
            expect(ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel), "x on a tile asks before deleting");
            click(panel.probeDeleteYes); frame(away, false);
            expect(panel.layout.hidden.size() == 1 && panel.layout.hidden[0] == target, "confirm hides the built-in sticker");
            bool still = false;
            for (const auto& pg : panel.layout.pages) for (const auto& s : pg.slots) if (s.kind == Kind::Sticker && s.file == target) still = true;
            expect(!still, "hidden sticker is cleared from the wheel");
            expect(!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel), "question closes after confirm");
        }
        // Quick phrases: the 快捷语 page, a list phrase into a slot, then a phrase of one's own.
        {
            int phrasePage = -1;
            for (std::size_t i = 0; i < panel.layout.pages.size(); ++i) if (panel.layout.pages[i].title == ew::ui::PhrasePageTitle) phrasePage = static_cast<int>(i);
            expect(phrasePage >= 0, "layout has the quick-phrase page");
            if (phrasePage >= 0) {
                panel.page = phrasePage; panel.selected = 5;
                auto phraseSlot = [&](int i) -> const ew::ui::LayoutSlot& { return panel.layout.pages[static_cast<std::size_t>(phrasePage)].slots[static_cast<std::size_t>(i)]; };
                for (int k = 0; k < 24; ++k) { io.AddMouseWheelEvent(0, -3); frame(libraryPoint, false); }
                frame(away, false); frame(away, false);
                expect(panel.probePhrase.x > 0 && panel.probePhrase.y < static_cast<float>(g_height), "phrase tiles laid out");
                click(panel.probePhrase); frame(away, false);
                expect(phraseSlot(5).kind == Kind::Phrase && phraseSlot(5).phrase == ew::ui::PhraseList[8], "click a phrase fills the selected slot");
                { std::wstring path = dir + L"\\28-settings-phrases.png"; if (!RenderFrame(app, now += 16, &released, false, &path)) ++failures; ++next; }
                panel.selected = 6;
                click(panel.probePhraseAdd);
                expect(ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel), "自己写 opens the phrase box"); // i18n-ignore: scripted test input
                frame(away, false);
                io.AddInputCharactersUTF8("去右边集合"); // i18n-ignore: scripted test input
                frame(away, false); frame(away, false);
                { std::wstring path = dir + L"\\29-settings-own-phrase.png"; if (!RenderFrame(app, now += 16, &released, false, &path)) ++failures; ++next; }
                io.AddKeyEvent(ImGuiKey_Enter, true); frame(away, false);
                io.AddKeyEvent(ImGuiKey_Enter, false); frame(away, false);
                expect(phraseSlot(6).kind == Kind::Phrase && phraseSlot(6).phrase == "去右边集合", "own phrase goes into the selected slot"); // i18n-ignore: scripted test input
                expect(!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel), "phrase box closes after placing");
                auto own = [&](const char* text) { return std::find(panel.layout.phrases.begin(), panel.layout.phrases.end(), text) != panel.layout.phrases.end(); };
                expect(own("去右边集合"), "own phrase joins the phrase list"); // i18n-ignore: scripted test input
                // Double click on that slot, rewrite it in the box above the wheel.
                click(panel.SlotPoint(6)); click(panel.SlotPoint(6)); frame(away, false); frame(away, false);
                expect(panel.selected == 6 && ImGui::GetIO().WantTextInput, "double click on a phrase slot opens its words");
                io.AddKeyEvent(ImGuiMod_Ctrl, true); io.AddKeyEvent(ImGuiKey_A, true); frame(away, false);
                io.AddKeyEvent(ImGuiKey_A, false); io.AddKeyEvent(ImGuiMod_Ctrl, false); frame(away, false);
                io.AddInputCharactersUTF8("去左边集合"); frame(away, false); frame(away, false); // i18n-ignore: scripted test input
                { std::wstring path = dir + L"\\30-settings-edit-phrase.png"; if (!RenderFrame(app, now += 16, &released, false, &path)) ++failures; ++next; }
                expect(phraseSlot(6).phrase == "去左边集合" && own("去左边集合") && !own("去右边集合"), "editing a slot rewrites it and its list entry"); // i18n-ignore: scripted test input
                io.AddKeyEvent(ImGuiKey_Enter, true); frame(away, false);
                io.AddKeyEvent(ImGuiKey_Enter, false); frame(away, false);
                expect(panel.IsOpen() && !ImGui::GetIO().WantTextInput && panel.selected == 6, "Enter ends the edit");
                // An empty slot: click the box, type, Enter.
                frame(panel.SlotPoint(7), false, true); frame(panel.SlotPoint(7), false, false);
                panel.selected = -1; frame(away, false);
                click(panel.probeSlotPhrase);
                io.AddInputCharactersUTF8("我去拉怪"); frame(away, false); // i18n-ignore: scripted test input
                io.AddKeyEvent(ImGuiKey_Enter, true); frame(away, false);
                io.AddKeyEvent(ImGuiKey_Enter, false); frame(away, false);
                expect(phraseSlot(7).kind == Kind::Phrase && phraseSlot(7).phrase == "我去拉怪" && own("我去拉怪"), "the box writes into the empty slot"); // i18n-ignore: scripted test input
                // Esc in the box leaves the box, not the panel.
                click(panel.probeSlotPhrase);
                io.AddKeyEvent(ImGuiKey_Escape, true); g_escDown = true; frame(away, false);
                io.AddKeyEvent(ImGuiKey_Escape, false); g_escDown = false; frame(away, false);
                expect(panel.IsOpen(), "Esc in the phrase box keeps the panel open");
                // x on the first own phrase: asks, then clears it everywhere.
                frame(away, false); frame(away, false);
                expect(panel.probeOwnPhrase.x > 0 && panel.probeOwnPhrase.y < static_cast<float>(g_height), "own phrase tiles laid out");
                const ImVec2 ownClose = panel.probeOwnPhraseClose;
                frame(ownClose, false); click(ownClose);
                { std::wstring path = dir + L"\\31-settings-delete-phrase.png"; if (!RenderFrame(app, now += 16, &released, false, &path)) ++failures; ++next; }
                expect(ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel), "x on an own phrase asks first");
                click(panel.probeDeleteYes); frame(away, false);
                expect(!own("去左边集合") && phraseSlot(6).kind == Kind::Empty && own("我去拉怪"), "deleting an own phrase clears it from the list and the wheel"); // i18n-ignore: scripted test input
                for (int k = 0; k < 24; ++k) { io.AddMouseWheelEvent(0, 3); frame(libraryPoint, false); }
                panel.page = 0; panel.selected = -1; frame(away, false);
            }
        }
        // Gamepad: right stick picks a slot, X clears it, RT switches tab.
        ew::settings::PadInput pad; pad.connected = 1;
        for (int k = 0; k < 2; ++k) RenderFrame(app, now += 16, &released, false, nullptr, &pad);
        pad.rx = 0; pad.ry = -1; RenderFrame(app, now += 16, &released, false, nullptr, &pad);
        expect(panel.selected == 4, "right stick down selects the bottom slot");
        pad.rx = pad.ry = 0; pad.buttons = cfg::pad::X; RenderFrame(app, now += 16, &released, false, nullptr, &pad);
        expect(slot(4).kind == Kind::Empty, "X clears the selected slot");
        pad.buttons = cfg::pad::RT; RenderFrame(app, now += 16, &released, false, nullptr, &pad);
        expect(panel.tab == ew::settings::Tab::Bindings, "RT switches to the bindings tab");
        pad.buttons = 0; RenderFrame(app, now += 16, &released, false, nullptr, &pad);
        pad.buttons = cfg::pad::RT; RenderFrame(app, now += 16, &released, false, nullptr, &pad);
        expect(panel.tab == ew::settings::Tab::Mutes, "RT again switches to the mute tab");
        pad.buttons = cfg::pad::LT; RenderFrame(app, now += 16, &released, false, nullptr, &pad);
        expect(panel.tab == ew::settings::Tab::Bindings, "LT steps back to the bindings tab");
        pad.buttons = 0; RenderFrame(app, now += 16, &released, false, nullptr, &pad);
        // Mouse: the 屏蔽队友 tab, then the first teammate's two switches (simulated teammate 2).
        panel.tab = ew::settings::Tab::Layout; frame(away, false);
        click(panel.probeTabMutes);
        expect(panel.tab == ew::settings::Tab::Mutes, "header tab switches to the mute tab");
        frame(away, false);
        {
            app.chatLines.clear(); app.mock.popups.clear();
            click(panel.probeMuteChat); frame(away, false);
            expect(ew::mute::Flags(2) == ew::mute::Chat, "the chat switch mutes the first teammate's lines");
            app.AddLine(2, "muted line", now); // i18n-ignore: scripted test input
            expect(app.chatLines.empty(), "a muted teammate's line is not shown");
            app.AddLine(3, "other line", now); // i18n-ignore: scripted test input
            expect(app.chatLines.size() == 1, "another teammate's line still shows");
            click(panel.probeMuteEmote); frame(away, false);
            expect(ew::mute::Flags(2) == (ew::mute::Chat | ew::mute::Emote), "the emote switch mutes the first teammate's emotes");
            app.mock.popups.clear();
            Emit(app.mock, 2, 60, nullptr, now);
            expect(app.mock.popups.empty(), "a muted teammate's gesture bubble is not shown");
            click(panel.probeMuteChat); frame(away, false); click(panel.probeMuteEmote); frame(away, false);
            expect(ew::mute::Flags(2) == 0, "switching both off unmutes the teammate");
        }
        // Mouse: the header tab and the close button.
        panel.tab = ew::settings::Tab::Layout; frame(away, false);
        click(panel.probeTabBindings);
        expect(panel.tab == ew::settings::Tab::Bindings, "header tab switches to bindings");
        click(panel.probeClose); frame(away, false);
        expect(!panel.IsOpen(), "close button closes the panel");
        ew::Trace("PANEL_SELFTEST", "steps=%d|failures=%d", steps, bad);
        if (bad) ++failures;
    }
    // Party chat: the quick-phrase page, bubbles, the typing box (with IME text), the log.
    {
        int phrasePage = -1;
        for (std::size_t i = 0; i < pages.size(); ++i) if (pages[i].title == ew::ui::PageTitle(ew::ui::PhrasePageTitle)) phrasePage = static_cast<int>(i);
        if (phrasePage < 0) { ++failures; ew::Trace("SHOT_FAIL", "no quick-phrase page"); phrasePage = 0; }
        app.wheel = {}; app.mock.popups.clear(); app.chatLines.clear(); app.mock.teammateBOnScreen = false;
        ImGuiIO& io = ImGui::GetIO();
        const U64 t3 = t2 + 30000;
        const Shot chatShots[] = {{700, L"22-wheel-phrase-page"}, {1800, L"23-chat-bubbles-and-log"}, {2500, L"24-chat-typing"},
                                  {2700, L"25-chat-typing-ime"}, {3400, L"26-chat-sent"}, {900 + ew::ui::ChatLineMs - 500, L"27-chat-log-fading"}};
        std::size_t shot = 0; bool sentPhrase = false, sentTyped = false;
        for (U64 ct = 0; ct <= 900 + ew::ui::ChatLineMs; ct += 10) {
            const U64 now = t3 + ct;
            ew::input::WheelInputs in; in.pageCount = static_cast<int>(pages.size());
            in.held = (ct >= 100 && ct < 900) || (ct >= 2000 && ct < 2150);
            in.validMask = pages[static_cast<std::size_t>(std::clamp(app.wheel.page, 0, in.pageCount - 1))].Mask();
            if (ct >= 200 && ct < 420 && ct % 20 == 0 && app.wheel.open && app.wheel.page != phrasePage) in.scroll = 1; // page forward to 快捷语
            if (ct >= 450 && ct < 650) { in.dx = 1.6f; in.dy = -1.6f; }   // up-right: 这边有好东西
            if (ct == 1000) app.AddLine(2, kTeammateLines[0], now);          // teammate on screen
            if (ct == 1100) app.AddLine(4, kTeammateLines[1], now);          // teammate out of view: party list card
            if (ct == 2100) app.pendingEnter = true;                          // Enter on the open wheel
            if (ct == 2300) io.AddInputCharactersUTF8("等我一下，马上到"); // typed into the real text field i18n-ignore
            if (ct == 2600) { app.composition = "zhun'bei"; app.candidates = {"准备", "准", "尊", "谆", "肫"}; app.candidateSelected = 0; } // i18n-ignore: scripted IME page
            if (ct == 2800) { app.composition.clear(); app.candidates.clear(); }
            if (ct == 2900) io.AddKeyEvent(ImGuiKey_Enter, true);
            if (ct == 2920) io.AddKeyEvent(ImGuiKey_Enter, false);
            const std::wstring* capture = nullptr; std::wstring path;
            if (shot < std::size(chatShots) && ct >= chatShots[shot].at) { path = dir + L"\\" + chatShots[shot].name + L".png"; capture = &path; ++shot; ++next; }
            if (!RenderFrame(app, now, &in, false, capture) && capture) ++failures;
            if (ct == 950) sentPhrase = !app.chatLines.empty() && app.chatLines.back().local && app.chatLines.back().text == ew::ui::ShowPhrase(ew::ui::PhrasePage[1]);
            if (ct == 2400 && !app.chatInput.IsOpen()) { ++failures; ew::Trace("SHOT_FAIL", "Enter on the open wheel did not open the chat box"); }
            if (ct == 3000) sentTyped = !app.chatLines.empty() && app.chatLines.back().text == "等我一下，马上到" && !app.chatInput.IsOpen(); // i18n-ignore: scripted test input
        }
        if (!sentPhrase) { ++failures; ew::Trace("SHOT_FAIL", "phrase slot did not send"); }
        if (!sentTyped) { ++failures; ew::Trace("SHOT_FAIL", "Enter in the chat box did not send"); }
        ew::Trace("CHAT_SELFTEST", "phrase=%u|typed=%u|lines=%zu", sentPhrase ? 1U : 0U, sentTyped ? 1U : 0U, app.chatLines.size());
    }
    // 指着屏蔽: with the box open, point at a teammate's line, open his menu,
    // mute his lines, then point at his sticker bubble and mute his emotes; a click elsewhere closes the menu.
    {
        app.wheel = {}; app.mock.popups.clear(); app.chatLines.clear(); app.mock.teammateBOnScreen = true;
        ew::mute::Replace({});
        ImGuiIO& io = ImGui::GetIO();
        io.MouseDrawCursor = true;
        const U64 t4 = t2 + 60000;
        const float W = static_cast<float>(g_width), H = static_cast<float>(g_height);
        ImVec2 pointer(W * 0.55f, H * 0.62f);
        const Shot pointShots[] = {{700, L"33-point-hover-line"}, {900, L"34-point-menu"}, {1250, L"35-point-muted-line"}, {1450, L"36-point-hover-bubble"}};
        std::size_t shot = 0; bool lineMuted = false, emoteMuted = false, closed = false, aimed = true;
        for (U64 ct = 0; ct <= 1900; ct += 10) {
            const U64 now = t4 + ct;
            ew::input::WheelInputs in; in.pageCount = static_cast<int>(pages.size());
            in.validMask = pages[static_cast<std::size_t>(std::clamp(app.wheel.page, 0, in.pageCount - 1))].Mask();
            if (ct == 0) app.AddLine(2, kTeammateLines[2], now);
            if (ct == 100) app.AddLine(3, kTeammateLines[3], now);
            if (ct == 200) app.AddLine(4, kTeammateLines[4], now);
            if (ct == 300 && s2) Emit(app.mock, 3, -1, s2, now, 4000);
            if (ct == 500) { app.chatInput.Open(now); app.chatEscHeld = true; }
            ImVec2 at;
            if (ct == 600) { if (app.renderer.HitCenter(3, false, at)) pointer = at; else aimed = false; }          // his line in the log
            if (ct == 750) app.scriptedClick = true;                                                              // opens his menu
            if (ct == 950) { if (app.renderer.MenuRowCenter(0, at)) pointer = at; else aimed = false; }           // 屏蔽发言
            if (ct == 1050) app.scriptedClick = true;
            if (ct == 1300) { if (app.renderer.HitCenter(3, true, at)) pointer = at; else aimed = false; }       // his sticker over his head
            if (ct == 1500) app.scriptedClick = true;                                                             // his menu again
            if (ct == 1600) { if (app.renderer.MenuRowCenter(1, at)) pointer = at; else aimed = false; }          // 屏蔽表情
            if (ct == 1650) app.scriptedClick = true;
            if (ct == 1750) pointer = ImVec2(W * 0.5f, H * 0.18f);
            if (ct == 1800) app.scriptedClick = true;                                                             // nothing there: closes
            io.AddMousePosEvent(pointer.x, pointer.y);
            const std::wstring* capture = nullptr; std::wstring path;
            if (shot < std::size(pointShots) && ct >= pointShots[shot].at) { path = dir + L"\\" + pointShots[shot].name + L".png"; capture = &path; ++shot; ++next; }
            if (!RenderFrame(app, now, &in, false, capture) && capture) ++failures;
            if (ct == 1100) lineMuted = ew::mute::Flags(3) == ew::mute::Chat && app.renderer.MenuOpen() &&
                std::none_of(app.chatLines.begin(), app.chatLines.end(), [](const ew::ui::ChatLine& l) { return l.memberId == 3; });
            if (ct == 1700) emoteMuted = ew::mute::Flags(3) == (ew::mute::Chat | ew::mute::Emote) &&
                std::none_of(app.mock.popups.begin(), app.mock.popups.end(), [](const ew::ui::Popup& p) { return p.memberId == 3; });
            if (ct == 1850) closed = !app.renderer.MenuOpen() && app.chatInput.IsOpen();
        }
        if (!aimed) { ++failures; ew::Trace("SHOT_FAIL", "point: a line, bubble or menu row was not on screen"); }
        if (!lineMuted) { ++failures; ew::Trace("SHOT_FAIL", "point: mute chat from his line did not hide his lines"); }
        if (!emoteMuted) { ++failures; ew::Trace("SHOT_FAIL", "point: mute emotes from his bubble did not hide his sticker"); }
        if (!closed) { ++failures; ew::Trace("SHOT_FAIL", "point: a click on nothing did not close the menu (or closed the box)"); }
        ew::Trace("POINT_SELFTEST", "line=%u|emote=%u|closed=%u", lineMuted ? 1U : 0U, emoteMuted ? 1U : 0U, closed ? 1U : 0U);
        app.chatInput.Close(t4 + 1900); ew::mute::Replace({}); io.MouseDrawCursor = false;
    }
    WaitGpu();
    std::printf("shots=%zu failures=%d gpu_textures=%u gpu_mb=%.1f\n", next, failures, g_cache.Snapshot().textures, g_cache.Snapshot().bytes / 1048576.0);
    ew::Trace("SHOTS", "count=%zu|failures=%d|gpu_textures=%u|gpu_mb=%.1f|pages=%zu", next, failures, g_cache.Snapshot().textures, g_cache.Snapshot().bytes / 1048576.0, pages.size());
    return failures ? 1 : 0;
}
}

int wmain(int argc, wchar_t** argv) {
    std::wstring root, shotDir, sortie; bool sized = false;
    for (int i = 1; i < argc; ++i) {
        const std::wstring a = argv[i];
        if (a == L"--root" && i + 1 < argc) root = argv[++i];
        else if (a == L"--shot" && i + 1 < argc) shotDir = argv[++i];
        else if (a == L"--sortie" && i + 1 < argc) sortie = argv[++i];
        else if (a == L"--size" && i + 1 < argc) { unsigned w = 0, h = 0; if (swscanf_s(argv[++i], L"%ux%u", &w, &h) == 2 && w >= 640 && h >= 360) { g_width = w; g_height = h; sized = true; } }
    }
    if (root.empty()) { wchar_t exe[MAX_PATH]{}; GetModuleFileNameW(nullptr, exe, MAX_PATH); root = exe; root.resize(root.find_last_of(L"\\/")); }
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (!shotDir.empty()) CreateDirectoryW(shotDir.c_str(), nullptr);
    _wfopen_s(&ew::g_traceFile, (shotDir.empty() ? root + L"\\EmotePreview.log" : shotDir + L"\\preview.log").c_str(), L"w");
    if (HMODULE x = LoadLibraryW(L"xinput1_4.dll")) g_xinput = reinterpret_cast<XInputStateFn>(GetProcAddress(x, "XInputGetState"));
    if (shotDir.empty() && !sized) {
        // Interactive: 16:9 window filling most of the work area.
        RECT work{}; SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        const float w = (work.right - work.left) * 0.86f, h = (work.bottom - work.top) * 0.86f;
        const float k = std::min(w / 16.0f, h / 9.0f);
        g_width = std::max(960u, static_cast<UINT>(k * 16)); g_height = std::max(540u, static_cast<UINT>(k * 9));
    }
    if (shotDir.empty()) {
        if (HWND existing = FindWindowW(L"EmotePreview", nullptr)) {
            if (IsIconic(existing)) ShowWindow(existing, SW_RESTORE);
            SetForegroundWindow(existing);
            return 0;
        }
    }
    WNDCLASSEXW wc{sizeof(wc)}; wc.lpfnWndProc = WndProc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"EmotePreview"; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    RegisterClassExW(&wc);
    RECT r{0, 0, static_cast<LONG>(g_width), static_cast<LONG>(g_height)}; AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    g_window = CreateWindowExW(0, wc.lpszClassName, TW(L"表情轮盘预览（模拟游戏画面）").c_str(), WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, nullptr, nullptr, wc.hInstance, nullptr);
    if (!g_window || !InitD3D()) { MessageBoxW(nullptr, TW(L"DirectX 12 初始化失败").c_str(), TW(L"表情轮盘预览").c_str(), MB_ICONERROR); return 1; }
    if (shotDir.empty()) { ShowWindow(g_window, SW_SHOW); UpdateWindow(g_window); }
    RAWINPUTDEVICE rid{0x01, 0x02, 0, g_window}; RegisterRawInputDevices(&rid, 1, sizeof(rid));

    IMGUI_CHECKVERSION(); ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO(); io.IniFilename = nullptr;
    App app; app.root = root;
    app.regular = io.Fonts->AddFontFromFileTTF(FontPath(L"msyh.ttc").c_str(), 20.0f);
    app.bold = io.Fonts->AddFontFromFileTTF(FontPath(L"msyhbd.ttc").c_str(), 20.0f);
    if (!app.regular) app.regular = io.Fonts->AddFontDefault();
    if (!app.bold) app.bold = app.regular;
    app.renderer.SetFonts({app.regular, app.bold}); app.panel.SetFonts({app.regular, app.bold}); app.chatInput.SetFonts({app.regular, app.bold});
    { ImFontConfig serif; serif.FontDataOwnedByAtlas = false; app.serif = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(kSerifFont), static_cast<int>(kSerifFontSize), 20.0f, &serif); }
    ImGui_ImplWin32_Init(g_window);
    ImGui_ImplDX12_InitInfo info{}; info.Device = g_device; info.CommandQueue = g_queue; info.NumFramesInFlight = Frames; info.RTVFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
    info.SrvDescriptorHeap = g_pool.Heap();
    info.SrvDescriptorAllocFn = [](ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE* c, D3D12_GPU_DESCRIPTOR_HANDLE* g) { g_pool.Allocate(c, g); };
    info.SrvDescriptorFreeFn = [](ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE c, D3D12_GPU_DESCRIPTOR_HANDLE) { g_pool.Free(c); };
    ImGui_ImplDX12_Init(&info);
    g_cache.Attach(g_device, g_pool.Callbacks());

    ew::library::Start(root);
    // Wait for the scan and the first decode pass.
    for (int i = 0; i < 800; ++i) { const auto list = ew::library::Wheel(); if (!list.empty() && std::all_of(list.begin(), list.end(), [](const auto& x) { return x.state != ew::library::State::Pending; })) break; Sleep(25); }
    app.Load();
    ew::Trace("PREVIEW", "pages=%zu|stickers=%zu|layout_file=%u", app.mock.pages.size(), app.stickers.size(), app.layout.present ? 1U : 0U);

    int exitCode = 0;
    if (!sortie.empty() && !LoadBackground(sortie, app.sortieBg)) { ew::Trace("PREVIEW", "sortie_background=failed"); return 3; }
    if (!shotDir.empty()) exitCode = app.sortieBg ? RunSortieShots(app, shotDir) : RunShots(app, shotDir);
    else {
        const U64 start = GetTickCount64(); bool wasB = false, wasKeys[5]{}, markers = false; U64 lastScan = 0;
        for (MSG msg{}; msg.message != WM_QUIT;) {
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); if (msg.message == WM_QUIT) break; }
            if (msg.message == WM_QUIT) break;
            if (IsIconic(g_window)) { Sleep(50); continue; }
            ApplyResize();
            const U64 now = GetTickCount64() - start + 1000;
            if (ew::library::TakeScanRequest() || now - lastScan > 2000) { lastScan = now; if (ew::library::Scan()) { app.stickers = ew::library::Wheel(); app.RebuildPages(); } }
            const bool focused = GetForegroundWindow() == g_window;
            if (!app.panel.IsOpen() && !app.chatInput.IsOpen()) {
                // 1/2: teammates send a random sticker; 3: teammate gesture; 4: a teammate says something; B: teammate 2 on/off screen; H: HUD markers.
                const int keys[5] = {'1', '2', '3', 'H', '4'};
                for (int k = 0; k < 5; ++k) {
                    const bool down = focused && (GetAsyncKeyState(keys[k]) & 0x8000);
                    if (down && !wasKeys[k]) {
                        std::vector<const ew::ui::Hash*> all; for (const auto& pg : app.mock.pages) for (const auto& it : pg.items) if (it.used && it.sticker) all.push_back(&it.hash);
                        if (k < 2 && !all.empty()) Emit(app.mock, static_cast<U64>(k + 2), -1, all[static_cast<std::size_t>(now / 7) % all.size()], now);
                        if (k == 2) Emit(app.mock, 2, ew::ui::GesturePage[(now / 13) % 8], nullptr, now);
                        if (k == 3) markers = !markers;
                        if (k == 4) app.AddLine(static_cast<U64>(2 + (now / 11) % 3), kTeammateLines[(now / 7) % std::size(kTeammateLines)], now);
                    }
                    wasKeys[k] = down;
                }
                const bool bDown = focused && (GetAsyncKeyState('B') & 0x8000); if (bDown && !wasB) app.mock.teammateBOnScreen = !app.mock.teammateBOnScreen; wasB = bDown;
            }
            RenderFrame(app, now, nullptr, markers, nullptr);
        }
    }
    WaitGpu();
    g_cache.Detach();
    ImGui_ImplDX12_Shutdown(); ImGui_ImplWin32_Shutdown(); ImGui::DestroyContext();
    ew::library::Stop();
    return exitCode;
}
