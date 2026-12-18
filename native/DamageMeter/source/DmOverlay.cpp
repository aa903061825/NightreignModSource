// 覆盖层：在游戏 Present 上画外观面板。渲染部分沿用表情轮盘（EmoteOverlay.cpp），
// 面板打开期间的输入接管沿用永夜（abyss_window_runtime.inc）：游戏看到静止输入，面板读自己的副本。
#include "DmRuntime.h"
#include "DmStorage.h"
#include "DmNative.h"
#include "DmGame.h"
#include "DmNetwork.h"
#include "DmLanLink.h"
#include "DmI18n.h"
#include "WindowInput.h"
#include "DxIcons.h"
#include "DmPadIni.h"
#include "DmHotkeysIo.h"
#include "key_capture.h"
#include "input_release_guard.h"
#include <d3d12.h>
#include <dxgi1_4.h>
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>
#include "imgui.h"
#include "imgui_impl_dx12.h"
#include "imgui_internal.h"
#include "MinHook.h"

void ImGui_ImplDX12_TakeStockTextureStats(int* ops,long long* waitTicks);   // imgui_patched：建贴图（或录不进命令列表的更新）走原版路径、要等 GPU 的次数和等待时间
int ImGui_ImplDX12_TakeRecordedTextureUpdates();   // imgui_patched：本窗口内录进覆盖层命令列表的字形图集更新次数

