// Loads the actual shipping DLL into a disposable process. Does not launch or
// attach to the game, Steam, a normal save, or any unrelated process.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <array>
#include <cstdio>
#include <string>
#include <vector>
#include <stdexcept>
#include <filesystem>
#include <cstring>
#include "../source/settle_abi.h"

using Microsoft::WRL::ComPtr;
using U64=unsigned long long;
namespace {
using TestFn=int(__cdecl*)(const wchar_t*);
using SceneFn=int(__cdecl*)(int,int);
using StatsFn=int(__cdecl*)(U64*,unsigned);
unsigned passed=0,failed=0;
void Check(bool okay,const char* name) { if(okay) ++passed; else ++failed; std::printf("%s %s\n",okay?"PASS":"FAIL",name); }
void Hr(HRESULT code,const char* label) { if(FAILED(code)) { std::printf("FAIL %s hr=0x%08lX\n",label,static_cast<unsigned long>(code)); throw std::runtime_error(label); } }
LRESULT CALLBACK Procedure(HWND window,UINT message,WPARAM w,LPARAM l) {
    if(message==WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(window,message,w,l);
}
// Capture our swapchain's GPU image, not GDI's potentially stale desktop surface.
// FLIP_SEQUENTIAL preserves the just-presented buffer for the readback below.
bool WritePng(UINT width,UINT height,const std::vector<unsigned char>& pixels,const std::wstring& path) {
    ComPtr<IWICImagingFactory> factory; ComPtr<IWICStream> stream; ComPtr<IWICBitmapEncoder> encoder; ComPtr<IWICBitmapFrameEncode> frame;
    if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))) ||
       FAILED(factory->CreateStream(&stream)) || FAILED(stream->InitializeFromFilename(path.c_str(),GENERIC_WRITE)) ||
       FAILED(factory->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder)) || FAILED(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache)) ||
       FAILED(encoder->CreateNewFrame(&frame,nullptr)) || FAILED(frame->Initialize(nullptr)) || FAILED(frame->SetSize(width,height))) return false;
    // WIC PNG can negotiate RGBA to BGRA. Convert explicitly and reject any
    // different negotiated format rather than silently swapping red/blue.
    auto bgra=pixels;
    for(std::size_t i=0;i+3<bgra.size();i+=4) { const auto red=bgra[i]; bgra[i]=bgra[i+2]; bgra[i+2]=red; }
    WICPixelFormatGUID format=GUID_WICPixelFormat32bppBGRA;
    return SUCCEEDED(frame->SetPixelFormat(&format)) && IsEqualGUID(format,GUID_WICPixelFormat32bppBGRA) && SUCCEEDED(frame->WritePixels(height,width*4,static_cast<UINT>(bgra.size()),bgra.data())) && SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}
