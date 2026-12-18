// COM wrappers and native objects can coexist when capture starts mid-launch.
// Each callable target owns its trampoline. Never call a factory/queue trampoline
// discovered on one implementation with an object of a different implementation.
static constexpr unsigned kGraphicsRouteCount=4;
template<class Fn> struct GraphicsRoutes {
    void* targets[kGraphicsRouteCount]{};
    Fn originals[kGraphicsRouteCount]{};
};
static GraphicsRoutes<PresentFn> gPresentRoutes;
static GraphicsRoutes<Present1Fn> gPresent1Routes;
static GraphicsRoutes<ResizeBuffersFn> gResizeRoutes;
static GraphicsRoutes<ResizeBuffers1Fn> gResize1Routes;
static GraphicsRoutes<SetColorSpace1Fn> gColorRoutes;
static GraphicsRoutes<ExecFn> gExecuteRoutes;
static GraphicsRoutes<CreateSCForHwndFn> gFactoryRoutes;
static std::recursive_mutex gGraphicsRouteMx;
struct SwapchainQueueRoute{IDXGISwapChain3* swapchain;ID3D12CommandQueue* queue;};
static std::vector<SwapchainQueueRoute> gSwapchainQueueRoutes;
static std::vector<IDXGISwapChain3*> gPendingSwapchainRoutes;
static std::atomic<bool> gGraphicsRoutesReady{false};
static thread_local bool tCreatingGraphicsDummy=false;
static thread_local unsigned tGraphicsPresentDepth=0;
static bool InstallSwapchainRoutes(IDXGISwapChain1*,ID3D12CommandQueue*);
struct ObjectPresentRoute{
    void** table=nullptr;
    PresentFn present=nullptr;Present1Fn present1=nullptr;
};
static std::array<ObjectPresentRoute,16> gObjectPresentRoutes{};
static ID3D12CommandQueue* BoundPresentationQueue(IDXGISwapChain3* swapchain){
    std::lock_guard<std::recursive_mutex> lock(gGraphicsRouteMx);
    for(const auto& route:gSwapchainQueueRoutes)if(route.swapchain==swapchain)return route.queue;
    return nullptr;
}
static void BindPresentationQueue(IDXGISwapChain1* first,ID3D12CommandQueue* queue){
    IDXGISwapChain3* swapchain=nullptr;
    if(FAILED(first->QueryInterface(IID_PPV_ARGS(&swapchain))))return;
    std::lock_guard<std::recursive_mutex> lock(gGraphicsRouteMx);
    for(auto& route:gSwapchainQueueRoutes)if(route.swapchain==swapchain){
        queue->AddRef();route.queue->Release();route.queue=queue;swapchain->Release();return;
    }
    // Only a small set of active main/dummy swapchains exists. Retain each queue
    // while the process owns graphics hooks so later dummy destruction is safe.
    if(gSwapchainQueueRoutes.size()<16){
        queue->AddRef();gSwapchainQueueRoutes.push_back({swapchain,queue});
        if(!gGraphicsRoutesReady){swapchain->AddRef();gPendingSwapchainRoutes.push_back(swapchain);}
    }
    swapchain->Release();
}

