// Two-process/offline load-order regression. Only locally-built test DLLs are
// loaded; this is not a claim that arbitrary game plugin initializers ran.
#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <dinput.h>
#include <xinput.h>
#include <array>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <cstring>
#include "hook_chain_test.h"
static volatile LONG64 nativeHits[kHookTestCount]{};
static bool failure=false;
static UINT lastExecuteCount=0;
static ID3D12CommandList*const* lastExecuteLists=nullptr;
static constexpr HRESULT kPresentReturn=HRESULT(0x1234),kResizeReturn=HRESULT(0x2345);
static void Check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
extern "C" __declspec(noinline) HRESULT STDMETHODCALLTYPE NativePresent(IDXGISwapChain3*,UINT sync,UINT flags){InterlockedIncrement64(&nativeHits[0]);return kPresentReturn+sync+(flags==DXGI_PRESENT_TEST?0:1);}
extern "C" __declspec(noinline) HRESULT STDMETHODCALLTYPE NativeResize(IDXGISwapChain3*,UINT count,UINT width,UINT height,DXGI_FORMAT,UINT flags){InterlockedIncrement64(&nativeHits[1]);return kResizeReturn+count+width+height+flags;}
extern "C" __declspec(noinline) void STDMETHODCALLTYPE NativeExecute(ID3D12CommandQueue*,UINT n,ID3D12CommandList*const* lists){InterlockedIncrement64(&nativeHits[2]);lastExecuteCount=n;lastExecuteLists=lists;}
static DWORD FillXInput(XINPUT_STATE* state){if(failure)return ERROR_DEVICE_NOT_CONNECTED;std::memset(state,0,sizeof *state);state->dwPacketNumber=88;state->Gamepad.wButtons=0x1111;state->Gamepad.bLeftTrigger=75;state->Gamepad.sThumbLX=1234;return ERROR_SUCCESS;}
extern "C" __declspec(noinline) DWORD WINAPI NativeXInput(DWORD index,XINPUT_STATE* state){InterlockedIncrement64(&nativeHits[3]);return index==0?FillXInput(state):ERROR_BAD_ARGUMENTS;}
extern "C" __declspec(noinline) HRESULT STDMETHODCALLTYPE NativeDIState(IDirectInputDevice8W*,DWORD n,void* out){InterlockedIncrement64(&nativeHits[4]);if(failure)return E_FAIL;std::memset(out,0x5A,n);return S_OK;}
extern "C" __declspec(noinline) HRESULT STDMETHODCALLTYPE NativeDIData(IDirectInputDevice8W*,DWORD size,LPDIDEVICEOBJECTDATA out,LPDWORD count,DWORD){InterlockedIncrement64(&nativeHits[5]);if(failure)return E_FAIL;if(out&&*count>=2&&size==sizeof *out){out[0]={7,123,456,789,0};out[1]={8,124,457,790,0};*count=2;}return S_OK;}
extern "C" __declspec(noinline) BOOL WINAPI NativeKeyboard(PBYTE out){InterlockedIncrement64(&nativeHits[6]);if(failure)return FALSE;std::memset(out,0x81,256);return TRUE;}
extern "C" __declspec(noinline) DWORD WINAPI NativeXInputEx(DWORD index,XINPUT_STATE* state){InterlockedIncrement64(&nativeHits[7]);return index==0?FillXInput(state):ERROR_BAD_ARGUMENTS;}
static LRESULT CALLBACK NativeWindow(HWND,UINT,WPARAM w,LPARAM){InterlockedIncrement64(&nativeHits[8]);return LRESULT(0x5ABC+w);}
struct Module{
 HMODULE handle=nullptr;InstallOfflineFn install=nullptr;SetOfflineModeFn mode=nullptr;GetOfflineWndFn window=nullptr;GetOfflineHitsFn hits=nullptr;
 void Load(const std::filesystem::path& path){
  handle=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);Check(handle!=nullptr,"local test DLL failed to load");
  install=reinterpret_cast<InstallOfflineFn>(GetProcAddress(handle,"InstallOfflineHooks"));mode=reinterpret_cast<SetOfflineModeFn>(GetProcAddress(handle,"SetOfflineInputMode"));window=reinterpret_cast<GetOfflineWndFn>(GetProcAddress(handle,"OfflineWindowProc"));hits=reinterpret_cast<GetOfflineHitsFn>(GetProcAddress(handle,"OfflineHookHits"));Check(install&&mode&&window&&hits,"test exports absent");
 }
};
int wmain(int argc,wchar_t** argv){try{
 Check(argc==2,"usage: AbyssHookChainTests legacy-first|abyss-first");
 const bool legacyFirst=std::wstring(argv[1])==L"legacy-first";
 Check(legacyFirst||std::wstring(argv[1])==L"abyss-first","unknown load order");
 wchar_t exe[MAX_PATH];Check(GetModuleFileNameW(nullptr,exe,MAX_PATH)>0,"cannot locate harness");const auto dir=std::filesystem::path(exe).parent_path();
 HookTestTargets targets{{reinterpret_cast<void*>(NativePresent),reinterpret_cast<void*>(NativeResize),reinterpret_cast<void*>(NativeExecute),reinterpret_cast<void*>(NativeXInput),reinterpret_cast<void*>(NativeDIState),reinterpret_cast<void*>(NativeDIData),reinterpret_cast<void*>(NativeKeyboard),reinterpret_cast<void*>(NativeXInputEx)},NativeWindow};
 Module abyss,legacy;
 Module* first=legacyFirst?&legacy:&abyss;Module* second=legacyFirst?&abyss:&legacy;
 first->Load(dir/(legacyFirst?L"AbyssLegacyHookFixture.dll":L"AbyssProductionHookFixture.dll"));
 Check(first->install(&targets),"first module hook installation failed");targets.previousWindow=first->window();
 second->Load(dir/(legacyFirst?L"AbyssProductionHookFixture.dll":L"AbyssLegacyHookFixture.dll"));
 Check(second->install(&targets),"second module hook installation failed");const auto wnd=second->window();
 ID3D12Device* device=nullptr;ID3D12CommandQueue* queue=nullptr;
 Check(SUCCEEDED(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device))),"local D3D12 device unavailable");
 D3D12_COMMAND_QUEUE_DESC qd{};qd.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;Check(SUCCEEDED(device->CreateCommandQueue(&qd,IID_PPV_ARGS(&queue))),"local command queue unavailable");
 unsigned checks=0,rounds=0;
 bool wasBlocked=false;
 auto check=[&](bool ok,const char* text){Check(ok,text);++checks;};
 for(int round=0;round<10;++round)for(int mode:{0,1,2,3,4,5,6,7,8}){
  abyss.mode(mode);legacy.mode(mode);failure=round%2!=0;const bool blocked=mode==1||mode==2||mode==5||mode==6;
  std::array<unsigned long long,kHookTestCount> beforeNative{},beforeA{},beforeL{};
  for(int i=0;i<kHookTestCount;++i){beforeNative[i]=nativeHits[i];beforeA[i]=abyss.hits(i);beforeL[i]=legacy.hits(i);}
  check(NativePresent(nullptr,3,DXGI_PRESENT_TEST)==kPresentReturn+3,"Present changed original HRESULT/arguments");
  check(NativeResize(nullptr,2,1280,720,DXGI_FORMAT_UNKNOWN,8)==kResizeReturn+2+1280+720+8,"ResizeBuffers changed original HRESULT/arguments");
  ID3D12CommandList* list=nullptr;reinterpret_cast<decltype(&NativeExecute)>(targets.functions[2])(queue,0,&list);check(lastExecuteCount==0&&lastExecuteLists==&list,"ExecuteCommandLists changed arguments");
  for(int index:{3,7}){
   XINPUT_STATE value,prior;std::memset(&value,0x67,sizeof value);prior=value;
   DWORD result=index==3?NativeXInput(0,&value):NativeXInputEx(0,&value);
   if(failure){check(result==ERROR_DEVICE_NOT_CONNECTED&&std::memcmp(&value,&prior,sizeof value)==0,"XInput failure changed original state/error");}
   else{check(result==ERROR_SUCCESS&&value.dwPacketNumber==88,"XInput original return/packet lost");check(value.Gamepad.wButtons==(blocked?0:0x1111)&&value.Gamepad.bLeftTrigger==(blocked?0:75),"XInput input-block scope incorrect");}
  }
  std::array<unsigned char,64> input{};input.fill(0x67);HRESULT ds=NativeDIState(nullptr,DWORD(input.size()),input.data());
  check(ds==(failure?E_FAIL:S_OK),"DirectInput state changed original result");for(auto byte:input)check(byte==(failure?0x67:blocked?0:0x5A),"DirectInput state modified outside block scope");
  DIDEVICEOBJECTDATA events[3]{};DWORD count=3;HRESULT dd=NativeDIData(nullptr,sizeof events[0],events,&count,0);
  check(dd==(failure?E_FAIL:S_OK)&&count==(failure?3:blocked?0:2),"DirectInput buffered event count/return incorrect");
  std::array<unsigned char,256> keyboard{};keyboard.fill(0x67);BOOL kb=NativeKeyboard(keyboard.data());check(kb==!failure,"keyboard changed original BOOL");for(auto byte:keyboard)check(byte==(failure?0x67:blocked?0:0x81),"keyboard modified outside block scope");
  // Check each direct call before dispatching the window message. On an ownership
  // edge the window procedure separately reads keyboard state through its predecessor.
  for(int i=0;i<8;++i){
   check(nativeHits[i]==beforeNative[i]+1,"original target not called exactly once");
   check(abyss.hits(i)==beforeA[i]+1&&legacy.hits(i)==beforeL[i]+1,"one provider disappeared from the hook chain");
  }
  check(wnd(nullptr,WM_APP+9,7,0)==0x5ABC+7,"WndProc did not retain previous handler");
  const unsigned sync=wasBlocked!=blocked?1:0;wasBlocked=blocked;
  for(int i=0;i<kHookTestCount;++i){
   const unsigned extra=i==6?sync:0;
   check(nativeHits[i]==beforeNative[i]+1+extra,"unexpected forwarding during window dispatch");
   check(abyss.hits(i)==beforeA[i]+1&&legacy.hits(i)==beforeL[i]+1+(legacyFirst?extra:0),
         "unexpected keyboard synchronization path");
  }
  const auto old=nativeHits[8];check(wnd(nullptr,WM_KEYDOWN,'A',0)==(blocked?0:0x5ABC+'A'),"WndProc keyboard scope incorrect");check(nativeHits[8]==old+(blocked?0:1),"WndProc original suppression outside own UI");
  ++rounds;
 }
 abyss.mode(0);queue->Release();device->Release();
 std::cout<<"{\"status\":\"PASS\",\"order\":\""<<(legacyFirst?"legacy-first":"abyss-first")<<"\",\"rounds\":"<<rounds<<",\"checks\":"<<checks<<",\"productionHookSourceIncluded\":true,\"representativeLegacyProvider\":true,\"independentMinHookInstances\":true,\"allOriginalsPreserved\":true,\"inputBlockOnlyOwnedUiOrFocusedEntry\":true,\"productionPluginsLoaded\":false,\"gameLaunched\":false}"<<std::endl;
 return 0;
 }catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<std::endl;return 1;}}
