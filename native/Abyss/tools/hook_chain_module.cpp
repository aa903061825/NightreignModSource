// Offline-only DLL. Includes the PRODUCTION hook implementations verbatim;
// its renamed DllMain is never invoked. No game probing, system hooks, input,
// native plugin initializers, save writes, or network calls are started.
#define ABYSS_OFFLINE_GRAPHICS_FIXTURE 1
#define DllMain AbyssUnusedProductionDllMain
#include "../src/dll_main.cpp"
#undef DllMain
#include "hook_chain_test.h"
#include "imgui_impl_dx12.h"

static unsigned long long hits[kHookTestCount]{};
static HRESULT STDMETHODCALLTYPE tPresent(IDXGISwapChain3* s,UINT a,UINT b){++hits[0];
#ifdef ABYSS_TEST_LEGACY
 return oPresent(s,a,b);
#else
 return hkPresent(s,a,b);
#endif
}
static HRESULT STDMETHODCALLTYPE tResize(IDXGISwapChain3* s,UINT a,UINT b,UINT c,DXGI_FORMAT d,UINT e){++hits[1];
#ifdef ABYSS_TEST_LEGACY
 return oResizeBuffers(s,a,b,c,d,e);
#else
 return hkResizeBuffers(s,a,b,c,d,e);
#endif
}
static void STDMETHODCALLTYPE tExecute(ID3D12CommandQueue* q,UINT n,ID3D12CommandList*const* p){++hits[2];
 ecl_probe::Forward<0>(q,n,p);
}
static DWORD WINAPI tXInput(DWORD n,XINPUT_STATE* s){++hits[3];
#ifdef ABYSS_TEST_LEGACY
 return oXGetState(n,s);
#else
 return hkXGetState(n,s);
#endif
}
static HRESULT STDMETHODCALLTYPE tDIState(IDirectInputDevice8W* d,DWORD n,void* p){++hits[4];
#ifdef ABYSS_TEST_LEGACY
 return oDIGetState(d,n,p);
#else
 return hkDIGetState(d,n,p);
#endif
}
static HRESULT STDMETHODCALLTYPE tDIData(IDirectInputDevice8W* d,DWORD n,LPDIDEVICEOBJECTDATA p,LPDWORD count,DWORD fl){++hits[5];
#ifdef ABYSS_TEST_LEGACY
 return oDIGetData(d,n,p,count,fl);
#else
 return hkDIGetData(d,n,p,count,fl);
#endif
}
static BOOL WINAPI tKeyboard(PBYTE p){++hits[6];
#ifdef ABYSS_TEST_LEGACY
 return oGetKeyboardState(p);
#else
 return hkGetKeyboardState(p);
#endif
}
static DWORD WINAPI tXInputEx(DWORD n,XINPUT_STATE* s){++hits[7];
#ifdef ABYSS_TEST_LEGACY
 return oXGetStateEx(n,s);
#else
 return hkXGetStateEx(n,s);
#endif
}
static LRESULT CALLBACK tWindow(HWND h,UINT m,WPARAM w,LPARAM l){++hits[8];
#ifdef ABYSS_TEST_LEGACY
 return CallWindowProcW(gOrigWndProc,h,m,w,l);
#else
 return hkWndProc(h,m,w,l);
#endif
}
extern "C" __declspec(dllexport) bool InstallOfflineHooks(HookTestTargets* t){
 if(!t || MH_Initialize()!=MH_OK)return false;
 void* detours[]={reinterpret_cast<void*>(tPresent),reinterpret_cast<void*>(tResize),reinterpret_cast<void*>(tExecute),reinterpret_cast<void*>(tXInput),reinterpret_cast<void*>(tDIState),reinterpret_cast<void*>(tDIData),reinterpret_cast<void*>(tKeyboard),reinterpret_cast<void*>(tXInputEx)};
 void** originals[]={reinterpret_cast<void**>(&oPresent),reinterpret_cast<void**>(&oResizeBuffers),nullptr,reinterpret_cast<void**>(&oXGetState),reinterpret_cast<void**>(&oDIGetState),reinterpret_cast<void**>(&oDIGetData),reinterpret_cast<void**>(&oGetKeyboardState),reinterpret_cast<void**>(&oXGetStateEx)};
 for(int i=0;i<8;++i){
  if(i==2){
   // The harness has its own synthetic dispatch slot. Exercise the production
   // forwarder in both load orders without patching any Execute code.
   ecl_probe::original[0].store(reinterpret_cast<ecl_probe::Execute>(t->functions[i]));
   t->functions[i]=detours[i];
  }else if(!Hook(t->functions[i],detours[i],originals[i],kHookTestNames[i]))return false;
 }
 gOrigWndProc=t->previousWindow;
 return gOrigWndProc!=nullptr;
}
extern "C" __declspec(dllexport) void SetOfflineInputMode(int mode){
#ifndef ABYSS_TEST_LEGACY
 gUiVisible=mode==1;gSortieFocused=mode==2;gUiHandoff=mode==5;
 // 3: an invalid long deadline; 6: own release debounce; 7: expired.
 const auto now=GetTickCount64();
 gBlockUntil=mode==3?now+60000:mode==6?now+300:mode==7?now-1:0;
#endif
}
extern "C" __declspec(dllexport) WNDPROC OfflineWindowProc(){return tWindow;}
extern "C" __declspec(dllexport) unsigned long long OfflineHookHits(int index){return index>=0&&index<kHookTestCount?hits[index]:0;}
extern "C" __declspec(dllexport) bool InstallOfflineGraphics(const wchar_t* directory,bool defer){
 if(!directory||MH_Initialize()!=MH_OK)return false;
 gDir=directory;gProgressIni=gDir+L"\\fixture-progress.ini";
 gLog=_wfsopen((gDir+L"\\present-fixture.log").c_str(),L"w",_SH_DENYNO);
 InstallFactoryHook();if(!defer)InstallGraphicsHooks();return defer||oPresent;
}
extern "C" __declspec(dllexport) void FinishOfflineGraphics(){InstallGraphicsHooks();}
extern "C" __declspec(dllexport) bool OfflineCapturedQueueEquals(ID3D12CommandQueue* expected){
 return gQueue==expected;
}
extern "C" __declspec(dllexport) bool OfflineResolveQueue(IDXGISwapChain3* swap,ID3D12CommandQueue* expected){
 ID3D12Device* device=nullptr;
 if(!swap||FAILED(swap->GetDevice(IID_PPV_ARGS(&device))))return false;
 auto* q=ecl_probe::RenderQueue(swap,device,QueueLog);
 device->Release();
 if(!q)return false;
 bool same=q==expected;q->Release();return same;
}
extern "C" __declspec(dllexport) unsigned long long OfflineRenderFrames(){return gFrameNo;}
extern "C" __declspec(dllexport) int OfflineRenderStage(){return gFrameStage.load();}
extern "C" __declspec(dllexport) bool OpenOfflineOath(){
 if(!gCore.ready)return false;
 gCore.ui.Open();gCore.ui.DebugSkipIntro();return true;
}
extern "C" __declspec(dllexport) bool OfflineCheckRemovedFence(){return WaitGpu();}
extern "C" __declspec(dllexport) unsigned long long OfflineDrawSubmissions(){return gFenceVal;}
extern "C" __declspec(dllexport) unsigned OfflinePresentDepth(){return 0; /* Legacy path has no route dispatcher. */}
BOOL APIENTRY DllMain(HMODULE module,DWORD reason,LPVOID){
 if(reason==DLL_PROCESS_ATTACH){gSelf=module;DisableThreadLibraryCalls(module);}
 // No InitThread; test-process lifetime owns its trampolines.
 return TRUE;
}