struct Graphics {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<IDXGISwapChain3> swap;
    ComPtr<ID3D12DescriptorHeap> rtv;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    std::array<ComPtr<ID3D12Resource>,2> targets;
    HANDLE event=nullptr; U64 value=0; UINT stride=0; UINT lastPresented=0; bool hasPresented=false;
    ~Graphics() { if(event) CloseHandle(event); }
    void Buffers() {
        auto cpu=rtv->GetCPUDescriptorHandleForHeapStart();
        for(UINT i=0;i<2;++i) { Hr(swap->GetBuffer(i,IID_PPV_ARGS(&targets[i])),"buffer"); device->CreateRenderTargetView(targets[i].Get(),nullptr,cpu); cpu.ptr+=stride; }
    }
    void Init(HWND window,UINT width,UINT height) {
        ComPtr<IDXGIFactory4> factory; Hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory)),"factory");
        if(GetEnvironmentVariableW(L"DM_TEST_WARP", nullptr, 0) || FAILED(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)))) {
            ComPtr<IDXGIAdapter> warp; Hr(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)),"warp");
            Hr(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)),"device");
        }
        D3D12_COMMAND_QUEUE_DESC queueDesc{}; queueDesc.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;
        Hr(device->CreateCommandQueue(&queueDesc,IID_PPV_ARGS(&queue)),"queue");
        DXGI_SWAP_CHAIN_DESC1 desc{}; desc.Width=width; desc.Height=height; desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count=1; desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT; desc.BufferCount=2; desc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        ComPtr<IDXGISwapChain1> original;
        Hr(factory->CreateSwapChainForHwnd(queue.Get(),window,&desc,nullptr,nullptr,&original),"swapchain");
        Hr(original.As(&swap),"swap3"); Hr(factory->MakeWindowAssociation(window,DXGI_MWA_NO_ALT_ENTER),"window_association");
        D3D12_DESCRIPTOR_HEAP_DESC heap{}; heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV; heap.NumDescriptors=2;
        Hr(device->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&rtv)),"rtv"); stride=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV); Buffers();
        Hr(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator)),"allocator");
        Hr(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&list)),"list"); Hr(list->Close(),"close_initial");
        Hr(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)),"fence"); event=CreateEventW(nullptr,FALSE,FALSE,nullptr); if(!event) throw std::runtime_error("event");
    }
    void Wait() {
        Hr(queue->Signal(fence.Get(),++value),"signal");
        if(fence->GetCompletedValue()<value) { Hr(fence->SetEventOnCompletion(value,event),"setevent"); if(WaitForSingleObject(event,10000)!=WAIT_OBJECT_0) throw std::runtime_error("gpu_timeout"); }
    }
    bool Capture(const std::wstring& path) {
        if(!hasPresented) return false;
        Wait();
        const auto desc=targets[lastPresented]->GetDesc();
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{}; UINT rows=0; UINT64 rowBytes=0,total=0;
        device->GetCopyableFootprints(&desc,0,1,0,&footprint,&rows,&rowBytes,&total);
        if(!total || desc.Width>8192 || desc.Height>8192 || rowBytes!=desc.Width*4) return false;
        D3D12_HEAP_PROPERTIES heap{}; heap.Type=D3D12_HEAP_TYPE_READBACK; heap.CreationNodeMask=heap.VisibleNodeMask=1;
        D3D12_RESOURCE_DESC buffer{}; buffer.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER; buffer.Width=total;
        buffer.Height=1; buffer.DepthOrArraySize=1; buffer.MipLevels=1; buffer.SampleDesc.Count=1; buffer.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> readback;
        Hr(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&buffer,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&readback)),"readback_buffer");
        Hr(allocator->Reset(),"readback_allocator"); Hr(list->Reset(allocator.Get(),nullptr),"readback_list");
        D3D12_RESOURCE_BARRIER barrier{}; barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource=targets[lastPresented].Get(); barrier.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barrier.Transition.StateBefore=D3D12_RESOURCE_STATE_PRESENT; barrier.Transition.StateAfter=D3D12_RESOURCE_STATE_COPY_SOURCE;
        list->ResourceBarrier(1,&barrier);
        D3D12_TEXTURE_COPY_LOCATION from{},to{}; from.pResource=targets[lastPresented].Get(); from.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        to.pResource=readback.Get(); to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; to.PlacedFootprint=footprint;
        list->CopyTextureRegion(&to,0,0,0,&from,nullptr);
        barrier.Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_SOURCE; barrier.Transition.StateAfter=D3D12_RESOURCE_STATE_PRESENT;
        list->ResourceBarrier(1,&barrier); Hr(list->Close(),"readback_close");
        ID3D12CommandList* lists[]{list.Get()}; queue->ExecuteCommandLists(1,lists); Wait();
        void* memory=nullptr; D3D12_RANGE readRange{0,static_cast<SIZE_T>(total)};
        Hr(readback->Map(0,&readRange,&memory),"readback_map");
        const auto* source=static_cast<const unsigned char*>(memory)+footprint.Offset;
        std::vector<unsigned char> pixels(static_cast<std::size_t>(desc.Width)*desc.Height*4);
        for(UINT y=0;y<desc.Height;++y) std::memcpy(pixels.data()+static_cast<std::size_t>(y)*desc.Width*4,source+static_cast<std::size_t>(y)*footprint.Footprint.RowPitch,static_cast<std::size_t>(desc.Width)*4);
        const D3D12_RANGE noWrites{0,0}; readback->Unmap(0,&noWrites);
        return WritePng(static_cast<UINT>(desc.Width),desc.Height,pixels,path);
    }
    void Draw(unsigned frame) {
        Wait(); Hr(allocator->Reset(),"reset_allocator"); Hr(list->Reset(allocator.Get(),nullptr),"reset_list");
        const UINT index=swap->GetCurrentBackBufferIndex();
        D3D12_RESOURCE_BARRIER barrier{}; barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; barrier.Transition.pResource=targets[index].Get();
        barrier.Transition.StateBefore=D3D12_RESOURCE_STATE_PRESENT; barrier.Transition.StateAfter=D3D12_RESOURCE_STATE_RENDER_TARGET; barrier.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        list->ResourceBarrier(1,&barrier);
        auto cpu=rtv->GetCPUDescriptorHandleForHeapStart(); cpu.ptr+=static_cast<SIZE_T>(index)*stride;
        const float background[]{.075f,.095f,.12f,1}; list->ClearRenderTargetView(cpu,background,0,nullptr);
        barrier.Transition.StateBefore=D3D12_RESOURCE_STATE_RENDER_TARGET; barrier.Transition.StateAfter=D3D12_RESOURCE_STATE_PRESENT; list->ResourceBarrier(1,&barrier);
        Hr(list->Close(),"close_list"); ID3D12CommandList* lists[]{list.Get()}; queue->ExecuteCommandLists(1,lists);
        // Exercise both public Present variants, without repeatedly initializing the HUD.
        lastPresented=index; hasPresented=true;
        if(frame%2) { DXGI_PRESENT_PARAMETERS parameters{}; Hr(swap->Present1(1,0,&parameters),"present1"); }
        else Hr(swap->Present(1,0),"present");
    }
    void Resize(UINT width,UINT height) {
        Wait(); for(auto& target:targets) target.Reset();
        Hr(swap->ResizeBuffers(2,width,height,DXGI_FORMAT_UNKNOWN,0),"resize"); Buffers();
    }
};
}
int wmain(int argc,wchar_t** argv) {
    if(argc<3) { std::puts("usage: DllHost.exe <actual.dll> <evidence-directory> [--overlay]"); return 2; }
    SetEnvironmentVariableW(L"DM_OFFLINE_SELFTEST",L"1");
    std::filesystem::create_directories(argv[2]); const std::wstring directory=std::filesystem::absolute(argv[2]).wstring()+L"\\";
    Hr(CoInitializeEx(nullptr,COINIT_MULTITHREADED),"com");
    HMODULE dll=LoadLibraryW(argv[1]); if(!dll) { std::printf("FAIL dll_load error=%lu\n",GetLastError()); return 3; }
    const auto selftest=reinterpret_cast<TestFn>(GetProcAddress(dll,"DamageMeterSelfTestW"));
    const auto scene=reinterpret_cast<SceneFn>(GetProcAddress(dll,"DamageMeterOfflineOverlay"));
    const auto stats=reinterpret_cast<StatsFn>(GetProcAddress(dll,"DamageMeterOfflineOverlayStats"));
    Check(selftest && scene && stats,"actual_dll_exports_present");
    if(!selftest || !scene || !stats) return 4;
    const auto readRun=reinterpret_cast<settle_abi::RunFn>(GetProcAddress(dll,settle_abi::kRunName));
    const auto table=reinterpret_cast<settle_abi::TableFn>(GetProcAddress(dll,settle_abi::kTableName));
    const auto owner=reinterpret_cast<settle_abi::OwnerFn>(GetProcAddress(dll,settle_abi::kOwnerName));
    Check(readRun && table && owner,"abyss_settle_exports_present");
    const auto readLineup=reinterpret_cast<settle_abi::LineupFn>(GetProcAddress(dll,settle_abi::kLineupName));
    const auto testShot=reinterpret_cast<settle_abi::TestFn>(GetProcAddress(dll,settle_abi::kTestName));
    Check(readLineup && testShot,"lineup_exports_present");
    if(readLineup && testShot) {
        settle_abi::LineupV1 shot{}; shot.serial=71;
        Check(!readLineup(nullptr) && !readLineup(&shot) && shot.serial==71,"lineup_size_reject");
        shot.size=sizeof shot;
        Check(!testShot() && readLineup(&shot) && !shot.serial && !shot.state && !shot.count &&
              shot.size==sizeof shot && shot.mates[0].slot==-1,"lineup_no_room_no_test");
    }
    const auto give=reinterpret_cast<settle_abi::SendKudosFn>(GetProcAddress(dll,settle_abi::kSendKudosName));
    const auto kudos=reinterpret_cast<settle_abi::KudosFn>(GetProcAddress(dll,settle_abi::kKudosName));
    Check(give && kudos,"kudos_exports_present");
    settle_abi::KudosV1 list{};
    if(give && kudos) {
        list.count=91;
        Check(!kudos(nullptr) && !kudos(&list) && list.count==91,"kudos_null_zero_size_no_write");
        list.size=sizeof list-1;
        Check(!kudos(&list) && list.count==91,"kudos_short_no_write");
        list.size=sizeof list+1;
        Check(!kudos(&list) && list.count==91,"kudos_long_no_write");
        list.size=sizeof list;
        Check(!give(76561197960265730ULL) && kudos(&list) && !list.count && !list.seq && list.size==sizeof list,"kudos_pre_run");
    }
    settle_abi::RunV1 run{};
    if(readRun) {
        run.count=77;
        Check(!readRun(nullptr) && !readRun(&run) && run.count==77,"settle_null_and_zero_size");
        run.size=1072; // 加 steamId 前的 RunV1
        Check(!readRun(&run) && run.size==1072 && run.count==77,"settle_reject_old_layout_without_writing");
        run.size=sizeof run-1;
        Check(!readRun(&run) && run.count==77,"settle_reject_short_without_writing");
        run.size=sizeof run+1;
        Check(!readRun(&run) && run.count==77,"settle_reject_long_without_writing");
        run.size=sizeof run;
        Check(readRun(&run) && run.size==sizeof run && !run.count && !run.seq,"settle_no_run");
        Check(run.size==1104 && !run.mates[0].steamId && !run.mates[3].steamId,"settle_new_layout_unknown_ids");
    }
    if(owner && table) {
        owner(1); Check(table(0)==-1 && table(1)==-1 && table(4)==-1,"settle_overlay_unavailable"); owner(0);
    }
    const int result=selftest(directory.c_str()); Check(result>0,"actual_dll_selftest_passed");
    if(readRun) {
        Check(readRun(&run) && run.count==1 && run.seq==3 && run.mates[0].local && run.mates[0].damage==420 &&
            run.mates[0].taken==41 && run.mates[0].procs==1,"settle_dll_summary");
        if(give && kudos)
            Check(!give(run.mates[0].steamId) && kudos(&list) && list.seq==run.seq && !list.count &&
                  !list.pad && !list.pairs[0].from,"kudos_reset_and_match_run");
        const auto& self=run.mates[0];
        Check(self.steamId==76561197960265729ULL && !run.mates[1].steamId,"settle_dll_steam_id_64bit");
        Check(self.hero==-1 && self.poise==-1 && self.aggroMs==-1 && self.downs==-1 && self.rescues==-1 &&
            !self.left && !self.titles[0][0] && !std::strcmp(self.name,"中文测试"),"settle_dll_unknowns_utf8");
    }
    {   // 深渊「本局诅咒」按名字找的两个导出：没有工作线程时「停不了」，要停被拒、放开收下（工作线程下一拍才管）
        using PauseFn=int(__cdecl*)(int,int); using PauseStateFn=int(__cdecl*)();
        const auto pause=reinterpret_cast<PauseFn>(GetProcAddress(dll,"DamageMeterTeamPause"));
        const auto pauseState=reinterpret_cast<PauseStateFn>(GetProcAddress(dll,"DamageMeterTeamPauseState"));
        Check(pause && pauseState,"team_pause_exports_present");
        if(pause && pauseState) {
            Check(pauseState()==-1,"team_pause_state_unavailable_offline");
            Check(pause(1,1)==-1 && pause(2,0)==-1 && pause(0,1)==0,"team_pause_request_rules");
        }
    }
    {   // 玩家自制结算动画按名字找的导出：还没有一局写盘时是 0、空路径、0
        using SettledFn=unsigned(__cdecl*)(wchar_t*,unsigned,int*);
        const auto settled=reinterpret_cast<SettledFn>(GetProcAddress(dll,"DamageMeterSettledRunV1"));
        Check(settled!=nullptr,"settled_run_export_present");
        if(settled) {
            wchar_t path[8]={L'x'}; int outcome=-1;
            Check(settled(path,8,&outcome)==0 && path[0]==0 && outcome==0,"settled_run_initial_empty");
            Check(settled(nullptr,0,nullptr)==0,"settled_run_null_arguments");
        }
    }
    std::printf("ACTUAL_DLL_INTERNAL_CHECKS=%d\n",result);
    if(argc<4 || wcscmp(argv[3],L"--overlay")!=0) { std::printf("RESULT DllHost pass=%u fail=%u\n",passed,failed); FreeLibrary(dll); CoUninitialize(); return failed?1:0; }
    try {
        WNDCLASSW klass{}; klass.lpfnWndProc=Procedure; klass.hInstance=GetModuleHandleW(nullptr); klass.lpszClassName=L"DamageMeterActualDllOfflineHost"; klass.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        if(!RegisterClassW(&klass)) throw std::runtime_error("window_class");
        RECT size{0,0,1280,720}; AdjustWindowRect(&size,WS_OVERLAPPEDWINDOW,FALSE);
        HWND window=CreateWindowExW(WS_EX_NOACTIVATE,klass.lpszClassName,L"NightreignDamageMeter — DLL离线自检（不是游戏，未接入真实战斗）",WS_OVERLAPPEDWINDOW|WS_VISIBLE,70,60,size.right-size.left,size.bottom-size.top,nullptr,nullptr,klass.hInstance,nullptr);
        if(!window) throw std::runtime_error("window");
        Graphics graphics; graphics.Init(window,1280,720);
        Check(scene(0,0)==1,"actual_dll_overlay_started");
        const U64 start=GetTickCount64(); U64 refresh=0; int stage=0; unsigned frame=0;
        std::array<U64,6> values{}; U64 visibleDraws=0; bool finalIdleReset=false;
        for(;;) {
            MSG message{};
            while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) { if(message.message==WM_QUIT) throw std::runtime_error("window_closed"); TranslateMessage(&message); DispatchMessageW(&message); }
            const U64 now=GetTickCount64(), elapsed=now-start;
            if(stage==0 && elapsed>=4000) {
                stats(values.data(),static_cast<unsigned>(values.size())); Check(values[0]==0,"NeedsDraw_false_initial_zero_GPU_submissions"); Check(values[4]==0,"offline_overlay_zero_game_hooks");
                scene(1,1); stage=1;
            } else if(stage==1 && elapsed>=8500) {
                Check(graphics.Capture(directory+L"dll-01-live-poise.png"),"capture_live"); stats(values.data(),static_cast<unsigned>(values.size())); visibleDraws+=values[0];
                Check(values[0]>20,"actual_dll_Present_and_Present1_draw"); scene(2,1); stage=2;
            } else if(stage==2 && elapsed>=10500) {
                Check(graphics.Capture(directory+L"dll-02-zero-poise.png"),"capture_zero"); scene(3,1); stage=3;
            } else if(stage==3 && elapsed>=12500) {
                Check(graphics.Capture(directory+L"dll-03-unlocked.png"),"capture_unlocked"); scene(1,2); stage=4;
            } else if(stage==4 && elapsed>=14500) {
                stats(values.data(),static_cast<unsigned>(values.size())); Check((values[5]&1)!=0,"actual_dll_settings_open_state");
                Check(graphics.Capture(directory+L"dll-04-settings.png"),"capture_settings"); scene(4,1); stage=5;
            } else if(stage==5 && elapsed>=16500) {
                Check(graphics.Capture(directory+L"dll-05-popups.png"),"capture_popups"); scene(1,3); stage=6;
            } else if(stage==6 && elapsed>=18500) {
                stats(values.data(),static_cast<unsigned>(values.size())); Check((values[5]&2)!=0,"actual_dll_history_open_state");
                Check(graphics.Capture(directory+L"dll-06-history.png"),"capture_history"); scene(1,4); stage=7;
            } else if(stage==7 && elapsed>=20500) {
                Check(graphics.Capture(directory+L"dll-07-custom-position.png"),"capture_custom_position");
                RECT next{0,0,1600,900}; AdjustWindowRect(&next,WS_OVERLAPPEDWINDOW,FALSE); SetWindowPos(window,nullptr,40,40,next.right-next.left,next.bottom-next.top,SWP_NOZORDER);
                graphics.Resize(1600,900); Check(true,"actual_dll_resize_chain"); scene(1,1); stage=8;
            } else if(stage==8 && elapsed>=23000) {
                Check(graphics.Capture(directory+L"dll-08-resized.png"),"capture_resized"); stats(values.data(),static_cast<unsigned>(values.size())); visibleDraws+=values[0];
                scene(0,0); stage=9;
            } else if(stage==9 && elapsed>=23800 && !finalIdleReset) {
                stats(values.data(),static_cast<unsigned>(values.size())); finalIdleReset=true;
            } else if(stage==9 && elapsed>=25800) {
                stats(values.data(),static_cast<unsigned>(values.size())); Check(values[0]==0,"NeedsDraw_false_after_close_zero_GPU_submissions");
                Check(values[4]==0,"native_hooks_still_zero"); break;
            }
            if(now>=refresh) { refresh=now+150; const int currentScene=stage==0 || stage==9?0:stage==2?2:stage==3?3:stage==5?4:1; scene(currentScene,-1); }
            graphics.Draw(frame++); Sleep(8);
        }
        graphics.Wait();
        std::printf("DX12_HOST frames=%u actual_dll_draws=%llu captures=8 capture_source=gpu_readback normal_game_started=0\n",frame,visibleDraws);
        const std::string report="{\n  \"kind\": \"ACTUAL_DLL_DX12_OFFLINE_HOST\",\n  \"pass\": "+std::to_string(passed)+",\n  \"fail\": "+std::to_string(failed)+",\n  \"frames\": "+std::to_string(frame)+",\n  \"actualDllDraws\": "+std::to_string(visibleDraws)+",\n  \"captureSource\": \"swapchain_gpu_readback\",\n  \"gameStarted\": false,\n  \"realTwoPcTest\": false\n}\n";
        FILE* output=nullptr; _wfopen_s(&output,(directory+L"actual-dll-dx12-host.json").c_str(),L"wb"); if(output) { fwrite(report.data(),1,report.size(),output); fclose(output); }
        std::printf("RESULT DllHostOverlay pass=%u fail=%u\n",passed,failed); fflush(stdout);
        // Deliberately end the disposable process with hooks resident. Do not
        // unload executable code while a compositor/input trampoline may use it.
        ExitProcess(failed?1U:0U);
    } catch(const std::exception& error) { std::printf("FAIL host_exception=%s\n",error.what()); fflush(stdout); ExitProcess(10); }
}