namespace dm::app {
using namespace dm::ui;
namespace {
constexpr UINT kMaxFrames=8;
// 覆盖层自己的提交环：命令分配器和 ImGui 顶点缓冲按提交次数轮用，和交换链几张缓冲无关。
// 交换链最多压 2–3 帧，6 格时轮回来那格必然早已画完，Present 线程上不用再等 GPU（以前最多等 4 毫秒）。
constexpr UINT kRing=6;
constexpr UINT kDescriptorCount=64;   // 外观头像（91 张）+ 界面图集 + 字体，留余量；占用按 64 位分段记
using PresentFn=HRESULT(__stdcall*)(IDXGISwapChain*,UINT,UINT);
using Present1Fn=HRESULT(__stdcall*)(IDXGISwapChain1*,UINT,UINT,const DXGI_PRESENT_PARAMETERS*);
using ResizeFn=HRESULT(__stdcall*)(IDXGISwapChain*,UINT,UINT,UINT,DXGI_FORMAT,UINT);
using ExecuteFn=void(__stdcall*)(ID3D12CommandQueue*,UINT,ID3D12CommandList* const*);
using DIGetStateFn=HRESULT(STDMETHODCALLTYPE*)(IDirectInputDevice8W*,DWORD,LPVOID);
using DIGetDataFn=HRESULT(STDMETHODCALLTYPE*)(IDirectInputDevice8W*,DWORD,LPDIDEVICEOBJECTDATA,LPDWORD,DWORD);
using GetKbStateFn=BOOL(WINAPI*)(PBYTE);
using GetKeyStateFn=SHORT(WINAPI*)(int);
using GetRawDataFn=UINT(WINAPI*)(HRAWINPUT,UINT,LPVOID,PUINT,UINT);
using GetRawBufferFn=UINT(WINAPI*)(PRAWINPUT,PUINT,UINT);
using SetCursorPosFn=BOOL(WINAPI*)(int,int);
using ClipCursorFn=BOOL(WINAPI*)(const RECT*);
using GetCursorPosFn=BOOL(WINAPI*)(LPPOINT);

struct Frame {
    ID3D12Resource* target=nullptr;
    D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
};
struct Submission {
    ID3D12CommandAllocator* allocator=nullptr;
    UINT64 fence=0;
};
struct Icon { int id=0; ID3D12Resource* resource=nullptr; D3D12_GPU_DESCRIPTOR_HANDLE gpu{}; };

HMODULE g_module=nullptr;
SRWLOCK g_renderLock=SRWLOCK_INIT;
SRWLOCK g_queueLock=SRWLOCK_INIT;
SRWLOCK g_descriptorLock=SRWLOCK_INIT;
std::atomic_bool g_needQueue{true};
template<class Function> struct PresentPath { std::atomic<void*> target{nullptr}; std::atomic<Function> original{nullptr}; std::array<unsigned char,8> patch{}, pristine{}; };
std::atomic<void*> g_presentEntry{nullptr}, g_present1Entry{nullptr};   // dxgi 的 Present／Present1 入口，换链时从这里重新走
std::array<PresentPath<PresentFn>,8> g_presentPaths{};
std::array<PresentPath<Present1Fn>,8> g_present1Paths{};
SRWLOCK g_presentHookLock=SRWLOCK_INIT;
ResizeFn g_resize=nullptr;
ExecuteFn g_execute=nullptr;
struct QueueCandidate { ID3D12CommandQueue* queue=nullptr; UINT64 seen=0; DWORD thread=0; };
std::array<QueueCandidate,16> g_queueCandidates{};
std::atomic<UINT64> g_presentCalls{0}, g_initAttempts{0}, g_executeCalls{0};
// 上一次配队列的情况（渲染锁内写），写进 OVERLAY_INIT_WAIT，实机配不上时能看出是没收到队列还是收到了对不上
unsigned g_scanCandidates=0, g_scanSameDevice=0, g_queueMisses=0;
const char* g_queueAssociation="swapchain";
std::atomic<const char*> g_initReason{"waiting_for_present"};
ID3D12CommandQueue* g_queue=nullptr;
// 探测交换链用的队列（等不到游戏队列时连同私有设备）留到进程结束，见 WaitForGameQueue。
ID3D12CommandQueue* g_probeQueue=nullptr;
ID3D12Device* g_probeDevice=nullptr;
DWORD g_probeQueueWaitMs=20000;
IDXGISwapChain3* g_swap=nullptr;
ID3D12Device* g_device=nullptr;
ID3D12DescriptorHeap* g_srvHeap=nullptr;
ID3D12DescriptorHeap* g_rtvHeap=nullptr;
ID3D12GraphicsCommandList* g_list=nullptr;
ID3D12Fence* g_fence=nullptr;
HANDLE g_fenceEvent=nullptr;
std::array<Frame,kMaxFrames> g_frames{};
std::array<Submission,kRing> g_ring{};
Icon g_uiAtlas;
ImFont* g_fontBody=nullptr; ImFont* g_fontBold=nullptr;
std::vector<ID3D12Resource*> g_uploads;
UINT64 g_descriptorMask[kDescriptorCount/64]{};
UINT g_descriptorSize=0, g_frameCount=0, g_bbW=0, g_bbH=0;
UINT64 g_fenceValue=0, g_uploadFence=0, g_submissions=0;
// 画面计数：同一次 Present 只画一次（见 RenderFrame）；原生心跳每 10 秒取走写进 PERF。
UINT g_drawnPresent=0; bool g_drawnValid=false;
std::atomic<uint64_t> g_bakedMax{0};   // 本窗口内字体同时烘焙着的字号数最多几个（伤害数字的字号阶梯管不住时会一直涨）
std::atomic<uint64_t> g_statDraws{0}, g_statRepeat{0}, g_statBusy{0}, g_statWaited{0}, g_uiTicks{0}, g_uiMaxTicks{0};
ImGuiContext* g_context=nullptr;
bool g_dx12=false, g_ready=false, g_broken=false;
HWND g_window=nullptr;
WNDPROC g_oldWndProc=nullptr;
UINT64 g_lastAttempt=0;

// ---------------------------------------------------------------- This DLL's HUD and immutable worker snapshot
Hud g_hud;
std::atomic_bool g_settleOwner{false};
HudState g_hudState;
std::shared_ptr<const View> g_view;
RunRecord g_liveRun;
// 左手防御（原「双持防御」）：永夜导出 EldenNR_DualGuardV1(set)，set -1 问，0／1 设；返回 -1 = 还没好。
// 设置开着时每帧：问现在的值（「战斗」页显示），点了交给永夜
using DualGuardFn=int(__cdecl*)(int);
void PollDualGuard() noexcept {
    if(!g_hud.SettingsOpen()) return;
    const HMODULE abyss=GetModuleHandleW(L"EldenNR-Abyss.dll");
    const auto dual=abyss ? reinterpret_cast<DualGuardFn>(reinterpret_cast<void*>(GetProcAddress(abyss,"EldenNR_DualGuardV1"))) : nullptr;
    const int want=g_hud.TakeDualRequest();
    if(dual && want>=0) Log("DUAL_GUARD_SET on=%d result=%d",want,dual(want));
    else g_hud.dualGuard=dual ? dual(-1) : -1;
}
// 「按键」页：打开设置时读各 MOD 的 ini；设置开着时每秒看一次三个 ini 的修改时间，别处改了（遗物→设置、表情轮盘设置）就重读。
// 等按键时、本机刚写完 1.5 秒内不重读（工作线程可能还没写完）
U64 g_keysStamp=0,g_keysCheckMs=0,g_keysEditMs=0;
bool g_f7ToCapture=false;   // 等按键时按了 F7：不关设置，交给按键页（它说这个键不能用）
key_capture::Holder g_keyHold;   // 按键页等按键时，别的 MOD 的快捷键先不响应（key_capture.h）
void ReloadKeys(const char* why) noexcept {
    g_hud.keys=hotkeys::Load(); g_keysStamp=hotkeys::Stamp();
    const auto& k=g_hud.keys.vk;
    Log("HOTKEYS_READ why=%s owners=%d%d%d wardrobe=%d lobby=%d wheel=%d/%d pages=%d/%d relic=%d quest=%d curse=%d record=%d invite=%d lan=%d",why,
        g_hud.keys.owner[0]?1:0,g_hud.keys.owner[1]?1:0,g_hud.keys.owner[2]?1:0,k[hotkeys::BWardrobe],k[hotkeys::BLobby],g_hud.keys.wheelModifier,k[hotkeys::BWheel],
        k[hotkeys::BWheelPrev],k[hotkeys::BWheelNext],k[hotkeys::BRelic],k[hotkeys::BQuest],k[hotkeys::BCurse],k[hotkeys::BRecord],k[hotkeys::BInvite],k[hotkeys::BLan]);
}
void PollKeys() noexcept {
    if(!g_hud.SettingsOpen() || g_hud.Capturing()) return;
    const U64 now=GetTickCount64();
    if(now<g_keysCheckMs || now-g_keysEditMs<1500) return;
    g_keysCheckMs=now+1000;
    if(hotkeys::Stamp()!=g_keysStamp) ReloadKeys("changed");
}
void TakeKeys() noexcept {
    int binds[hotkeys::kBinds]{};
    const int n=g_hud.TakeKeyWrites(binds);
    if(!n) return;
    g_keysEditMs=GetTickCount64();
    KeysChanged(binds,n,g_hud.keys);
}
U64 g_seenFight=0, g_seenRun=0, g_seenClear=0, g_clockOrigin=0;
bool g_f7Held=false;
U64 g_padEditMs=0;
std::atomic<int> g_offlineAction{-1};
LARGE_INTEGER g_freq{}, g_last{};
std::atomic<U64> g_frequency{0};
std::atomic<U64> g_cpuTicks{0}, g_idlePresents{0};
WindowInput g_windowInput;
struct Repeat {
    bool was=false; float age=0, next=0.32f;
    bool Step(bool held,float dt) noexcept {
        if(!held) { *this={}; return false; }
        age+=dt;
        if(!was) { was=true; return true; }
        if(age>=next) { next=age+0.075f; return true; }
        return false;
    }
};
Repeat g_repUp, g_repDown, g_repLeft, g_repRight;
RECT g_oldClip{}; bool g_hasClip=false;
IDXGISwapChain* g_observedSwap=nullptr;
std::vector<unsigned char> g_atlasPixels, g_bodyBytes, g_boldBytes, g_numberBytes;
// Traditional Chinese and Japanese glyphs the GB2312 subset lacks (UI text, boss names): optional, merged into body / bold.
std::vector<unsigned char> g_bodyMore, g_boldMore;
UINT g_atlasW=0, g_atlasH=0;
ImFont* g_fontNumber=nullptr;
U64 ClockTicks() noexcept { LARGE_INTEGER value{}; QueryPerformanceCounter(&value); return static_cast<U64>(value.QuadPart); }

std::atomic<bool> g_owned{false};          // 面板可见：游戏只看到静止输入
bool InputBlocked() { return g_owned.load(std::memory_order_acquire); }

DIGetStateFn oDIGetState=nullptr;
DIGetDataFn oDIGetData=nullptr;
GetKbStateFn oGetKeyboardState=nullptr;
GetKeyStateFn oGetAsyncKeyState=nullptr, oGetKeyState=nullptr;
GetRawDataFn oGetRawInputData=nullptr;
GetRawBufferFn oGetRawInputBuffer=nullptr;
SetCursorPosFn oSetCursorPos=nullptr;
ClipCursorFn oClipCursor=nullptr;
GetCursorPosFn oGetCursorPos=nullptr, oGetPhysicalCursorPos=nullptr;

template<class T> void Release(T*& object) noexcept { if(object!=nullptr) object->Release(); object=nullptr; }

// ---------------------------------------------------------------- 输入钩子（永夜同款）
SHORT AsyncKey(int vk) { return oGetAsyncKeyState?oGetAsyncKeyState(vk):GetAsyncKeyState(vk); }
// Only keyboard/mouse DirectInput is neutralized. Steam Input and controllers are untouched.
HRESULT STDMETHODCALLTYPE hkDIGetState(IDirectInputDevice8W* dev,DWORD cb,LPVOID data) {
    const HRESULT result=oDIGetState(dev,cb,data);
    if(SUCCEEDED(result) && data && InputBlocked() && (cb==256 || cb==sizeof(DIMOUSESTATE) || cb==sizeof(DIMOUSESTATE2))) memset(data,0,cb);
    return result;
}
// 面板接管时，面板打开前按下、打开期间才松开的键，松开照样交给游戏（input_release_guard.h）；
// 以前整批丢掉，游戏一直当成按着（按住 W 开 F7，关掉后角色自己往前走）。
HRESULT STDMETHODCALLTYPE hkDIGetData(IDirectInputDevice8W* dev,DWORD cb,LPDIDEVICEOBJECTDATA data,LPDWORD inout,DWORD flags) {
    const HRESULT result=oDIGetData(dev,cb,data,inout,flags);
    if(SUCCEEDED(result) && inout) {
        bool block=false;
        if(dev && InputBlocked()) {
            DIDEVICEINSTANCEW info{}; info.dwSize=sizeof(info);
            if(SUCCEEDED(dev->GetDeviceInfo(&info))) {
                const DWORD type=GET_DIDEVICE_TYPE(info.dwDevType);
                block=type==DI8DEVTYPE_KEYBOARD || type==DI8DEVTYPE_MOUSE;
            }
        }
        *inout=release_guard::FilterDeviceData(dev,cb,data,*inout,flags,block,release_guard::DiProbe{});
    }
    return result;
}
BOOL WINAPI hkGetKeyboardState(PBYTE keys) {
    const BOOL r=oGetKeyboardState(keys);
    if(r && keys && InputBlocked()) memset(keys,0,256);
    return r;
}
SHORT WINAPI hkGetAsyncKeyState(int vk) { const SHORT s=oGetAsyncKeyState(vk); return InputBlocked()?0:s; }
SHORT WINAPI hkGetKeyState(int vk) { const SHORT s=oGetKeyState(vk); return InputBlocked()?0:s; }
BOOL WINAPI hkSetCursorPos(int x,int y) { return g_owned.load()?TRUE:oSetCursorPos(x,y); }
BOOL WINAPI hkClipCursor(const RECT* r) { return g_owned.load()?oClipCursor(nullptr):oClipCursor(r); }
// 游戏可能用轮询到的光标位置算视角；面板打开时让它一直看到同一个位置。面板自己用原函数。
std::atomic<bool> g_cursorHeld{false};
std::atomic<LONG64> g_heldCursor{0};
BOOL HeldCursor(GetCursorPosFn original,LPPOINT point) {
    if(!original) return FALSE;
    if(!point || !InputBlocked()) { g_cursorHeld=false; return original(point); }
    if(!g_cursorHeld.load()) {
        POINT now{};
        if(!original(&now)) return FALSE;
        g_heldCursor=(LONG64(now.x)<<32)|LONG64(ULONG(now.y));
        g_cursorHeld=true;
    }
    const LONG64 held=g_heldCursor.load();
    point->x=LONG(held>>32); point->y=LONG(ULONG(held&0xffffffff));
    return TRUE;
}
BOOL WINAPI hkGetCursorPos(LPPOINT point) { return HeldCursor(oGetCursorPos,point); }
BOOL WINAPI hkGetPhysicalCursorPos(LPPOINT point) { return HeldCursor(oGetPhysicalCursorPos,point); }
// 面板自己读光标用 GetCursorInfo：RTSS 也挂了 GetCursorPos，在 Present 里调用它的处理会在 dxgi 里崩（离线自测实测）。
bool ClientCursor(HWND h,POINT& point) {
    CURSORINFO info{}; info.cbSize=sizeof info;
    if(!GetCursorInfo(&info)) return false;
    point=info.ptScreenPos;
    return ScreenToClient(h,&point)!=FALSE;
}
UINT ReadRawInputData(HRAWINPUT input,UINT command,LPVOID data,PUINT bytes,UINT header) {
    return oGetRawInputData?oGetRawInputData(input,command,data,bytes,header):GetRawInputData(input,command,data,bytes,header);
}
void PreserveRawInput(const RAWINPUT* input,UINT bytes,HWND h) {
    if(!g_owned.load() || bytes<sizeof(RAWINPUTHEADER) || input->header.dwSize>bytes || input->header.dwSize<sizeof(RAWINPUTHEADER)) return;
    const auto now=GetTickCount64();
    if(input->header.dwType==RIM_TYPEMOUSE && bytes>=FIELD_OFFSET(RAWINPUT,data)+sizeof(RAWMOUSE)) {
        const auto flags=input->data.mouse.usButtonFlags;
        POINT point{}; const bool hasPoint=h && ClientCursor(h,point);
        if(flags&RI_MOUSE_LEFT_BUTTON_DOWN) g_windowInput.Mouse(true,true,now,hasPoint?&point:nullptr);
        if(flags&RI_MOUSE_LEFT_BUTTON_UP) g_windowInput.Mouse(false,true,now,nullptr);
        if(flags&RI_MOUSE_WHEEL) g_windowInput.Wheel(static_cast<SHORT>(input->data.mouse.usButtonData),true,now);
    } else if(input->header.dwType==RIM_TYPEKEYBOARD && bytes>=FIELD_OFFSET(RAWINPUT,data)+sizeof(RAWKEYBOARD)) {
        const auto& key=input->data.keyboard;
        g_windowInput.Key(key.VKey,(key.Flags&RI_KEY_BREAK)==0,true,now);
    }
}
// DirectInput（dinput8 的 DIEmWin）的键盘、鼠标也从这里读：只问大小的那次照实回答；读数据时接管中只放它收到过按下的键的松开
// （input_release_guard.h FilterRaw，Q 键锁定）。
UINT WINAPI hkGetRawInputData(HRAWINPUT input,UINT command,LPVOID data,PUINT bytes,UINT header) {
    const UINT result=oGetRawInputData(input,command,data,bytes,header);
    if(result==UINT(-1) || command!=RID_INPUT || !data) return result;
    const bool blocked=InputBlocked();
    if(result>=sizeof(RAWINPUTHEADER) && release_guard::FilterRaw(static_cast<RAWINPUT*>(data),result,blocked)) return result;
    if(blocked) {
        if(data && result) memset(data,0,result);
        if(bytes) *bytes=0;
        return 0;
    }
    return result;
}
UINT WINAPI hkGetRawInputBuffer(PRAWINPUT data,PUINT bytes,UINT header) {
    const UINT capacity=bytes?*bytes:0;
    const UINT result=oGetRawInputBuffer(data,bytes,header);
    if(result!=UINT(-1) && InputBlocked()) {
        if(data) {
            UINT offset=0;
            for(UINT i=0;i<result && offset<=capacity && capacity-offset>=sizeof(RAWINPUTHEADER);++i) {
                auto* input=reinterpret_cast<const RAWINPUT*>(reinterpret_cast<const BYTE*>(data)+offset);
                const UINT size=input->header.dwSize;
                if(size<sizeof(RAWINPUTHEADER) || size>capacity-offset) break;
                PreserveRawInput(input,size,g_window);
                const uint64_t next=(uint64_t(offset)+size+sizeof(void*)-1)&~uint64_t(sizeof(void*)-1);
                if(next<=offset || next>capacity) break;
                offset=static_cast<UINT>(next);
            }
            if(capacity) memset(data,0,capacity);
        }
        if(bytes) *bytes=0;
        return 0;
    }
    return result;
}
LRESULT CALLBACK PanelWndProc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    // 接管开关变了、失焦、重新拿到焦点：游戏的鼠标键按住位和线程键状态跟实际对齐（input_release_guard.h SyncMouse，）
    release_guard::BeforeMessage(h,msg,wp,InputBlocked(),release_guard::WinSys{oGetAsyncKeyState,oGetKeyboardState},
        [&](UINT m,WPARAM w,LPARAM l){ release_guard::Delivered(m,w); if(g_oldWndProc) CallWindowProcW(g_oldWndProc,h,m,w,l); });
    if(g_owned.load()) {
        const auto now=GetTickCount64();
        if(msg==WM_INPUT) {
            RAWINPUT input{}; UINT bytes=sizeof input;
            const UINT read=ReadRawInputData(reinterpret_cast<HRAWINPUT>(lp),RID_INPUT,&input,&bytes,sizeof(RAWINPUTHEADER));
            if(read!=UINT(-1)) PreserveRawInput(&input,read,h);
        } else if(msg==WM_LBUTTONDOWN || msg==WM_LBUTTONUP || msg==WM_LBUTTONDBLCLK) {
            POINT point{static_cast<short>(LOWORD(lp)),static_cast<short>(HIWORD(lp))};
            g_windowInput.Mouse(msg!=WM_LBUTTONUP,false,now,&point);
        } else if(msg==WM_KEYDOWN || msg==WM_SYSKEYDOWN || msg==WM_KEYUP || msg==WM_SYSKEYUP) {
            g_windowInput.Key(static_cast<int>(wp),msg==WM_KEYDOWN || msg==WM_SYSKEYDOWN,false,now);
        } else if(msg==WM_MOUSEWHEEL) g_windowInput.Wheel(GET_WHEEL_DELTA_WPARAM(wp),false,now);
    }
    if(InputBlocked()) {
        switch(msg) {
        case WM_KEYDOWN: case WM_KEYUP: case WM_SYSKEYDOWN: case WM_SYSKEYUP: case WM_CHAR: case WM_SYSCHAR:
        case WM_MOUSEMOVE: case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_RBUTTONDOWN: case WM_RBUTTONUP:
        case WM_MBUTTONDOWN: case WM_MBUTTONUP: case WM_MOUSEWHEEL: case WM_XBUTTONDOWN: case WM_XBUTTONUP:
        case WM_LBUTTONDBLCLK: case WM_RBUTTONDBLCLK: case WM_MBUTTONDBLCLK: case WM_XBUTTONDBLCLK: case WM_MOUSEHWHEEL:
            if(release_guard::PassWhileBlocked(msg,wp)) break;   // 游戏收到过按下的键：松开照样给
            return 0;
        case WM_INPUT:
            return DefWindowProcW(h,msg,wp,lp);
        case WM_SETCURSOR:
            if(g_owned.load()) { SetCursor(nullptr); return TRUE; }   // 面板自己画光标
            break;
        default: break;
        }
    }
    release_guard::Delivered(msg,wp);
    return g_oldWndProc?CallWindowProcW(g_oldWndProc,h,msg,wp,lp):DefWindowProcW(h,msg,wp,lp);
}
bool Subclass(HWND window) {
    if(g_window==window && g_oldWndProc!=nullptr) return true;
    if(g_window!=nullptr && g_oldWndProc!=nullptr && IsWindow(g_window) &&
       reinterpret_cast<WNDPROC>(GetWindowLongPtrW(g_window,GWLP_WNDPROC))==PanelWndProc)
        (void)SetWindowLongPtrW(g_window,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(g_oldWndProc));
    g_oldWndProc=nullptr;
    g_window=window;
    SetLastError(ERROR_SUCCESS);
    const LONG_PTR prior=SetWindowLongPtrW(window,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(PanelWndProc));
    if(prior==0 && GetLastError()!=ERROR_SUCCESS) return false;
    g_oldWndProc=reinterpret_cast<WNDPROC>(prior);
    return true;
}

// ---------------------------------------------------------------- 面板输入
void SetOwned(bool owned) {
    if(owned==g_owned.load(std::memory_order_acquire)) return;
    if(owned) {
        g_windowInput.Reset(); g_repUp=g_repDown=g_repLeft=g_repRight=Repeat{};
        g_hasClip=GetClipCursor(&g_oldClip)!=FALSE;
        g_owned.store(true,std::memory_order_release);
        if(oClipCursor) oClipCursor(nullptr);
    } else {
        g_owned.store(false,std::memory_order_release);
        const bool focused=g_window && GetForegroundWindow()==g_window;
        if(oClipCursor) oClipCursor(focused && g_hasClip?&g_oldClip:nullptr);
        g_hasClip=false;
    }
    Log("INPUT_OWNER wants_input=%u",owned?1U:0U);
}
UiInput PollInput(float dt) {
    UiInput in{}; in.dt=dt;
    const bool focused=g_window && GetForegroundWindow()==g_window;
    const U64 now=GetTickCount64();
    static constexpr int keys[]={VK_UP,VK_DOWN,VK_LEFT,VK_RIGHT,'W','A','S','D',VK_RETURN,VK_SPACE,VK_ESCAPE,VK_BACK,'Q','E',VK_LBUTTON};
    for(int vk:keys) g_windowInput.Sample(vk,focused && (AsyncKey(vk)&0x8000)!=0,now);
    const auto frame=g_windowInput.Drain(focused);
    auto held=[&](int vk) { return frame.held[static_cast<std::size_t>(vk)] || frame.pressed[static_cast<std::size_t>(vk)]; };
    auto pressed=[&](int vk) { return frame.pressed[static_cast<std::size_t>(vk)]; };
    in.up=g_repUp.Step(held(VK_UP)||held('W'),dt); in.down=g_repDown.Step(held(VK_DOWN)||held('S'),dt);
    in.left=g_repLeft.Step(held(VK_LEFT)||held('A'),dt); in.right=g_repRight.Step(held(VK_RIGHT)||held('D'),dt);
    in.confirm=pressed(VK_RETURN)||pressed(VK_SPACE); in.back=pressed(VK_ESCAPE)||pressed(VK_BACK);
    in.prevPage=pressed('Q'); in.nextPage=pressed('E');
    // 「按键」页等按键：这一帧新按下的键（字母数字、F1–F12、Tab、~、Del Ins Home End；F7 由 F7 那里转过来）
    if(g_hud.Capturing()) {
        static std::array<bool,256> was{};
        for(int vk=1;vk<256;++vk) {
            if(!hotkeys::Capturable(vk) || vk==VK_F7) continue;
            const bool down=focused && (AsyncKey(vk)&0x8000)!=0;
            if(down && !was[size_t(vk)] && !in.key) in.key=vk;
            was[size_t(vk)]=down;
        }
        if(g_f7ToCapture) { in.key=VK_F7; g_f7ToCapture=false; }
    }
    RECT rectangle{}; POINT point{};
    const bool rect=g_window && GetClientRect(g_window,&rectangle) && rectangle.right>0 && rectangle.bottom>0 && g_bbW && g_bbH;
    auto scale=[&](POINT p) { return ImVec2(float(p.x)*float(g_bbW)/float(rectangle.right),float(p.y)*float(g_bbH)/float(rectangle.bottom)); };
    if(rect && focused && ClientCursor(g_window,point) && point.x>=0 && point.y>=0 && point.x<rectangle.right && point.y<rectangle.bottom) { in.mouse=scale(point); in.mouseValid=true; }
    in.mouseDown=frame.held[VK_LBUTTON]; in.mousePressed=frame.pressed[VK_LBUTTON];
    if(in.mousePressed && frame.clickPoint && rect) { in.mouse=scale(frame.point); in.mouseValid=true; }
    in.wheel=float(frame.wheel)/float(WHEEL_DELTA);
    return in;
}

// ---------------------------------------------------------------- 渲染资源
void AllocateDescriptor(ImGui_ImplDX12_InitInfo*,D3D12_CPU_DESCRIPTOR_HANDLE* cpu,D3D12_GPU_DESCRIPTOR_HANDLE* gpu) noexcept {
    *cpu={}; *gpu={};
    AcquireSRWLockExclusive(&g_descriptorLock);
    if(g_srvHeap!=nullptr) {
        for(UINT i=0;i<kDescriptorCount;++i) {
            if((g_descriptorMask[i/64]&(1ULL<<(i%64)))!=0) continue;
            g_descriptorMask[i/64]|=1ULL<<(i%64);
            *cpu=g_srvHeap->GetCPUDescriptorHandleForHeapStart();
            *gpu=g_srvHeap->GetGPUDescriptorHandleForHeapStart();
            cpu->ptr+=static_cast<SIZE_T>(i)*g_descriptorSize;
            gpu->ptr+=static_cast<UINT64>(i)*g_descriptorSize;
            break;
        }
    }
    ReleaseSRWLockExclusive(&g_descriptorLock);
}
void FreeDescriptor(ImGui_ImplDX12_InitInfo*,D3D12_CPU_DESCRIPTOR_HANDLE cpu,D3D12_GPU_DESCRIPTOR_HANDLE) noexcept {
    AcquireSRWLockExclusive(&g_descriptorLock);
    if(g_srvHeap!=nullptr && g_descriptorSize!=0 && cpu.ptr!=0) {
        const SIZE_T base=g_srvHeap->GetCPUDescriptorHandleForHeapStart().ptr;
        if(cpu.ptr>=base && (cpu.ptr-base)%g_descriptorSize==0) {
            const SIZE_T i=(cpu.ptr-base)/g_descriptorSize;
            if(i<kDescriptorCount) g_descriptorMask[i/64]&=~(1ULL<<(i%64));
        }
    }
    ReleaseSRWLockExclusive(&g_descriptorLock);
}
bool UploadIcons() {
    D3D12_CPU_DESCRIPTOR_HANDLE cpu{}; D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
    AllocateDescriptor(nullptr,&cpu,&gpu);
    ID3D12Resource* texture=nullptr; ID3D12Resource* upload=nullptr;
    if(!cpu.ptr || !dm::RecordRgbaTexture(g_device,g_list,g_atlasPixels.data(),g_atlasW,g_atlasH,cpu,&texture,&upload)) return false;
    g_uiAtlas.resource=texture; g_uiAtlas.gpu=gpu;
    g_uploads.push_back(upload);
    Log("ASSETS_GPU_READY atlas=%ux%u",g_atlasW,g_atlasH);
    return true;
}
bool SameDevice(IUnknown* left,IUnknown* right) noexcept {
    if(left==nullptr || right==nullptr) return false;
    IUnknown* a=nullptr; IUnknown* b=nullptr;
    const bool okay=SUCCEEDED(left->QueryInterface(IID_PPV_ARGS(&a))) && SUCCEEDED(right->QueryInterface(IID_PPV_ARGS(&b))) && a==b;
    Release(a); Release(b);
    return okay;
}
// 表情轮盘沿用的有界 DXGI 队列关联检查，不依赖游戏偏移。
bool ReferencesQueue(IDXGISwapChain3* swap,ID3D12CommandQueue* queue) {
    IUnknown* identity=nullptr;
    if(FAILED(queue->QueryInterface(IID_PPV_ARGS(&identity)))) return false;
    bool match=false;
    const auto start=reinterpret_cast<U64>(swap);
    for(std::size_t i=0;i<512;++i) {
        std::uintptr_t value=0;
        if(!dm::native::Read(start+i*sizeof(value),value)) break;
        if(value==reinterpret_cast<std::uintptr_t>(queue) || value==reinterpret_cast<std::uintptr_t>(identity)) { match=true; break; }
    }
    identity->Release();
    return match;
}
bool WaitIdle() noexcept {
    if(g_queue==nullptr || g_fence==nullptr || g_device==nullptr) return true;
    if(FAILED(g_device->GetDeviceRemovedReason())) return true;
    const UINT64 value=++g_fenceValue;
    if(FAILED(g_queue->Signal(g_fence,value))) return false;
    if(g_fence->GetCompletedValue()>=value) return true;
    if(g_fenceEvent==nullptr || FAILED(g_fence->SetEventOnCompletion(value,g_fenceEvent))) return false;
    return WaitForSingleObject(g_fenceEvent,2000)==WAIT_OBJECT_0;
}
void ReleaseRender() noexcept {
    // 调用方已确认 GPU 空闲（或设备已移除）。
    if(g_context!=nullptr) ImGui::SetCurrentContext(g_context);
    if(g_dx12) { ImGui_ImplDX12_Shutdown(); g_dx12=false; }
    Release(g_uiAtlas.resource); g_uiAtlas={};
    for(auto*& upload:g_uploads) Release(upload);
    g_uploads.clear();
    for(auto& frame:g_frames) { Release(frame.target); frame={}; }
    for(auto& slot:g_ring) { Release(slot.allocator); slot={}; }
    Release(g_list); Release(g_rtvHeap); Release(g_srvHeap); Release(g_fence); Release(g_swap); Release(g_device); Release(g_queue);
    if(g_fenceEvent!=nullptr) CloseHandle(g_fenceEvent);
    g_fenceEvent=nullptr;
    for(UINT64& m:g_descriptorMask) m=0;
    g_descriptorSize=0; g_frameCount=0; g_fenceValue=0; g_uploadFence=0; g_submissions=0;
    g_ready=false;
    g_needQueue.store(true,std::memory_order_release);
}
void RememberQueue(ID3D12CommandQueue* queue) noexcept {
    if(queue==nullptr || queue->GetDesc().Type!=D3D12_COMMAND_LIST_TYPE_DIRECT) return;
    ID3D12CommandQueue* evicted=nullptr;
    AcquireSRWLockExclusive(&g_queueLock);
    QueueCandidate* target=nullptr;
    for(auto& entry:g_queueCandidates) if(entry.queue==queue) { target=&entry; break; }
    if(target==nullptr) for(auto& entry:g_queueCandidates) if(entry.queue==nullptr) { target=&entry; break; }
    if(target==nullptr) target=&*std::min_element(g_queueCandidates.begin(),g_queueCandidates.end(),[](const auto& a,const auto& b) { return a.seen<b.seen; });
    if(target->queue!=queue) { queue->AddRef(); evicted=target->queue; target->queue=queue; }
    target->seen=GetTickCount64(); target->thread=GetCurrentThreadId();
    ReleaseSRWLockExclusive(&g_queueLock);
    Release(evicted);
}
// 先找交换链对象里引用到的队列（表情轮盘同款）；连续几次都找不到时，退而用“同一设备、刚在 Present 这条线程上提交过”的直接队列，
// 再不行且同设备只有一个直接队列就用它，避免进战斗后才初始化时卡在 matching_direct_queue。
ID3D12CommandQueue* AcquireAssociatedQueue(IDXGISwapChain3* swap,ID3D12Device* device,bool fallback) noexcept {
    std::array<QueueCandidate,16> candidates{};
    AcquireSRWLockShared(&g_queueLock);
    for(std::size_t i=0;i<candidates.size();++i) { candidates[i]=g_queueCandidates[i]; if(candidates[i].queue) candidates[i].queue->AddRef(); }
    ReleaseSRWLockShared(&g_queueLock);
    ID3D12CommandQueue* selected=nullptr; QueueCandidate* sameThread=nullptr; QueueCandidate* onlyDevice=nullptr;
    const DWORD thread=GetCurrentThreadId();
    g_scanCandidates=0; g_scanSameDevice=0;
    for(auto& candidate:candidates) {
        if(candidate.queue==nullptr) continue;
        ++g_scanCandidates;
        ID3D12Device* owner=nullptr;
        const bool sameDevice=SUCCEEDED(candidate.queue->GetDevice(IID_PPV_ARGS(&owner))) && SameDevice(device,owner);
        Release(owner);
        if(!sameDevice) { Release(candidate.queue); continue; }
        ++g_scanSameDevice;
        if(selected==nullptr && ReferencesQueue(swap,candidate.queue)) { selected=candidate.queue; candidate.queue=nullptr; continue; }
        if(candidate.thread==thread && (sameThread==nullptr || candidate.seen>sameThread->seen)) sameThread=&candidate;
        onlyDevice=&candidate;
    }
    g_queueAssociation="swapchain";
    if(selected==nullptr && fallback) {
        QueueCandidate* pick=sameThread!=nullptr?sameThread:(g_scanSameDevice==1?onlyDevice:nullptr);
        if(pick!=nullptr) { selected=pick->queue; pick->queue=nullptr; g_queueAssociation=pick==sameThread?"present_thread":"single_queue"; }
    }
    for(auto& candidate:candidates) Release(candidate.queue);
    return selected;
}
bool InitWait(const char* reason) noexcept {
    static UINT64 next=0;
    const char* previous=g_initReason.exchange(reason,std::memory_order_acq_rel);
    const UINT64 now=GetTickCount64();
    if(std::strcmp(previous,reason)!=0 || now>=next) {
        next=now+5000;
        Log("OVERLAY_INIT_WAIT reason=%s present=%llu attempts=%llu executes=%llu candidates=%u same_device=%u",reason,g_presentCalls.load(),g_initAttempts.load(),
            g_executeCalls.load(),g_scanCandidates,g_scanSameDevice);
    }
    return false;
}
bool InitializeRender(IDXGISwapChain* swap) {
    ++g_initAttempts;
    DXGI_SWAP_CHAIN_DESC desc{};
    if(FAILED(swap->QueryInterface(IID_PPV_ARGS(&g_swap))) || FAILED(g_swap->GetDevice(IID_PPV_ARGS(&g_device))) ||
       FAILED(g_swap->GetDesc(&desc)) || desc.BufferCount==0 || desc.BufferCount>kMaxFrames) {
        ReleaseRender(); return InitWait("swapchain_query_or_buffer_count");
    }
    g_queue=AcquireAssociatedQueue(g_swap,g_device,g_queueMisses>=5);
    if(g_queue==nullptr) { ++g_queueMisses; ReleaseRender(); return InitWait("matching_direct_queue"); }
    if(g_probeQueue!=nullptr && g_probeQueue!=g_queue) Log("OVERLAY_PROBE_QUEUE renderer_queue_differs=1 probe=%p renderer=%p",static_cast<void*>(g_probeQueue),static_cast<void*>(g_queue));
    g_frameCount=desc.BufferCount; g_bbW=desc.BufferDesc.Width; g_bbH=desc.BufferDesc.Height;
    D3D12_DESCRIPTOR_HEAP_DESC srv{}; srv.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; srv.NumDescriptors=kDescriptorCount; srv.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    D3D12_DESCRIPTOR_HEAP_DESC rtv{}; rtv.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV; rtv.NumDescriptors=g_frameCount;
    if(FAILED(g_device->CreateDescriptorHeap(&srv,IID_PPV_ARGS(&g_srvHeap))) || FAILED(g_device->CreateDescriptorHeap(&rtv,IID_PPV_ARGS(&g_rtvHeap))) ||
       FAILED(g_device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&g_fence))) || (g_fenceEvent=CreateEventW(nullptr,FALSE,FALSE,nullptr))==nullptr) {
        ReleaseRender(); return InitWait("descriptor_heap_or_fence");
    }
    g_descriptorSize=g_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    const UINT rtvSize=g_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    auto handle=g_rtvHeap->GetCPUDescriptorHandleForHeapStart();
    DXGI_FORMAT format=desc.BufferDesc.Format;
    for(auto& slot:g_ring) if(FAILED(g_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&slot.allocator)))) {
        ReleaseRender(); return InitWait("backbuffer_or_allocator");
    }
    for(UINT i=0;i<g_frameCount;++i) {
        if(FAILED(g_swap->GetBuffer(i,IID_PPV_ARGS(&g_frames[i].target)))) {
            ReleaseRender(); return InitWait("backbuffer_or_allocator");
        }
        if(format==DXGI_FORMAT_UNKNOWN) format=g_frames[i].target->GetDesc().Format;
        g_device->CreateRenderTargetView(g_frames[i].target,nullptr,handle);
        g_frames[i].rtv=handle;
        handle.ptr+=rtvSize;
    }
    if(FAILED(g_device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,g_ring[0].allocator,nullptr,IID_PPV_ARGS(&g_list)))) {
        ReleaseRender(); return InitWait("command_list");
    }
    // 头像一次录制、一次提交，不在 CPU 上等 GPU。
    if(!UploadIcons()) { if(WaitIdle()) ReleaseRender(); return InitWait("atlas_upload"); }
    if(FAILED(g_list->Close())) { ReleaseRender(); return InitWait("upload_list_close"); }
    if(!g_uploads.empty()) {
        ID3D12CommandList* lists[]={g_list};
        g_queue->ExecuteCommandLists(1,lists);
        g_uploadFence=++g_fenceValue;
        if(FAILED(g_queue->Signal(g_fence,g_uploadFence))) { g_broken=true; return InitWait("upload_fence_signal"); }
        g_ring[0].fence=g_uploadFence;
    }
    if(g_context==nullptr) {
        IMGUI_CHECKVERSION(); g_context=ImGui::CreateContext();
        ImGui::SetCurrentContext(g_context);
        auto& io=ImGui::GetIO(); io.IniFilename=nullptr; io.LogFilename=nullptr;
        io.ConfigFlags|=ImGuiConfigFlags_NoMouseCursorChange;
        ImFontConfig config{}; config.FontDataOwnedByAtlas=false;
        ImFontConfig more=config; more.MergeMode=true;
        g_fontBody=io.Fonts->AddFontFromMemoryTTF(g_bodyBytes.data(),int(g_bodyBytes.size()),21,&config);
        if(g_fontBody && !g_bodyMore.empty()) io.Fonts->AddFontFromMemoryTTF(g_bodyMore.data(),int(g_bodyMore.size()),21,&more);
        g_fontBold=io.Fonts->AddFontFromMemoryTTF(g_boldBytes.data(),int(g_boldBytes.size()),21,&config);
        if(g_fontBold && !g_boldMore.empty()) io.Fonts->AddFontFromMemoryTTF(g_boldMore.data(),int(g_boldMore.size()),21,&more);
        g_fontNumber=io.Fonts->AddFontFromMemoryTTF(g_numberBytes.data(),int(g_numberBytes.size()),24,&config);
        if(!g_fontBody || !g_fontBold || !g_fontNumber) return InitWait("font_parse");
        Log("FONTS_READY memory_loaded=1 regular=%zu bold=%zu number=%zu i18n=%zu,%zu",g_bodyBytes.size(),g_boldBytes.size(),g_numberBytes.size(),g_bodyMore.size(),g_boldMore.size());
    }
    if(!Subclass(desc.OutputWindow)) { if(WaitIdle()) ReleaseRender(); return InitWait("window_subclass"); }
    ImGui_ImplDX12_InitInfo info{};
    info.Device=g_device; info.CommandQueue=g_queue; info.NumFramesInFlight=static_cast<int>(kRing);
    info.RTVFormat=format; info.SrvDescriptorHeap=g_srvHeap;
    info.SrvDescriptorAllocFn=AllocateDescriptor; info.SrvDescriptorFreeFn=FreeDescriptor;
    if(!ImGui_ImplDX12_Init(&info)) { if(WaitIdle()) ReleaseRender(); return InitWait("dx12_backend"); }
    g_dx12=true; g_ready=true;
    g_initReason.store("ready",std::memory_order_release);
    g_needQueue.store(false,std::memory_order_release);
    Log("OVERLAY_READY buffers=%u size=%ux%u format=%u queue_association=%s attempts=%llu",g_frameCount,g_bbW,g_bbH,static_cast<UINT>(format),g_queueAssociation,g_initAttempts.load());
    return true;
}