struct GraphicsPresentScope {
    GraphicsPresentScope(){++tGraphicsPresentDepth;}
    ~GraphicsPresentScope(){--tGraphicsPresentDepth;}
};
template<unsigned Slot> static HRESULT STDMETHODCALLTYPE ObjectPresent(IDXGISwapChain3* sc,UINT sync,UINT flags){
    GraphicsPresentScope depth;
    if(!tCreatingGraphicsDummy&&tGraphicsPresentDepth==1&&!(flags&DXGI_PRESENT_TEST))OnPresent(sc);
    return gObjectPresentRoutes[Slot].present(sc,sync,flags);
}
template<unsigned Slot> static HRESULT STDMETHODCALLTYPE ObjectPresent1(IDXGISwapChain3* sc,UINT sync,UINT flags,const DXGI_PRESENT_PARAMETERS* params){
    GraphicsPresentScope depth;
    if(!tCreatingGraphicsDummy&&tGraphicsPresentDepth==1&&!(flags&DXGI_PRESENT_TEST))OnPresent(sc);
    return gObjectPresentRoutes[Slot].present1(sc,sync,flags,params);
}
static bool SetInterfaceMethod(void** method,void* replacement){
    MEMORY_BASIC_INFORMATION info{};DWORD protection=0;
    if(!VirtualQuery(method,&info,sizeof info)||!VirtualProtect(method,sizeof(void*),(info.Protect&0xf0)?PAGE_EXECUTE_READWRITE:PAGE_READWRITE,&protection))return false;
    InterlockedExchangePointer(reinterpret_cast<PVOID volatile*>(method),replacement);
    DWORD ignored=0;VirtualProtect(method,sizeof(void*),protection,&ignored);return true;
}
template<size_t... Slots> static constexpr auto ObjectPresentFunctions(std::index_sequence<Slots...>){return std::array<PresentFn,sizeof...(Slots)>{ObjectPresent<Slots>...};}
template<size_t... Slots> static constexpr auto ObjectPresent1Functions(std::index_sequence<Slots...>){return std::array<Present1Fn,sizeof...(Slots)>{ObjectPresent1<Slots>...};}
static void InstallInterfacePresentRoute(IUnknown* object,bool present1){
    static constexpr auto present=ObjectPresentFunctions(std::make_index_sequence<16>{});
    static constexpr auto presentOne=ObjectPresent1Functions(std::make_index_sequence<16>{});
    std::lock_guard<std::recursive_mutex> lock(gGraphicsRouteMx);
    void** table=*(void***)object;
    for(unsigned i=0;i<gObjectPresentRoutes.size();++i){
        auto& route=gObjectPresentRoutes[i];
        if(route.table&&route.table!=table)continue;
        if(!route.table){route.table=table;route.present=reinterpret_cast<PresentFn>(table[8]);
            if(!SetInterfaceMethod(table+8,reinterpret_cast<void*>(present[i])))Log("Present interface route unavailable");}
        if(present1&&!route.present1){route.present1=reinterpret_cast<Present1Fn>(table[22]);
            if(!SetInterfaceMethod(table+22,reinterpret_cast<void*>(presentOne[i])))Log("Present1 interface route unavailable");}
        return;
    }
    Log("Present interface implementation limit reached");
}
static void InstallObjectPresentRoute(IDXGISwapChain3* swapchain){
    // Change only the two public method cells. Native DXGI also uses private
    // virtual methods beyond the public interface, including its destructor.
    InstallInterfacePresentRoute(swapchain,true);
    IDXGISwapChain* base=nullptr;IDXGISwapChain1* first=nullptr;
    if(SUCCEEDED(swapchain->QueryInterface(IID_PPV_ARGS(&base)))){InstallInterfacePresentRoute(base,false);base->Release();}
    if(SUCCEEDED(swapchain->QueryInterface(IID_PPV_ARGS(&first)))){InstallInterfacePresentRoute(first,true);first->Release();}
}
template<unsigned Slot> static HRESULT STDMETHODCALLTYPE RoutedPresent(IDXGISwapChain3* sc,UINT sync,UINT flags){
    GraphicsPresentScope depth;
    if(!tCreatingGraphicsDummy&&tGraphicsPresentDepth==1&&!(flags&DXGI_PRESENT_TEST))OnPresent(sc);
    return gPresentRoutes.originals[Slot](sc,sync,flags);
}
template<unsigned Slot> static HRESULT STDMETHODCALLTYPE RoutedPresent1(IDXGISwapChain3* sc,UINT sync,UINT flags,const DXGI_PRESENT_PARAMETERS* params){
    GraphicsPresentScope depth;
    if(!tCreatingGraphicsDummy&&tGraphicsPresentDepth==1&&!(flags&DXGI_PRESENT_TEST))OnPresent(sc);
    return gPresent1Routes.originals[Slot](sc,sync,flags,params);
}
template<unsigned Slot> static HRESULT STDMETHODCALLTYPE RoutedResize(IDXGISwapChain3* sc,UINT n,UINT w,UINT h,DXGI_FORMAT format,UINT flags){
    const bool owned=OwnsSwapchain(sc);
    if(owned){ReleaseTargets();if(gCoreFailed)return FAILED(gGpuFaultCode)?gGpuFaultCode:E_FAIL;}
    const HRESULT result=gResizeRoutes.originals[Slot](sc,n,w,h,format,flags);
    Log("ResizeBuffers %ux%u fmt=%d -> 0x%08X",w,h,(int)format,(unsigned)result);
    if(owned&&format!=DXGI_FORMAT_UNKNOWN&&gCore.ready&&format!=gRtvFormat){
        Log("backbuffer format changed; overlay disabled until restart");gCoreFailed=true;
    }
    return result;
}
template<unsigned Slot> static HRESULT STDMETHODCALLTYPE RoutedResize1(IDXGISwapChain3* sc,UINT n,UINT w,UINT h,DXGI_FORMAT format,UINT flags,const UINT* mask,IUnknown*const* queues){
    const bool owned=OwnsSwapchain(sc);
    if(owned){ReleaseTargets();if(gCoreFailed)return FAILED(gGpuFaultCode)?gGpuFaultCode:E_FAIL;}
    const HRESULT result=gResize1Routes.originals[Slot](sc,n,w,h,format,flags,mask,queues);
    if(owned&&format!=DXGI_FORMAT_UNKNOWN&&gCore.ready&&format!=gRtvFormat){Log("backbuffer format changed; overlay disabled until restart");gCoreFailed=true;}
    return result;
}
template<unsigned Slot> static HRESULT STDMETHODCALLTYPE RoutedColor(IDXGISwapChain3* sc,DXGI_COLOR_SPACE_TYPE color){
    if(OwnsSwapchain(sc))gColorSpace=color;Log("SetColorSpace1 %d",(int)color);return gColorRoutes.originals[Slot](sc,color);
}
template<unsigned Slot> static void STDMETHODCALLTYPE RoutedExecute(ID3D12CommandQueue* queue,UINT count,ID3D12CommandList*const* lists){
    if(!tCreatingGraphicsDummy&&!gCore.ready&&queue->GetDesc().Type==D3D12_COMMAND_LIST_TYPE_DIRECT){
        tLastDirect=queue;
        if(!gQueue){gQueue=queue;Log("captured direct queue from ExecuteCommandLists: %p",queue);}
    }
    gExecuteRoutes.originals[Slot](queue,count,lists);
}
template<unsigned Slot> static HRESULT STDMETHODCALLTYPE RoutedFactory(IDXGIFactory2* factory,IUnknown* device,HWND hwnd,const DXGI_SWAP_CHAIN_DESC1* desc,const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fullscreen,IDXGIOutput* output,IDXGISwapChain1** swapchain){
    const HRESULT result=gFactoryRoutes.originals[Slot](factory,device,hwnd,desc,fullscreen,output,swapchain);
    if(!tCreatingGraphicsDummy&&SUCCEEDED(result)&&swapchain&&*swapchain){
        ID3D12CommandQueue* queue=nullptr;
        if(device&&SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&queue)))){
            if(!gCore.ready)gQueue=queue;
            BindPresentationQueue(*swapchain,queue);
            Log("captured actual swapchain %p; present=%p queue=%p execute=%p",*swapchain,(*(void***)*swapchain)[8],queue,(*(void***)queue)[10]);
            if(gGraphicsRoutesReady)InstallSwapchainRoutes(*swapchain,queue);
            queue->Release();
        }
    }
    return result;
}