extern "C" __declspec(dllexport) bool OpenOfflineSortie(){
 if(!gCore.ready)return false;gOfflineSortieEnabled=true;gOfflineSortieState={};
 gOfflineSortieState.visible=true;gOfflineSortieState.nighterReady=true;gOfflineSortieState.deepNightConfirmed=true;
 gOfflineSortieState.nativeCount=19;gOfflineSortieState.visibleRows=9;gOfflineSortieState.nativeSel=0;
 return true;
}
// Explicit rendering integration fixture: exercises the unchanged production body
// without claiming that a third-party-overwritten inline entry is still installed.
extern "C" __declspec(dllexport) void RenderOfflineDirectFrame(IDXGISwapChain3* swap,ID3D12CommandQueue* queue){
 if (!ecl_probe::layout.offset) ecl_probe::Learn(swap,queue,QueueLog);
 OnPresent(swap);
}
extern "C" __declspec(dllexport) bool OfflineFixedFontAtlas(){return gCore.FixedFontAtlas();}
extern "C" __declspec(dllexport) unsigned OfflineBackendFrameSlot(){return ImGui_ImplDX12_GetFrameSlot();}
extern "C" __declspec(dllexport) unsigned long long OfflineBusyFrameSkips(){return OverlayCost::sampledBusySkips;}
extern "C" __declspec(dllexport) bool OfflineOverlayTiming(double* values,unsigned count){
 if(!values||count<10)return false;
 values[0]=OverlayCost::lastTotal;values[1]=OverlayCost::lastStages.uiBuildMs;values[2]=OverlayCost::lastStages.recordMs;
 values[3]=OverlayCost::lastStages.fenceWaitMs;values[4]=OverlayCost::lastStages.uploadMs;
 values[5]=OverlayCost::sampledWorst;values[6]=OverlayCost::sampledUiWorst;values[7]=OverlayCost::sampledRecordWorst;
 values[8]=OverlayCost::sampledFenceWorst;values[9]=double(OverlayCost::sampledFrames);return true;
}