void UpdateHud() {
    g_hud.SetSettleOwner(g_settleOwner.load());
    const U64 now=GetTickCount64();
    if(!g_clockOrigin) g_clockOrigin=now;
    g_hud.SetTime(float(now-g_clockOrigin)/1000.0f);
    g_hudState.yield=PanelYielded();
    const bool updated=TryView(g_view);
    if(updated && g_view) {
        g_hudState.live=g_view->active?&g_view->live:nullptr; g_hudState.liveIdle=!g_view->fighting;
        g_hudState.runs=g_view->runs.get(); g_hudState.current=g_view->current.get();
        g_hudState.party=g_view->party; g_hudState.status=g_view->status; g_hudState.lockedPoise=g_view->lockedPoise; g_hudState.bossPoise=g_view->bossPoise; g_hudState.netTags=g_view->netTags; g_hudState.pause=g_view->pause; g_hudState.shrink=g_view->shrink;
        if(g_seenClear!=g_view->cleared) { g_seenClear=g_view->cleared; g_hud.ClearFight(); }
        if(g_seenFight!=g_view->fightFinished) {
            g_seenFight=g_view->fightFinished;
            g_hud.FightFinished(g_view->lastFight,g_view->current.get(),false);
        }
        if(g_seenRun!=g_view->runFinished) {
            g_seenRun=g_view->runFinished;
            if(g_view->runs && !g_view->runs->empty()) g_hud.RunFinished(g_view->runs->back());
        }
    }
    const bool focused=g_window && GetForegroundWindow()==g_window;
    // 起只留 F7。F8 实时面板、F9 结算、F10 伤害数字都在设置里；F12 清空本场去掉。
    // F9、F10 原来还和永夜的邀请键、局域网面板键撞在一起。
    const bool f7=focused && (AsyncKey(VK_F7)&0x8000)!=0;
    // 别的 MOD 的页面在等按键或打字（遗物→设置）：F7 不开设置（key_capture.h）
    const bool othersTakeKeys=key_capture::Active() && !g_keyHold.Mine();
    if(f7 && !g_f7Held && g_hud.Capturing()) g_f7ToCapture=true;
    else if(f7 && !g_f7Held && !othersTakeKeys) {
        const bool opening=!g_hud.SettingsOpen();
        g_hud.ToggleSettings();
        if(opening && g_hud.SettingsOpen()) {
            if(GetTickCount64()-g_keysEditMs>1500) ReloadKeys("open");
            // 手柄页：刚改过（工作线程可能还没写完）就用手上的，不读回旧值
            if(GetTickCount64()-g_padEditMs>1500) {
                g_hud.pad=pad::Read();
                Log("PAD_TRIGGER_READ available=%d quick=%d drop=%d rise=%d",g_hud.pad.available,g_hud.pad.quick,g_hud.pad.drop,g_hud.pad.rise);
            }
        }
    }
    g_f7Held=f7;
    g_keyHold.Frame(g_hud.Capturing(),oGetAsyncKeyState?oGetAsyncKeyState:&GetAsyncKeyState,GetTickCount64());
    if(g_hud.TakeHistoryRequest()) {
        if(g_view && g_view->current && g_view->fighting) {
            g_liveRun=*g_view->current; g_liveRun.fights.push_back(g_view->fight); g_liveRun.endMs=g_view->now; g_liveRun.finished=false;
            g_hudState.current=&g_liveRun;
        }
        g_hud.ToggleHistory(g_hudState);
    }
    const int action=g_offlineAction.exchange(-1,std::memory_order_acq_rel);
    if(gSelfTest && action>=0) {
        if(action==0) { g_hud.CloseAll(); g_hud.ClearFight(); g_hud.settings.live=2; }
        if(action==1) { g_hud.CloseAll(); g_hud.settings.live=0; }
        if(action==2) g_hud.ToggleSettings();
        if(action==3) g_hud.ToggleHistory(g_hudState);
        if(action==4) { g_hud.CloseAll(); g_hud.settings.position=3; g_hud.settings.panelX=0.35f; g_hud.settings.panelY=0.45f; }
    }
    // Only recompute a current-run settlement when a new 20-Hz snapshot arrives
    // or the user opens history. Normal passive HUD frames never sum run history.
    if(g_hud.Browsing() && g_view && g_view->current && (updated || g_hudState.current!=&g_liveRun)) {
        g_liveRun=*g_view->current;
        if(g_view->fighting && !g_view->fight.rows.empty()) g_liveRun.fights.push_back(g_view->fight);
        g_liveRun.endMs=g_view->now; g_liveRun.finished=false; g_hudState.current=&g_liveRun;
    } else if(!g_hud.Browsing() && g_view) g_hudState.current=g_view->current.get();
    if(g_hud.TakeSettingsChanged()) SettingsChanged(g_hud.settings);
    if(g_hud.TakePadChanged()) { g_padEditMs=GetTickCount64(); PadChanged(g_hud.pad); }
    TakeKeys(); PollKeys();
    if(g_hud.TakePauseRequest()) PauseRequested();
    if(g_hud.TakeShrinkRequest()) ShrinkPauseRequested();
    PollDualGuard();
    const int backendNotice = net::TakeLanBackendNotice();
    if(backendNotice) g_hud.Toast(T(link::LanBackendNotice(backendNotice == 2)),15.0f);
    SetOwned(g_hud.WantsInput() && focused);
    char release[160];
    if(release_guard::TakeReport(release,sizeof release)) Log("INPUT_RELEASE_PASS %s",release);
}
// 韧性条贴在哪条血条下：Boss 按原生 BossList 固定布局（设置为 Boss 常显时每条 Boss 血条都画；锁定的部位优先用它自己的读数），
// 锁定的普通敌人每帧读游戏写的头顶血条坐标（跟着敌人走）。
void FindPoiseBars(UINT width,UINT height) {
    auto& bars=g_hudState.poiseBars; bars={};
    const int mode=g_hud.settings.poiseBars;
    if(!mode || !width || !height) return;
    const ImVec2 display{float(width),float(height)};
    const LockedPoise& lock=g_hudState.lockedPoise;
    for(int slot=0;slot<3;++slot) {
        const LockedPoise* p=nullptr;
        if(lock.Valid() && lock.bossSlot==slot) p=&lock;
        else if(mode==2 && g_hudState.bossPoise[std::size_t(slot)].Valid()) p=&g_hudState.bossPoise[std::size_t(slot)];
        if(!p) continue;
        auto& bar=bars[std::size_t(slot)];
        bar.anchor=BossBarAnchor(display,slot); bar.valid=bar.anchor.valid; bar.remaining=p->remaining; bar.maximum=p->maximum; bar.key=p->handle;
    }
    if(!lock.Valid() || lock.bossSlot>=0) return;
    static const U64 base=reinterpret_cast<U64>(GetModuleHandleW(nullptr));
    float x=0,y=0;
    if(!game::ImageAccepted() || !native::EnemyTagPosition(base,lock.handle,x,y)) return;
    auto& bar=bars[3];
    bar.anchor=EnemyTagAnchor(display,x,y); bar.valid=bar.anchor.valid; bar.remaining=lock.remaining; bar.maximum=lock.maximum; bar.key=lock.handle;
}
void PreparePopups() {
    g_hudState.popups.clear();
    if(!g_view) return;
    const U64 now=GetTickCount64();
    const float scale=std::min(float(g_bbW)/1920.0f,float(g_bbH)/1080.0f);
    std::array<U64,4> targets{}; unsigned targetCount=0;
    for(auto it=g_view->popups.rbegin();it!=g_view->popups.rend() && g_hudState.popups.size()<12;++it) {
        const auto& entry=*it;
        if(now<entry.lastMs || now-entry.lastMs>PopupCache::Life(entry)) continue;
        if(entry.ailment<0 ? !g_hud.settings.popups : !g_hud.settings.statusPopups) continue;   // 伤害、技艺数字归「伤害数字」，异常积累、触发、持续伤害归「异常数字」
        unsigned lane=0;
        while(lane<targetCount && targets[lane]!=entry.target) ++lane;
        if(lane==targetCount) { if(targetCount==targets.size()) continue; targets[targetCount++]=entry.target; }
        unsigned stack=0;
        // 异常伤害数字自己按种类分行、技艺伤害按种类有固定位置（DrawPopups），都不参与这里的错开
        if(!entry.dot && !entry.skill) for(const auto& old:g_hudState.popups) if(!old.dot && !old.skill && old.x==float(g_bbW)*0.53f+float(lane%2)*230*scale && (old.ailment<0)==(entry.ailment<0)) ++stack;
        PopupView popup; popup.id=entry.id;
        popup.x=float(g_bbW)*0.53f+float(lane%2)*230*scale;
        popup.y=float(g_bbH)*0.31f+float(lane/2)*180*scale+float(stack)*58*scale;
        popup.age=float(now-entry.lastMs)/1000.0f; popup.amount=entry.amount;
        popup.kill=entry.kill; popup.summon=entry.summon; popup.ailment=entry.ailment;
        popup.build=entry.build; popup.proc=entry.proc; popup.dot=entry.dot; popup.hits=entry.hits; popup.skill=entry.skill;
        popup.born=entry.bornMs && now>=entry.bornMs ? float(now-entry.bornMs)/1000.0f : popup.age;
        popup.from=entry.fromAmount; popup.gap=float(entry.gapMs)/1000.0f;
        g_hudState.popups.push_back(popup);
    }
}
void RenderFrame() {
    if(!g_ready || g_broken || FAILED(g_device->GetDeviceRemovedReason())) return;
    if(!g_hud.NeedsDraw(g_hudState)) return;
    // 别的覆盖层也挂了 Present 时，同一帧会进来两次。同一张画面再画一遍，
    // 半透明的底色就叠深一层，时有时无就是“一闪一闪”。按 Present 计数判断，同一次 Present 只画一次。
    UINT presentCount=0;
    const bool counted=SUCCEEDED(g_swap->GetLastPresentCount(&presentCount));
    if(counted && g_drawnValid && presentCount==g_drawnPresent) { g_statRepeat.fetch_add(1,std::memory_order_relaxed); return; }
    const UINT index=g_swap->GetCurrentBackBufferIndex();
    if(index>=g_frameCount) return;
    Frame& frame=g_frames[index];
    const UINT rendererIndex=static_cast<UINT>(g_submissions%kRing);
    Submission& slot=g_ring[rendererIndex];
    // 这一格的命令分配器、ImGui 顶点缓冲和字形上传缓冲都要空闲。6 格的环正常不会碰到忙；
    // 真碰到（GPU 落后 6 帧以上）就跳过这一帧，不在游戏的 Present 线程上等 GPU（2.6.8 实机：等待让每帧多 3 毫秒左右）
    const UINT64 completed=g_fence->GetCompletedValue();
    if(completed<slot.fence) { g_statBusy.fetch_add(1,std::memory_order_relaxed); return; }
    if(g_uploadFence!=0 && completed>=g_uploadFence) {
        for(auto*& upload:g_uploads) Release(upload);
        g_uploads.clear();
        g_uploadFence=0;
    }
    if(FAILED(slot.allocator->Reset()) || FAILED(g_list->Reset(slot.allocator,nullptr))) return;
    const U64 uiBegin=ClockTicks();
    LARGE_INTEGER now; QueryPerformanceCounter(&now);
    const float dt=std::clamp(float(double(now.QuadPart-g_last.QuadPart)/double(g_freq.QuadPart)),1e-4f,0.1f);
    g_last=now;
    ImGui::SetCurrentContext(g_context);
    ImGuiIO& io=ImGui::GetIO();
    io.DisplaySize=ImVec2(float(g_bbW),float(g_bbH)); io.DeltaTime=dt;
    UiInput input{}; input.dt=dt;
    if(g_hud.WantsInput()) input=PollInput(dt);
    if(input.mouseValid) io.AddMousePosEvent(input.mouse.x,input.mouse.y); else io.AddMousePosEvent(-FLT_MAX,-FLT_MAX);
    io.AddMouseButtonEvent(0,input.mouseDown);
    io.MouseDrawCursor=g_hud.WantsInput() && g_owned.load(std::memory_order_acquire);
    PreparePopups();
    ImGui_ImplDX12_NewFrame(); ImGui::NewFrame();
    const UiAssets assets{ImTextureID(g_uiAtlas.gpu.ptr),g_fontBody,g_fontBold,g_fontNumber};
    g_hud.Frame(ImGui::GetBackgroundDrawList(),io.DisplaySize,input,g_hudState,assets);
    if(g_hud.TakeSettingsChanged()) SettingsChanged(g_hud.settings);
    if(g_hud.TakePadChanged()) { g_padEditMs=GetTickCount64(); PadChanged(g_hud.pad); }
    TakeKeys(); PollKeys();
    if(g_hud.TakePauseRequest()) PauseRequested();
    if(g_hud.TakeShrinkRequest()) ShrinkPauseRequested();
    PollDualGuard();
    SetOwned(g_hud.WantsInput() && g_window && GetForegroundWindow()==g_window);
    ImGui::Render();
    if(const ImFontAtlasBuilder* builder=io.Fonts->Builder) {
        const auto baked=static_cast<uint64_t>(builder->BakedPool.Size-builder->BakedDiscardedCount);
        auto most=g_bakedMax.load(std::memory_order_relaxed);
        while(baked>most && !g_bakedMax.compare_exchange_weak(most,baked,std::memory_order_relaxed)) {}
    }
    {
        const U64 ui=ClockTicks()-uiBegin;
        g_uiTicks.fetch_add(ui,std::memory_order_relaxed);
        auto most=g_uiMaxTicks.load(std::memory_order_relaxed);
        while(ui>most && !g_uiMaxTicks.compare_exchange_weak(most,ui,std::memory_order_relaxed)) {}
    }
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource=frame.target;
    barrier.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore=D3D12_RESOURCE_STATE_PRESENT;
    barrier.Transition.StateAfter=D3D12_RESOURCE_STATE_RENDER_TARGET;
    g_list->ResourceBarrier(1,&barrier);
    g_list->OMSetRenderTargets(1,&frame.rtv,FALSE,nullptr);
    ID3D12DescriptorHeap* heaps[]={g_srvHeap};
    g_list->SetDescriptorHeaps(1,heaps);
    ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(),g_list);
    barrier.Transition.StateBefore=D3D12_RESOURCE_STATE_RENDER_TARGET;
    barrier.Transition.StateAfter=D3D12_RESOURCE_STATE_PRESENT;
    g_list->ResourceBarrier(1,&barrier);
    if(FAILED(g_list->Close())) { g_broken=true; Log("OVERLAY_DISABLED reason=command_close"); return; }
    ID3D12CommandList* lists[]={g_list};
    g_queue->ExecuteCommandLists(1,lists);
    const UINT64 signal=++g_fenceValue;
    if(FAILED(g_queue->Signal(g_fence,signal))) { g_broken=true; Log("OVERLAY_DISABLED reason=fence_signal"); return; }
    slot.fence=signal;
    ++g_submissions;
    g_drawnPresent=presentCount; g_drawnValid=counted;
    g_statDraws.fetch_add(1,std::memory_order_relaxed);
}