template<class Fn> static bool AddGraphicsRoute(GraphicsRoutes<Fn>& routes,void* target,const Fn (&detours)[kGraphicsRouteCount],const char* name){
    if(!target)return false;
    std::lock_guard<std::recursive_mutex> lock(gGraphicsRouteMx);
    for(unsigned i=0;i<kGraphicsRouteCount;++i)if(routes.targets[i]==target)return true;
    for(unsigned i=0;i<kGraphicsRouteCount;++i)if(!routes.targets[i]){
        if(!Hook(target,(void*)detours[i],(void**)&routes.originals[i],name))return false;
        routes.targets[i]=target;return true;
    }
    Log("hook %s: implementation limit reached",name);return false;
}
static bool InstallFactoryRoute(IDXGIFactory2* factory){
    static const CreateSCForHwndFn detours[]={RoutedFactory<0>,RoutedFactory<1>,RoutedFactory<2>,RoutedFactory<3>};
    const bool ok=AddGraphicsRoute(gFactoryRoutes,(*(void***)factory)[15],detours,"IDXGIFactory2::CreateSwapChainForHwnd");
    if(!oCreateSCForHwnd)oCreateSCForHwnd=gFactoryRoutes.originals[0];
    return ok;
}
static bool InstallSwapchainRoutes(IDXGISwapChain1* first,ID3D12CommandQueue* queue){
    IDXGISwapChain3* swapchain=nullptr;
    if(!first||!queue||FAILED(first->QueryInterface(IID_PPV_ARGS(&swapchain))))return false;
    void** table=*(void***)swapchain;
    static const ExecFn execute[]={RoutedExecute<0>,RoutedExecute<1>,RoutedExecute<2>,RoutedExecute<3>};
    static const PresentFn present[]={RoutedPresent<0>,RoutedPresent<1>,RoutedPresent<2>,RoutedPresent<3>};
    static const Present1Fn present1[]={RoutedPresent1<0>,RoutedPresent1<1>,RoutedPresent1<2>,RoutedPresent1<3>};
    static const ResizeBuffersFn resize[]={RoutedResize<0>,RoutedResize<1>,RoutedResize<2>,RoutedResize<3>};
    static const ResizeBuffers1Fn resize1[]={RoutedResize1<0>,RoutedResize1<1>,RoutedResize1<2>,RoutedResize1<3>};
    static const SetColorSpace1Fn color[]={RoutedColor<0>,RoutedColor<1>,RoutedColor<2>,RoutedColor<3>};
    bool ok=AddGraphicsRoute(gExecuteRoutes,(*(void***)queue)[10],execute,"ID3D12CommandQueue::ExecuteCommandLists");
    ok=AddGraphicsRoute(gPresentRoutes,table[8],present,"IDXGISwapChain::Present")&&ok;
    ok=AddGraphicsRoute(gResizeRoutes,table[13],resize,"IDXGISwapChain::ResizeBuffers")&&ok;
    ok=AddGraphicsRoute(gPresent1Routes,table[22],present1,"IDXGISwapChain1::Present1")&&ok;
    ok=AddGraphicsRoute(gColorRoutes,table[38],color,"IDXGISwapChain3::SetColorSpace1")&&ok;
    ok=AddGraphicsRoute(gResize1Routes,table[39],resize1,"IDXGISwapChain3::ResizeBuffers1")&&ok;
    if(!oExec)oExec=gExecuteRoutes.originals[0];if(!oPresent)oPresent=gPresentRoutes.originals[0];
    if(!tCreatingGraphicsDummy)InstallObjectPresentRoute(swapchain);
    swapchain->Release();return ok;
}
static void FinishPendingSwapchainRoutes(){
    std::lock_guard<std::recursive_mutex> lock(gGraphicsRouteMx);
    gGraphicsRoutesReady=true;
    for(auto swapchain:gPendingSwapchainRoutes){
        if(auto queue=BoundPresentationQueue(swapchain))InstallSwapchainRoutes(swapchain,queue);
        InstallObjectPresentRoute(swapchain); // Pending objects are actual game swapchains.
        swapchain->Release();
    }
    gPendingSwapchainRoutes.clear();
}
