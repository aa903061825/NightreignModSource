#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <d3d12sdklayers.h>
#include <set>
#include <vector>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
using Microsoft::WRL::ComPtr;
static void Check(HRESULT hr){if(FAILED(hr))throw std::runtime_error("HRESULT="+std::to_string(hr));}
static HRESULT STDMETHODCALLTYPE NoSwapchainDevice(IDXGISwapChain3*,REFIID,void** out){*out=nullptr;return E_NOINTERFACE;}
int wmain(int argc,wchar_t** argv){
 try{
  if(argc<3)throw std::runtime_error("Supply fixture DLL, assets directory, optional RenderDoc DLL");
  const bool latency=GetEnvironmentVariableW(L"ABYSS_FIXTURE_LATENCY",nullptr,0)!=0;
  const bool visible=GetEnvironmentVariableW(L"ABYSS_FIXTURE_VISIBLE",nullptr,0)!=0;
  if(GetEnvironmentVariableW(L"ABYSS_FIXTURE_GPU_DEBUG",nullptr,0)){ComPtr<ID3D12Debug> debug;auto hr=D3D12GetDebugInterface(IID_PPV_ARGS(&debug));std::cerr<<"debugLayer="<<std::hex<<hr<<std::dec<<"\n";if(SUCCEEDED(hr))debug->EnableDebugLayer();}
  const bool capture=argc>3&&wcscmp(argv[3],L"-")!=0;const bool defer=argc>4;
  const bool lateCapture=defer&&wcscmp(argv[4],L"late-capture")==0;
  const bool nativeBeforeCapture=defer&&wcscmp(argv[4],L"native-before-capture")==0;
  const bool afterFirstPresent=defer&&wcscmp(argv[4],L"after-first-present")==0;
  const bool directDraw=defer&&wcscmp(argv[4],L"direct-production-draw")==0;
  const bool workerBootstrap=defer&&wcscmp(argv[4],L"worker-bootstrap")==0;
  if(capture&&!lateCapture&&!nativeBeforeCapture&&!LoadLibraryW(argv[3]))throw std::runtime_error("RenderDoc load failed");
  auto module=LoadLibraryW(argv[1]);if(!module)throw std::runtime_error("Fixture load failed");
  auto install=reinterpret_cast<bool(*)(const wchar_t*,bool)>(GetProcAddress(module,"InstallOfflineGraphics"));
  auto finish=reinterpret_cast<void(*)()>(GetProcAddress(module,"FinishOfflineGraphics"));
  auto frames=reinterpret_cast<unsigned long long(*)()>(GetProcAddress(module,"OfflineRenderFrames"));
  auto stage=reinterpret_cast<int(*)()>(GetProcAddress(module,"OfflineRenderStage"));
  const bool nativeMenu=GetEnvironmentVariableW(L"ABYSS_FIXTURE_SORTIE",nullptr,0)!=0;
  auto open=reinterpret_cast<bool(*)()>(GetProcAddress(module,nativeMenu?"OpenOfflineSortie":"OpenOfflineOath"));
  auto submissions=reinterpret_cast<unsigned long long(*)()>(GetProcAddress(module,"OfflineDrawSubmissions"));
  auto depth=reinterpret_cast<unsigned(*)()>(GetProcAddress(module,"OfflinePresentDepth"));
  auto draw=reinterpret_cast<void(*)(IDXGISwapChain3*,ID3D12CommandQueue*)>(GetProcAddress(module,"RenderOfflineDirectFrame"));
  auto fixedFont=reinterpret_cast<bool(*)()>(GetProcAddress(module,"OfflineFixedFontAtlas"));
  auto backendSlot=reinterpret_cast<unsigned(*)()>(GetProcAddress(module,"OfflineBackendFrameSlot"));
  auto busySkips=reinterpret_cast<unsigned long long(*)()>(GetProcAddress(module,"OfflineBusyFrameSkips"));
  auto timing=reinterpret_cast<bool(*)(double*,unsigned)>(GetProcAddress(module,"OfflineOverlayTiming"));
  if(latency&&(!directDraw||!fixedFont||!backendSlot||!busySkips||!timing||!visible))
   throw std::runtime_error("Latency mode requires direct-production-draw and ABYSS_FIXTURE_VISIBLE=1 for real three-buffer rotation");
  if(!install||!finish||!frames||!stage||!open||!submissions||!install(argv[2],defer))throw std::runtime_error("Production graphics hook installation failed");
  auto queueEquals=reinterpret_cast<bool(*)(ID3D12CommandQueue*)>(GetProcAddress(module,"OfflineCapturedQueueEquals"));
  if(!queueEquals||!queueEquals(nullptr))throw std::runtime_error("Bootstrap published a dummy queue before game swapchain creation");
  if(lateCapture){if(!capture||!LoadLibraryW(argv[3]))throw std::runtime_error("Late RenderDoc load failed");finish();}
  WNDCLASSW wc{};wc.lpfnWndProc=DefWindowProcW;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"AbyssPresentFixture";
  RegisterClassW(&wc);auto hwnd=CreateWindowW(wc.lpszClassName,L"",WS_OVERLAPPEDWINDOW,0,0,512,512,nullptr,nullptr,wc.hInstance,nullptr);
  if(!hwnd)throw std::runtime_error("Hidden window unavailable");
  if(visible)ShowWindow(hwnd,SW_SHOWNOACTIVATE);
  ComPtr<ID3D12Device> device;Check(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
  D3D12_COMMAND_QUEUE_DESC qd{};ComPtr<ID3D12CommandQueue> queue;Check(device->CreateCommandQueue(&qd,IID_PPV_ARGS(&queue)));
  ComPtr<IDXGIFactory4> factory;Check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
  DXGI_SWAP_CHAIN_DESC1 sd{};sd.Width=1600;sd.Height=900;sd.Format=DXGI_FORMAT_R10G10B10A2_UNORM;sd.SampleDesc.Count=1;sd.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;sd.BufferCount=3;sd.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
  // Exercise final Release before renderer-owned buffers can keep a temporary
  // object alive, including a pending object released during graphics setup.
  auto temporaryWindow=CreateWindowW(wc.lpszClassName,L"",WS_OVERLAPPEDWINDOW,0,0,64,64,nullptr,nullptr,wc.hInstance,nullptr);
  if(!temporaryWindow)throw std::runtime_error("Temporary swapchain window unavailable");
  ComPtr<IDXGISwapChain1> temporary;Check(factory->CreateSwapChainForHwnd(queue.Get(),temporaryWindow,&sd,nullptr,nullptr,&temporary));
  temporary.Reset();
  ComPtr<IDXGISwapChain1> first;Check(factory->CreateSwapChainForHwnd(queue.Get(),hwnd,&sd,nullptr,nullptr,&first));
  ComPtr<IDXGISwapChain3> swap;Check(first.As(&swap));
  if(nativeBeforeCapture&&!LoadLibraryW(argv[3]))throw std::runtime_error("RenderDoc load after native swapchain failed");
  if(!queueEquals(nullptr))throw std::runtime_error("Swapchain creation published a queue before real ExecuteCommandLists capture");
  if(defer&&!lateCapture&&!afterFirstPresent&&!directDraw){
    if(workerBootstrap){std::thread worker([&](){finish();});worker.join();}
    else finish();
  }
  if(!queueEquals(nullptr))throw std::runtime_error("Graphics bootstrap published a temporary queue before the real submission");
  const bool bootstrapQueuePreserved=true;
  DestroyWindow(temporaryWindow);
  void** originalTable=*reinterpret_cast<void***>(swap.Get());void* shadow[40]{};
  const bool deviceFallback=argc>5;
  if(deviceFallback){memcpy(shadow,originalTable,sizeof shadow);shadow[7]=reinterpret_cast<void*>(NoSwapchainDevice);*reinterpret_cast<void***>(swap.Get())=shadow;}
  ComPtr<ID3D12CommandAllocator> allocator;Check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator)));
  ComPtr<ID3D12GraphicsCommandList> commands;Check(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&commands)));
  Check(commands->Close());ID3D12CommandList* lists[]={commands.Get()};queue->ExecuteCommandLists(1,lists);
  if(!directDraw&&!afterFirstPresent&&!queueEquals(queue.Get()))throw std::runtime_error("ExecuteCommandLists did not capture the real presentation queue");
  const auto initialPresent=originalTable[8];
  unsigned char beforeCode[24]{};memcpy(beforeCode,initialPresent,sizeof beforeCode);
  auto describe=[](const char* label,const void* ptr){
    const auto p=static_cast<const unsigned char*>(ptr);char bytes[100]{};
    for(int i=0;i<24;++i)sprintf_s(bytes+3*i,sizeof(bytes)-3*i,"%02X ",p[i]);
    std::cerr<<label<<" address="<<ptr<<" bytes="<<bytes;
    const void* destination=nullptr;
    if(p[0]==0xE9){int offset=0;memcpy(&offset,p+1,4);destination=p+5+offset;}
    if(p[0]==0xFF&&p[1]==0x25){int offset=0;memcpy(&offset,p+2,4);memcpy(&destination,p+6+offset,sizeof(destination));}
    if(destination){HMODULE module=nullptr;wchar_t name[1024]{};GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(destination),&module);if(module)GetModuleFileNameW(module,name,1024);std::cerr<<" destination="<<destination;std::wcerr<<L" module="<<name;}
    std::cerr<<"\n";
    const unsigned char* at=static_cast<const unsigned char*>(destination);
    for(int hop=0;at&&hop<4;++hop){
      MEMORY_BASIC_INFORMATION memory{};if(!VirtualQuery(at,&memory,sizeof(memory))||memory.State!=MEM_COMMIT||(memory.Protect&(PAGE_NOACCESS|PAGE_GUARD)))break;
      HMODULE owner=nullptr;wchar_t path[1024]{};GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(at),&owner);if(owner)GetModuleFileNameW(owner,path,1024);
      char code[73]{};for(int i=0;i<24;++i)sprintf_s(code+3*i,sizeof(code)-3*i,"%02X ",at[i]);
      std::cerr<<"relay="<<hop<<" address="<<(const void*)at<<" bytes="<<code;std::wcerr<<L" owner="<<path<<L"\n";
      const unsigned char* next=nullptr;
      if(at[0]==0xE9){int relative=0;memcpy(&relative,at+1,4);next=at+5+relative;}
      if(at[0]==0xFF&&at[1]==0x25){int relative=0;memcpy(&relative,at+2,4);memcpy(&next,at+6+relative,sizeof(next));}
      if(at[0]==0x48&&at[1]==0xB8){memcpy(&next,at+2,sizeof(next));}
      at=next;
    }
  };
  describe("present-before",initialPresent);
  Check(swap->Present(0,0));
  if(afterFirstPresent){for(int warm=0;warm<60;++warm){Check(swap->Present(1,0));Sleep(16);MSG msg{};while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}}finish();queue->ExecuteCommandLists(1,lists);Check(swap->Present(0,0));}
  if(directDraw){if(!draw)throw std::runtime_error("Direct production draw export absent");draw(swap.Get(),queue.Get());}
  if(!queueEquals(queue.Get()))throw std::runtime_error("Renderer did not bind the real submission queue");
  describe("present-after",initialPresent);
  const bool presentImplementationChanged=(*(void***)swap.Get())[8]!=initialPresent;
  std::cerr<<"presentDepth="<<depth()<<" codeChanged="<<(memcmp(beforeCode,initialPresent,sizeof beforeCode)!=0)<<" frames="<<frames()<<"\n";
  if(!open())throw std::runtime_error("Renderer did not initialize before the oath drawing test");
  const auto before=submissions();
  std::set<UINT> backbuffers;const int wanted=latency?180:visible?120:3;
  double firstTiming[10]{}, lastTiming[10]{}, steadyTiming[5]{};
  for(int i=0;i<wanted;++i){
   const UINT slot=swap->GetCurrentBackBufferIndex();
   if(directDraw)draw(swap.Get(),queue.Get());
   backbuffers.insert(slot);
   if(latency){
    if(!fixedFont()||backendSlot()!=slot||!timing(lastTiming,10)||lastTiming[4]!=0)
     throw std::runtime_error("Production immutable atlas/frame slot/zero upload check failed");
    if(!i)memcpy(firstTiming,lastTiming,sizeof firstTiming);
    else for(unsigned metric=0;metric<5;++metric)steadyTiming[metric]=(std::max)(steadyTiming[metric],lastTiming[metric]);
   }
   Check(swap->Present(visible?1:0,0));Check(device->GetDeviceRemovedReason());
   MSG msg{};while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}
  }
  ComPtr<ID3D12Fence> fence;Check(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
  HANDLE done=CreateEventW(nullptr,FALSE,FALSE,nullptr);if(!done)throw std::runtime_error("GPU completion event unavailable");
  Check(queue->Signal(fence.Get(),1));Check(fence->SetEventOnCompletion(1,done));
  const DWORD waited=WaitForSingleObject(done,10000);CloseHandle(done);
  if(waited!=WAIT_OBJECT_0)throw std::runtime_error("UI command submission did not finish on the GPU");
  Check(device->GetDeviceRemovedReason());
  unsigned extraLatencyDraws=0;
  double busyCallMax=0;unsigned long long busyCount=0;
  if(latency){
   ComPtr<ID3D12Fence> gate;Check(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&gate)));
   Check(queue->Wait(gate.Get(),1));
   const auto beforeBusy=submissions();const auto beforeSkips=busySkips();
   // A real queued draw now owns this allocator and its ImGui VB/IB slot while
   // the GPU is stopped behind the private test gate. Repeated OnPresent calls
   // at the same current backbuffer must skip without reset or a CPU wait.
   draw(swap.Get(),queue.Get());
   if(submissions()!=beforeBusy+1)throw std::runtime_error("Busy fixture did not submit its in-flight frame");
   LARGE_INTEGER frequency{};QueryPerformanceFrequency(&frequency);
   for(int i=0;i<10;++i){
    LARGE_INTEGER begin{},end{};QueryPerformanceCounter(&begin);draw(swap.Get(),queue.Get());QueryPerformanceCounter(&end);
    busyCallMax=(std::max)(busyCallMax,double(end.QuadPart-begin.QuadPart)*1000.0/double(frequency.QuadPart));
   }
   const bool retained=submissions()==beforeBusy+1&&busySkips()==beforeSkips+10&&gate->GetCompletedValue()==0;
   // Always release the gate before throwing: test failures must not leave an
   // executing queue hung while test-process resources unwind.
   Check(gate->Signal(1));Check(queue->Signal(fence.Get(),2));
   done=CreateEventW(nullptr,FALSE,FALSE,nullptr);if(!done)throw std::runtime_error("busy completion event");
   Check(fence->SetEventOnCompletion(2,done));const auto busyWait=WaitForSingleObject(done,10000);CloseHandle(done);
   if(busyWait!=WAIT_OBJECT_0||!retained)throw std::runtime_error("Busy frame reused GPU resources or failed to skip safely");
   draw(swap.Get(),queue.Get());
   if(submissions()!=beforeBusy+2)throw std::runtime_error("Completed busy frame did not resume");
   extraLatencyDraws=2;busyCount=busySkips()-beforeSkips;
   const bool timingRead=timing(lastTiming,10);
   if(!timingRead||lastTiming[5]>=8||busyCallMax>=8||backbuffers.size()!=3){
    std::cerr<<"{\"status\":\"FAIL\",\"timingRead\":"<<(timingRead?"true":"false")<<",\"distinctBackbuffers\":"<<backbuffers.size()
     <<",\"firstTotalMs\":"<<firstTiming[0]<<",\"firstUiBuildMs\":"<<firstTiming[1]<<",\"firstRecordMs\":"<<firstTiming[2]
     <<",\"steadyTotalMaxMs\":"<<steadyTiming[0]<<",\"steadyUiBuildMaxMs\":"<<steadyTiming[1]<<",\"steadyRecordMaxMs\":"<<steadyTiming[2]
     <<",\"totalMaxMs\":"<<lastTiming[5]<<",\"uiBuildMaxMs\":"<<lastTiming[6]<<",\"recordMaxMs\":"<<lastTiming[7]<<",\"fenceCheckMaxMs\":"<<lastTiming[8]
     <<",\"visibleUploads\":0,\"busyFrameSkips\":"<<busyCount<<",\"busyDirectCallMaxMs\":"<<busyCallMax<<"}\n";
    throw std::runtime_error("Production UI latency/three-buffer target failed");
   }
   Check(queue->Signal(fence.Get(),3));done=CreateEventW(nullptr,FALSE,FALSE,nullptr);
   if(!done)throw std::runtime_error("resume completion event");
   Check(fence->SetEventOnCompletion(3,done));const auto resumedWait=WaitForSingleObject(done,10000);CloseHandle(done);
   if(resumedWait!=WAIT_OBJECT_0)throw std::runtime_error("Resumed draw did not complete");
   Check(device->GetDeviceRemovedReason());
  }
  const auto lastMainStage=stage();int resumed=0;
  if(GetEnvironmentVariableW(L"ABYSS_FIXTURE_SECONDARY",nullptr,0)){
   const auto beforeForeign=submissions();
   ComPtr<ID3D12Device> otherDevice;if(GetEnvironmentVariableW(L"ABYSS_FIXTURE_SECONDARY_SAME_DEVICE",nullptr,0))otherDevice=device;else Check(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&otherDevice)));
   ComPtr<ID3D12CommandQueue> otherQueue;Check(otherDevice->CreateCommandQueue(&qd,IID_PPV_ARGS(&otherQueue)));
   auto otherWindow=CreateWindowW(wc.lpszClassName,L"",WS_OVERLAPPEDWINDOW,0,0,96,96,nullptr,nullptr,wc.hInstance,nullptr);
   DXGI_SWAP_CHAIN_DESC1 otherDesc=sd;otherDesc.Width=96;otherDesc.Height=96;
   ComPtr<IDXGIFactory4> otherFactory;Check(CreateDXGIFactory1(IID_PPV_ARGS(&otherFactory))); // match a newly wrapped device after late capture
   ComPtr<IDXGISwapChain1> otherSwap;Check(otherFactory->CreateSwapChainForHwnd(otherQueue.Get(),otherWindow,&otherDesc,nullptr,nullptr,&otherSwap));
   for(int i=0;i<3;++i)Check(otherSwap->Present(0,0));
   Check(otherSwap->ResizeBuffers(3,128,96,DXGI_FORMAT_UNKNOWN,0));
   Check(otherDevice->GetDeviceRemovedReason());Check(device->GetDeviceRemovedReason());
   if(submissions()!=beforeForeign)throw std::runtime_error("Foreign swapchain used the main overlay renderer");
   otherSwap.Reset();DestroyWindow(otherWindow);Check(swap->Present(visible?1:0,0));Check(device->GetDeviceRemovedReason());resumed=1;
   if(submissions()!=beforeForeign+1)throw std::runtime_error("Main renderer did not survive foreign resize");
   std::cerr<<"secondaryDevicePassthrough=1 mainResumed=1\n";
  }
  const auto draws=submissions()-before;
  std::cerr<<"distinctBackBuffers="<<backbuffers.size()<<" expectedDraws="<<wanted<<"\n";
  ComPtr<ID3D12InfoQueue> messages;if(SUCCEEDED(device.As(&messages))){for(UINT64 i=0;i<messages->GetNumStoredMessages();++i){SIZE_T n=0;messages->GetMessage(i,nullptr,&n);std::vector<unsigned char> b(n);auto m=reinterpret_cast<D3D12_MESSAGE*>(b.data());if(SUCCEEDED(messages->GetMessage(i,m,&n)))std::cerr<<"D3D12_INFO["<<m->Severity<<"] "<<m->pDescription<<"\n";}}
  if(deviceFallback)*reinterpret_cast<void***>(swap.Get())=originalTable;
  std::cout<<"{\"bootstrapQueuePreserved\":true,\"workerBootstrap\":"<<(workerBootstrap?"true":"false")<<",\"directProductionDraw\":"<<(directDraw?"true":"false")<<",\"renderFrames\":"<<frames()<<",\"drawSubmissions\":"<<draws<<",\"frameStage\":"<<stage()<<",\"gpuCompleted\":true,\"temporarySwapchainReleased\":true,\"presentImplementationChanged\":"<<(presentImplementationChanged?"true":"false")<<",\"renderDoc\":"<<(capture?"true":"false")<<",\"lateRenderDoc\":"<<(lateCapture?"true":"false")<<",\"nativeSwapchainBeforeCapture\":"<<(nativeBeforeCapture?"true":"false")<<",\"swapchainBeforeGraphicsHooks\":"<<(defer&&!lateCapture?"true":"false")
   <<",\"latencyMode\":"<<(latency?"true":"false")<<",\"distinctBackbuffers\":"<<backbuffers.size();
  if(latency)std::cout<<",\"firstTotalMs\":"<<firstTiming[0]<<",\"firstUiBuildMs\":"<<firstTiming[1]<<",\"firstRecordMs\":"<<firstTiming[2]
   <<",\"steadyTotalMaxMs\":"<<steadyTiming[0]<<",\"steadyUiBuildMaxMs\":"<<steadyTiming[1]<<",\"steadyRecordMaxMs\":"<<steadyTiming[2]
   <<",\"totalMaxMs\":"<<lastTiming[5]<<",\"uiBuildMaxMs\":"<<lastTiming[6]<<",\"recordMaxMs\":"<<lastTiming[7]<<",\"fenceCheckMaxMs\":"<<lastTiming[8]
   <<",\"visibleUploads\":0,\"busyFrameSkips\":"<<busyCount<<",\"busyDirectCallMaxMs\":"<<busyCallMax;
  std::cout<<"}\n";
  DestroyWindow(hwnd);return draws==static_cast<unsigned long long>(wanted+resumed+extraLatencyDraws)&&lastMainStage==10&&(!visible||backbuffers.size()==3)?0:2;
 }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