void __stdcall PanelExecute(ID3D12CommandQueue* queue,UINT count,ID3D12CommandList* const* lists) noexcept {
    if(g_needQueue.load(std::memory_order_acquire)) { g_executeCalls.fetch_add(1,std::memory_order_relaxed); RememberQueue(queue); }
    if(g_execute!=nullptr) g_execute(queue,count,lists);
}
void PresentOverlay(IDXGISwapChain* swap,UINT flags) {
    if(!swap || (flags&DXGI_PRESENT_TEST)) return;
    if(!TryAcquireSRWLockExclusive(&g_renderLock)) return;
    ImGuiContext* previous=ImGui::GetCurrentContext();
    try {
        DXGI_SWAP_CHAIN_DESC desc{};
        if(SUCCEEDED(swap->GetDesc(&desc)) && desc.OutputWindow && desc.BufferDesc.Width>=320 && desc.BufferDesc.Height>=200) {
            if(g_window && g_window!=desc.OutputWindow && g_ready) { ImGui::SetCurrentContext(previous); ReleaseSRWLockExclusive(&g_renderLock); return; }
            if(g_observedSwap!=swap) { swap->AddRef(); Release(g_observedSwap); g_observedSwap=swap; }
            if(g_window!=desc.OutputWindow && !Subclass(desc.OutputWindow)) { ImGui::SetCurrentContext(previous); ReleaseSRWLockExclusive(&g_renderLock); return; }
            if(g_ready && g_swap!=swap) { if(WaitIdle()) ReleaseRender(); }
            UpdateHud();
            FindPoiseBars(desc.BufferDesc.Width,desc.BufferDesc.Height);
            // Keep popup liveness current even if the latest worker packet contains
            // a 2-second merge cache entry whose 1.3-second animation has expired.
            if(g_view) {
                g_hudState.popups.clear();
                const U64 now=GetTickCount64();
                for(const auto& popup:g_view->popups) if(now>=popup.lastMs && now-popup.lastMs<=PopupCache::Life(popup) &&
                    (popup.ailment<0 ? g_hud.settings.popups : g_hud.settings.statusPopups)) { g_hudState.popups.push_back({}); break; }
            }
            // 一见到游戏画面就初始化（和表情轮盘同一时机），不等到第一次要画东西；没东西画时照旧不画
            if(!g_ready && !g_broken && GetTickCount64()-g_lastAttempt>=1000) {
                g_lastAttempt=GetTickCount64();
                if(!InitializeRender(swap)) {
                    if(WaitIdle()) ReleaseRender();
                    else { g_broken=true; Log("OVERLAY_DISABLED reason=initialization_gpu_busy resources_retained=1"); }
                }
            }
            if(g_hud.NeedsDraw(g_hudState)) { if(g_ready && g_swap==swap) RenderFrame(); }
            else ++g_idlePresents;
        }
    } catch(...) {
        g_broken=true; g_hud.CloseAll(); SetOwned(false);
        Log("OVERLAY_DISABLED reason=cpp_exception");
    }
    ImGui::SetCurrentContext(previous);
    ReleaseSRWLockExclusive(&g_renderLock);
}

bool RefreshSwapPresentHooks(IDXGISwapChain* swap) noexcept;
// 同一帧可能经两条路径进来（重挂后旧跳转又被别的覆盖层的跳板带上）：只有最外层画，里层直接放行。
thread_local int t_presentDepth=0;
template<std::size_t Path> HRESULT __stdcall PanelPresent(IDXGISwapChain* swap,UINT interval,UINT flags) noexcept {
    const auto original=g_presentPaths[Path].original.load(std::memory_order_acquire);
    if(t_presentDepth>0) return original!=nullptr?original(swap,interval,flags):E_FAIL;
    ++t_presentDepth;
    ++g_presentCalls;
    const U64 t0=ClockTicks();
    PresentOverlay(swap,flags);
    g_cpuTicks.fetch_add(ClockTicks()-t0,std::memory_order_relaxed);
    const HRESULT result=original!=nullptr?original(swap,interval,flags):E_FAIL;
    --t_presentDepth;
    return result;
}
template<std::size_t Path> HRESULT __stdcall PanelPresent1(IDXGISwapChain1* swap,UINT interval,UINT flags,const DXGI_PRESENT_PARAMETERS* parameters) noexcept {
    const auto original=g_present1Paths[Path].original.load(std::memory_order_acquire);
    if(t_presentDepth>0) return original!=nullptr?original(swap,interval,flags,parameters):E_FAIL;
    ++t_presentDepth;
    ++g_presentCalls;
    const U64 t0=ClockTicks();
    PresentOverlay(swap,flags);
    g_cpuTicks.fetch_add(ClockTicks()-t0,std::memory_order_relaxed);
    const HRESULT result=original!=nullptr?original(swap,interval,flags,parameters):E_FAIL;
    --t_presentDepth;
    return result;
}
bool HookBytes(const void* address,void* output,std::size_t bytes) noexcept {
    __try { std::memcpy(output,address,bytes); return true; } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool ExecutableAddress(const void* address) noexcept {
    MEMORY_BASIC_INFORMATION info{};
    if(VirtualQuery(address,&info,sizeof(info))!=sizeof(info) || info.State!=MEM_COMMIT || (info.Protect&(PAGE_GUARD|PAGE_NOACCESS))) return false;
    const DWORD p=info.Protect&0xFF;
    return p==PAGE_EXECUTE || p==PAGE_EXECUTE_READ || p==PAGE_EXECUTE_READWRITE || p==PAGE_EXECUTE_WRITECOPY;
}
// 我们的覆盖层 DLL（表情、换装、伤害统计、永夜）会在同一秒里挂同样的系统入口，各用各的 MinHook。
// MinHook 建钩子时复制入口、启用时才写跳转：两个 DLL 同时做，都返回 MH_OK，但先写的跳转被覆盖，
// 那个钩子再也不会被调用（例如永夜一直没见到 ExecuteCommandLists，永夜界面打不开）。
// 所以几个 DLL 都在这个进程级互斥量里装钩子；等待 0 表示只试一次。
struct HookInstallLock {
    HANDLE held=nullptr;
    explicit HookInstallLock(DWORD waitMs=3000) noexcept {
        static const HANDLE shared=CreateMutexW(nullptr,FALSE,(L"Local\\EldenNR-HookInstall-"+std::to_wstring(GetCurrentProcessId())).c_str());
        const DWORD wait=shared!=nullptr?WaitForSingleObject(shared,waitMs):WAIT_FAILED;
        if(wait==WAIT_OBJECT_0 || wait==WAIT_ABANDONED) held=shared;
    }
    ~HookInstallLock() { if(held!=nullptr) ReleaseMutex(held); }
    HookInstallLock(const HookInstallLock&)=delete;
    HookInstallLock& operator=(const HookInstallLock&)=delete;
};
// 已有覆盖层（Steam、RTSS 等）的无条件跳转链保留不动，接在链尾真正的函数上。
template<class Function,std::size_t Count>
void* PresentChainEntry(void* source,const std::array<PresentPath<Function>,Count>& paths) noexcept {
    // 每个挂钩的覆盖层在链上占两跳（被改的入口＋中继）；Steam、RTSS、永夜、表情、伤害统计、换装都在时早就超过 8 跳。
    std::array<void*,32> seen{}; void* current=source;
    for(std::size_t depth=0;depth<seen.size();++depth) {
        if(!ExecutableAddress(current)) return nullptr;
        std::array<unsigned char,8> bytes{};
        if(!HookBytes(current,bytes.data(),bytes.size())) return nullptr;
        for(const auto& path:paths) if(path.target.load(std::memory_order_acquire)==current && path.patch==bytes) return current;
        for(std::size_t i=0;i<depth;++i) if(seen[i]==current) return nullptr;
        seen[depth]=current;
        const auto address=reinterpret_cast<std::uintptr_t>(current);
        if(bytes[0]==0xE9) { std::int32_t displacement=0; std::memcpy(&displacement,bytes.data()+1,4); current=reinterpret_cast<void*>(address+5+static_cast<std::intptr_t>(displacement)); }
        else if(bytes[0]==0xEB) { current=reinterpret_cast<void*>(address+2+static_cast<std::intptr_t>(static_cast<std::int8_t>(bytes[1]))); }
        else if(bytes[0]==0xFF && bytes[1]==0x25) {
            std::int32_t displacement=0; std::memcpy(&displacement,bytes.data()+2,4);
            const auto cell=reinterpret_cast<const void*>(address+6+static_cast<std::intptr_t>(displacement));
            if(!HookBytes(cell,&current,sizeof(current))) return nullptr;
        } else return current;
    }
    return nullptr;
}
template<class Function,std::size_t Count>
bool InstallPresentPath(void* source,std::array<PresentPath<Function>,Count>& paths,const std::array<Function,Count>& detours,const char* name) noexcept {
    HookInstallLock installLock;
    AcquireSRWLockExclusive(&g_presentHookLock);
    void* target=PresentChainEntry(source,paths);
    if(target==nullptr) {
        ReleaseSRWLockExclusive(&g_presentHookLock);
        static std::atomic<bool> logged{false};
        if(!logged.exchange(true)) Log("OVERLAY_PRESENT_CHAIN_UNWALKABLE entry=%s source=%p",name,source);
        return false;
    }
    PresentPath<Function>* free=nullptr; std::size_t index=0;
    for(std::size_t i=0;i<Count;++i) {
        if(paths[i].target.load()==target) {
            // 链尾还是我们挂过的地方，但跳转被别的覆盖层换回了原样（RTSS 重挂时把换装的跳转盖掉，
            // 换装从此收不到 Present）。字节确实是原样才用同一个 MinHook 钩子关了再开，重新写跳转。
            std::array<unsigned char,8> now{};
            bool alive=HookBytes(target,now.data(),now.size()) && now==paths[i].patch;
            if(!alive && now==paths[i].pristine) {
                (void)MH_DisableHook(target);
                const MH_STATUS enabled=MH_EnableHook(target);
                alive=enabled==MH_OK && HookBytes(target,now.data(),now.size()) && now==paths[i].patch;
                Log("OVERLAY_PRESENT_PATH_REARMED entry=%s path=%zu target=%p ok=%u",name,i,target,alive);
            }
            ReleaseSRWLockExclusive(&g_presentHookLock);
            return alive;
        }
        if(free==nullptr && paths[i].target.load()==nullptr) { free=&paths[i]; index=i; }
    }
    bool okay=false;
    if(free!=nullptr) {
        void* original=nullptr;
        if(MH_CreateHook(target,reinterpret_cast<void*>(detours[index]),&original)==MH_OK && HookBytes(target,free->pristine.data(),free->pristine.size())) {
            free->original.store(reinterpret_cast<Function>(original),std::memory_order_release);
            const auto enabled=MH_EnableHook(target);
            okay=enabled==MH_OK || enabled==MH_ERROR_ENABLED;
            if(okay) { okay=HookBytes(target,free->patch.data(),free->patch.size()); if(okay) free->target.store(target,std::memory_order_release); }
            if(!okay) { (void)MH_RemoveHook(target); free->original.store(nullptr); }
        }
    }
    ReleaseSRWLockExclusive(&g_presentHookLock);
    Log("%s entry=%s path=%zu source=%p target=%p",okay?"OVERLAY_PRESENT_PATH":"OVERLAY_PRESENT_PATH_FAILED",name,index,source,target);
    return okay;
}
bool RefreshPresentEntries() noexcept {
    static const std::array<PresentFn,8> present={PanelPresent<0>,PanelPresent<1>,PanelPresent<2>,PanelPresent<3>,PanelPresent<4>,PanelPresent<5>,PanelPresent<6>,PanelPresent<7>};
    static const std::array<Present1Fn,8> present1={PanelPresent1<0>,PanelPresent1<1>,PanelPresent1<2>,PanelPresent1<3>,PanelPresent1<4>,PanelPresent1<5>,PanelPresent1<6>,PanelPresent1<7>};
    void* const entry=g_presentEntry.load(std::memory_order_acquire);
    void* const entry1=g_present1Entry.load(std::memory_order_acquire);
    const bool base=entry!=nullptr && InstallPresentPath(entry,g_presentPaths,present,"Present");
    const bool extended=entry1==nullptr || InstallPresentPath(entry1,g_present1Paths,present1,"Present1");
    return base && extended;
}
bool RefreshSwapPresentHooks(IDXGISwapChain* swap) noexcept {
    const auto table=*reinterpret_cast<void***>(swap);
    g_presentEntry.store(table[8],std::memory_order_release);
    IDXGISwapChain1* one=nullptr;
    if(SUCCEEDED(swap->QueryInterface(IID_PPV_ARGS(&one)))) {
        g_present1Entry.store((*reinterpret_cast<void***>(one))[22],std::memory_order_release);
        Release(one);
    }
    return RefreshPresentEntries();
}
HRESULT __stdcall PanelResize(IDXGISwapChain* swap,UINT count,UINT width,UINT height,DXGI_FORMAT format,UINT flags) noexcept {
    AcquireSRWLockExclusive(&g_renderLock);
    if(g_swap==swap) {
        if(!WaitIdle()) { ReleaseSRWLockExclusive(&g_renderLock); Log("OVERLAY_RESIZE_DEFERRED reason=gpu_busy"); return DXGI_ERROR_WAS_STILL_DRAWING; }
        ReleaseRender();
    }
    const HRESULT result=g_resize!=nullptr?g_resize(swap,count,width,height,format,flags):E_FAIL;
    ReleaseSRWLockExclusive(&g_renderLock);
    Log("OVERLAY_RESIZE result=0x%08lX width=%u height=%u",static_cast<unsigned long>(result),width,height);
    return result;
}

bool Hook(void* target,void* detour,void** original,const char* name) {
    if(target==nullptr) { Log("INPUT_HOOK name=%s installed=0 reason=missing",name); return false; }
    HookInstallLock lock;
    MH_STATUS s=MH_CreateHook(target,detour,original);
    if(s==MH_OK) s=MH_EnableHook(target);
    if(s!=MH_OK && s!=MH_ERROR_ENABLED) { if(s!=MH_ERROR_ALREADY_CREATED) (void)MH_RemoveHook(target); Log("INPUT_HOOK name=%s installed=0 status=%d",name,int(s)); return false; }
    return true;
}
void InstallInputHooks() {
    int ok=0;
    IDirectInput8W* di=nullptr;
    if(SUCCEEDED(DirectInput8Create(GetModuleHandleW(nullptr),DIRECTINPUT_VERSION,IID_IDirectInput8W,reinterpret_cast<void**>(&di),nullptr))) {
        IDirectInputDevice8W* kb=nullptr;
        if(SUCCEEDED(di->CreateDevice(GUID_SysKeyboard,&kb,nullptr))) {
            void** v=*reinterpret_cast<void***>(kb);
            ok+=Hook(v[9],reinterpret_cast<void*>(hkDIGetState),reinterpret_cast<void**>(&oDIGetState),"IDirectInputDevice8::GetDeviceState");
            ok+=Hook(v[10],reinterpret_cast<void*>(hkDIGetData),reinterpret_cast<void**>(&oDIGetData),"IDirectInputDevice8::GetDeviceData");
            kb->Release();
        }
        di->Release();
    }
    HMODULE u32=GetModuleHandleW(L"user32.dll");
    ok+=Hook(reinterpret_cast<void*>(GetProcAddress(u32,"GetKeyboardState")),reinterpret_cast<void*>(hkGetKeyboardState),reinterpret_cast<void**>(&oGetKeyboardState),"GetKeyboardState");
    ok+=Hook(reinterpret_cast<void*>(GetProcAddress(u32,"GetAsyncKeyState")),reinterpret_cast<void*>(hkGetAsyncKeyState),reinterpret_cast<void**>(&oGetAsyncKeyState),"GetAsyncKeyState");
    ok+=Hook(reinterpret_cast<void*>(GetProcAddress(u32,"GetKeyState")),reinterpret_cast<void*>(hkGetKeyState),reinterpret_cast<void**>(&oGetKeyState),"GetKeyState");
    ok+=Hook(reinterpret_cast<void*>(GetProcAddress(u32,"GetRawInputData")),reinterpret_cast<void*>(hkGetRawInputData),reinterpret_cast<void**>(&oGetRawInputData),"GetRawInputData");
    ok+=Hook(reinterpret_cast<void*>(GetProcAddress(u32,"GetRawInputBuffer")),reinterpret_cast<void*>(hkGetRawInputBuffer),reinterpret_cast<void**>(&oGetRawInputBuffer),"GetRawInputBuffer");
    ok+=Hook(reinterpret_cast<void*>(GetProcAddress(u32,"SetCursorPos")),reinterpret_cast<void*>(hkSetCursorPos),reinterpret_cast<void**>(&oSetCursorPos),"SetCursorPos");
    ok+=Hook(reinterpret_cast<void*>(GetProcAddress(u32,"ClipCursor")),reinterpret_cast<void*>(hkClipCursor),reinterpret_cast<void**>(&oClipCursor),"ClipCursor");
    ok+=Hook(reinterpret_cast<void*>(GetProcAddress(u32,"GetCursorPos")),reinterpret_cast<void*>(hkGetCursorPos),reinterpret_cast<void**>(&oGetCursorPos),"GetCursorPos");
    // Win11 的 GetPhysicalCursorPos 与 GetCursorPos 是同一入口；再挂一次会 ALREADY_CREATED，失败分支还会把前一个钩子拆掉。
    void* physical=reinterpret_cast<void*>(GetProcAddress(u32,"GetPhysicalCursorPos"));
    if(physical && physical==reinterpret_cast<void*>(GetProcAddress(u32,"GetCursorPos"))) { Log("INPUT_HOOK name=GetPhysicalCursorPos shared_with=GetCursorPos"); ++ok; }
    else ok+=Hook(physical,reinterpret_cast<void*>(hkGetPhysicalCursorPos),reinterpret_cast<void**>(&oGetPhysicalCursorPos),"GetPhysicalCursorPos");
    Log("INPUT_HOOKS installed=%d keyboard_mouse_only=1",ok);
}

// RTSS 7.3.4 及更早版本把“最后创建的交换链”的队列存成裸指针，几秒后用它建 D3D11On12 OSD 设备。
// 探测交换链若用私有队列、用完就释放，这个指针悬空，RTSS 随后在 d3d11.dll 里闪退。
// 所以探测交换链改用游戏自己的队列：持续提交满 1 秒的直接队列（游戏启动时建了又丢的队列不算）。
ID3D12CommandQueue* WaitForGameQueue(DWORD waitMs) noexcept {
    std::array<ID3D12CommandQueue*,16> tracked{};
    std::array<UINT64,16> since{};
    const UINT64 start=GetTickCount64();
    for(;;) {
        const UINT64 now=GetTickCount64();
        ID3D12CommandQueue* pick=nullptr;
        AcquireSRWLockShared(&g_queueLock);
        for(std::size_t i=0;i<g_queueCandidates.size();++i) {
            const auto& entry=g_queueCandidates[i];
            if(entry.queue==nullptr || entry.seen+250<now) { tracked[i]=nullptr; continue; }
            if(tracked[i]!=entry.queue) { tracked[i]=entry.queue; since[i]=now; }
            if(pick==nullptr && now-since[i]>=1000) { pick=entry.queue; pick->AddRef(); }
        }
        ReleaseSRWLockShared(&g_queueLock);
        if(pick!=nullptr || now-start>=waitMs) return pick;
        Sleep(50);
    }
}
bool InstallDx12Hooks() {
    const wchar_t* className=L"EldenNR_DamageMeter_DX12_Probe";
    WNDCLASSEXW wc{}; wc.cbSize=sizeof(wc); wc.lpfnWndProc=DefWindowProcW; wc.hInstance=g_module; wc.lpszClassName=className;
    if(RegisterClassExW(&wc)==0 && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return false;
    HWND window=CreateWindowExW(0,className,L"",WS_OVERLAPPEDWINDOW,0,0,64,64,nullptr,nullptr,g_module,nullptr);
    IDXGIFactory4* factory=nullptr; ID3D12Device* device=nullptr; ID3D12CommandQueue* queue=nullptr; IDXGISwapChain1* swap=nullptr;
    bool okay=false;
    if(window!=nullptr && SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)))) {
        D3D12_COMMAND_QUEUE_DESC q{}; q.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;
        if(SUCCEEDED(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue))) &&
           Hook((*reinterpret_cast<void***>(queue))[10],reinterpret_cast<void*>(PanelExecute),reinterpret_cast<void**>(&g_execute),"ExecuteCommandLists")) {
            const UINT64 waitStart=GetTickCount64();
            ID3D12CommandQueue* game=WaitForGameQueue(g_probeQueueWaitMs);
            // 等不到游戏队列：私有队列和设备留着不放。
            if(game==nullptr) { queue->AddRef(); device->AddRef(); g_probeDevice=device; }
            g_probeQueue=game!=nullptr?game:queue;
            Log("OVERLAY_PROBE_QUEUE source=%s queue=%p wait_ms=%llu",game!=nullptr?"game":"private_kept",static_cast<void*>(g_probeQueue),GetTickCount64()-waitStart);
            DXGI_SWAP_CHAIN_DESC1 d{};
            d.Width=64; d.Height=64; d.Format=DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc.Count=1;
            d.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT; d.BufferCount=2; d.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
            // Composition first: the same dxgi swapchain class (identical Present/Present1/ResizeBuffers entries) without going
            // through the overlays' CreateSwapChainForHwnd hooks. NVIDIA Smooth Motion's ForHwnd hook
            // kept a jump to an older overlay hook's freed stub, so the probe crashed every launch ~10 s in. Window path = fallback.
            HRESULT made=factory->CreateSwapChainForComposition(g_probeQueue,&d,nullptr,&swap);
            const bool composed=SUCCEEDED(made);
            if(!composed) { swap=nullptr; made=factory->CreateSwapChainForHwnd(g_probeQueue,window,&d,nullptr,nullptr,&swap); }
            Log("OVERLAY_PROBE_SWAPCHAIN kind=%s hr=0x%08lX",composed?"composition":"hwnd",static_cast<unsigned long>(made));
            if(SUCCEEDED(made) && swap!=nullptr) {
                // 让已有图形覆盖层先装好自己的入口，再接在它们的跳转之后。
                (void)swap->Present(0,0);
                auto** sv=*reinterpret_cast<void***>(swap);
                // Present 最后装：初始化不会和未完成的跳板竞争。
                okay=Hook(sv[13],reinterpret_cast<void*>(PanelResize),reinterpret_cast<void**>(&g_resize),"ResizeBuffers") &&
                     RefreshSwapPresentHooks(swap);
            }
        }
    }
    Release(swap); Release(queue); Release(device); Release(factory);
    if(window!=nullptr) DestroyWindow(window);
    UnregisterClassW(className,g_module);
    return okay;
}
BOOL CALLBACK FindGameWindow(HWND h,LPARAM out) {
    DWORD pid=0; GetWindowThreadProcessId(h,&pid);
    RECT rc{};
    if(pid==GetCurrentProcessId() && IsWindowVisible(h) && GetClientRect(h,&rc) && rc.right>=320 && rc.bottom>=200) { *reinterpret_cast<bool*>(out)=true; return FALSE; }
    return TRUE;
}
DWORD WINAPI OverlayWorker(void*) {
    // 等游戏窗口出现并稳定后再装图形钩子，避开启动时与 Steam/RTSS 覆盖层抢装 Present。
    const ULONGLONG start=GetTickCount64();
    // The explicit offline host uses a private desktop: EnumWindows on a newly
    // created worker thread is not a reliable window-discovery signal there.
    // It supplies its own swapchain and never installs any game hooks.
    while(!gSelfTest) {
        bool found=false;
        EnumWindows(FindGameWindow,reinterpret_cast<LPARAM>(&found));
        if(found || GetTickCount64()-start>120000) break;
        Sleep(250);
    }
    if(!gSelfTest) Sleep(3000);
    QueryPerformanceFrequency(&g_freq);
    g_frequency.store(static_cast<U64>(g_freq.QuadPart),std::memory_order_release);
    QueryPerformanceCounter(&g_last);
    const std::wstring directory=gDir;
    if(!dm::ReadPngRgba((directory+L"assets\\ui\\dm_ui.png").c_str(),g_atlasPixels,g_atlasW,g_atlasH) ||
       !store::Read(directory+L"assets\\fonts\\NotoSerifSC-Regular.ttf",g_bodyBytes,16*1024*1024) ||
       !store::Read(directory+L"assets\\fonts\\NotoSerifSC-Semibold.ttf",g_boldBytes,16*1024*1024) ||
       !store::Read(directory+L"assets\\fonts\\Cinzel-Bold.ttf",g_numberBytes,4*1024*1024)) {
        Log("OVERLAY_DISABLED reason=missing_or_invalid_assets"); return 0;
    }
    if(!store::Read(directory+L"assets\\fonts\\NotoSerifSC-Regular-i18n.ttf",g_bodyMore,8*1024*1024)) g_bodyMore.clear();
    if(!store::Read(directory+L"assets\\fonts\\NotoSerifSC-Semibold-i18n.ttf",g_boldMore,8*1024*1024)) g_boldMore.clear();
    g_hudState.popups.reserve(12);
    Log("ASSETS_CPU_READY worker_loaded=1 atlas=%ux%u fonts=3",g_atlasW,g_atlasH);
    const MH_STATUS init=MH_Initialize();
    if(init!=MH_OK && init!=MH_ERROR_ALREADY_INITIALIZED) { Log("OVERLAY_FAILED reason=minhook status=%d",int(init)); return 0; }
    InstallInputHooks();
    if(!InstallDx12Hooks()) Log("OVERLAY_FAILED reason=dx12_hooks");
    else Log("OVERLAY_HOOKS_READY wait_ms=%llu",GetTickCount64()-start);
    return 0;
}
}

void SettleOwner(int on) noexcept { g_settleOwner.store(on != 0); }
int SettleTable(int op) noexcept {
    // 与 Present / Resize 共用锁，不在另一 DLL 的绘制回调里等待。输入和实际绘制仍由下一帧处理。
    if(!TryAcquireSRWLockExclusive(&g_renderLock)) return -1;
    int result=-1;
    if(g_ready && !g_broken && g_view) {
        g_hud.SetSettleOwner(g_settleOwner.load());
        std::uint32_t serial=0;
        if(g_view->current) {
            if(!g_view->current->fights.empty() || (g_view->fighting && !g_view->fight.rows.empty()))
                serial=g_view->current->serial;
        } else if(g_view->runs && !g_view->runs->empty()) serial=g_view->runs->back().serial;
        result=g_hud.Table(op,serial);
    }
    ReleaseSRWLockExclusive(&g_renderLock);
    return result;
}
void StartOverlay(HMODULE module,const ui::Settings& settings) {
    g_module=module; g_hud.settings=settings;
    if(HANDLE thread=CreateThread(nullptr,0,OverlayWorker,nullptr,0,nullptr)) CloseHandle(thread);
    else Log("OVERLAY_FAILED reason=worker_thread error=%lu",GetLastError());
}
void TakeOverlayStats(OverlayStats& out) noexcept {
    out.draws=g_statDraws.exchange(0); out.repeats=g_statRepeat.exchange(0); out.busy=g_statBusy.exchange(0);
    const auto frequency=g_frequency.load(std::memory_order_acquire);
    const auto us=[&](U64 ticks) { return frequency?ticks*1000000/frequency:0; };
    out.cpuMicros=us(g_cpuTicks.exchange(0)); out.uiMicros=us(g_uiTicks.exchange(0)); out.uiMaxMicros=us(g_uiMaxTicks.exchange(0));
    out.textureUploads=static_cast<U64>(ImGui_ImplDX12_TakeRecordedTextureUpdates());
    int stockOps=0; long long stockWait=0; ImGui_ImplDX12_TakeStockTextureStats(&stockOps,&stockWait);
    out.textureStock=static_cast<U64>(stockOps); out.textureWaitMicros=us(static_cast<U64>(stockWait)); out.bakedFonts=g_bakedMax.exchange(0);
}
// 每秒调一次。连续 2 秒一次 Present 都没收到，才从 dxgi 入口重走一遍 Present 链，接到新的链尾。
// 入口在装钩子时记下，不依赖 Present 里看到的交换链（被绕过之后就再也看不到了）。
// 还在收到时不动链：RTSS 重挂时入口会短暂换回原样，这时去挂会挂成两份。
void OverlayTick() noexcept {
    static U64 seen=0; static int quiet=0;
    const U64 calls=g_presentCalls.load(std::memory_order_relaxed);
    quiet=calls==seen?quiet+1:0;
    seen=calls;
    if(quiet>=2) (void)RefreshPresentEntries();
}
void OfflineOverlayAction(int action) noexcept { if(gSelfTest && action>=0) g_offlineAction.store(action,std::memory_order_release); }
unsigned OfflineUiState() noexcept {
    if(!gSelfTest || !TryAcquireSRWLockShared(&g_renderLock)) return 0;
    const unsigned state=(g_hud.SettingsOpen()?1U:0U)|(g_hud.Browsing()?2U:0U)|(g_hud.WantsInput()?4U:0U)|(g_owned.load()?8U:0U);
    ReleaseSRWLockShared(&g_renderLock); return state;
}
}
