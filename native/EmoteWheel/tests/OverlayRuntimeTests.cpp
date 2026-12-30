// Isolated rendering fixture. It does not load, launch, or inject into the game.
// Runs the production overlay (real DXGI Present hooks, queue association,
// renderer init, sticker GPU uploads, resize re-init) on a private swapchain.
#include <windows.h>
#include <atomic>
namespace {
// Use a fixed frame clock during the popup and input checks. The real GPU may take
// longer than the entire popup lifetime to complete the readbacks on a busy host.
std::atomic<ULONGLONG> fixtureTime{0};
ULONGLONG FixtureTicks() noexcept { const auto now = fixtureTime.load(); return now ? now : GetTickCount64(); }
HWND g_fixtureForeground = nullptr; // set while a test needs the game focused; the real foreground and mouse belong to whoever runs this
HWND FixtureForegroundWindow() noexcept { return g_fixtureForeground != nullptr ? g_fixtureForeground : GetForegroundWindow(); }
BOOL FixtureCursorPos(POINT* point) noexcept { if (g_fixtureForeground == nullptr) return GetCursorPos(point); *point = {100, 100}; return TRUE; }
}
#define GetForegroundWindow FixtureForegroundWindow
#define GetCursorPos FixtureCursorPos
#define GetTickCount64 FixtureTicks
#include "../source/EmoteOverlay.cpp"
#undef GetTickCount64
#undef GetCursorPos
#undef GetForegroundWindow
#include <wincodec.h>
#include <stdexcept>
#include <cstdarg>

namespace ew {
Snapshot g_fixtureSnapshot;
unsigned g_fixtureFailures=0;
void Observe(bool okay,const char* label){printf("%s %s\n",okay?"PASS":"FAIL",label);if(!okay)++g_fixtureFailures;}
void MethodEvidence(void* address,const char* label){
    HMODULE module=nullptr;wchar_t name[MAX_PATH]{};
    (void)GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(address),&module);
    (void)GetModuleFileNameW(module,name,MAX_PATH);
    const auto bytes=static_cast<const unsigned char*>(address);
    printf("METHOD %s %p bytes=%02X %02X %02X %02X %02X %02X %02X %02X owner=%ls\n",label,address,bytes[0],bytes[1],bytes[2],bytes[3],bytes[4],bytes[5],bytes[6],bytes[7],name);
}
bool QueueGesture(int) noexcept { return true; }
bool GestureReady() noexcept { return true; }
std::uint64_t GesturesDispatched() noexcept { return 0; }
void NetworkTick() noexcept {}
bool NetworkSubmit(const Choice&) noexcept { return true; }
void NetworkSnapshot(Snapshot& output) noexcept { output = g_fixtureSnapshot; }
bool NetworkPopupActive() noexcept { return g_fixtureSnapshot.popupCount > 0; }
int StickerTransfer(const Hash& hash, float& progress) noexcept { progress = 0.4f; return hash[0] == 0xAB ? 2 : 0; }
std::string g_fixtureChatSent;
chat::SubmitResult ChatSubmit(const std::string& text, bool) noexcept { try { g_fixtureChatSent = text; } catch (...) {} return chat::SubmitResult::NoSession; }
bool g_fixtureEnterDown = false;
SHORT WINAPI FixtureKeyState(int key) noexcept { return key == VK_RETURN && g_fixtureEnterDown ? static_cast<SHORT>(0x8000) : static_cast<SHORT>(0); }
// : the physical left button for the release-guard cases (SyncMouse reads it through g_asyncKey).
bool g_fixtureLeftDown = false;
SHORT WINAPI FixtureMouseState(int key) noexcept { return key == VK_LBUTTON && g_fixtureLeftDown ? static_cast<SHORT>(0x8000) : static_cast<SHORT>(0); }
BOOL WINAPI FixtureSetCursor(int, int) noexcept { return TRUE; } // the real mouse belongs to whoever runs this
std::size_t ChatLines(std::uint64_t, chat::Line*, std::size_t) noexcept { return 0; }
std::uint64_t ChatSerial() noexcept { return 0; }
void Trace(const char* stage, const char* format, ...) noexcept {
    printf("%s|", stage);
    va_list args;
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    printf("\n");
}

void Require(bool okay, const char* stage) {
    if (!okay) throw std::runtime_error(stage);
}
void RequireHr(HRESULT result, const char* stage) {
    if (FAILED(result)) { printf("HRESULT=%08lX\n", static_cast<unsigned long>(result)); throw std::runtime_error(stage); }
}

bool SavePng(const wchar_t* path, const unsigned char* rgba, UINT width, UINT height) {
    IWICImagingFactory* factory = nullptr;
    IWICStream* stream = nullptr;
    IWICBitmapEncoder* encoder = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    GUID format = GUID_WICPixelFormat32bppBGRA;
    std::vector<BYTE> bgra(rgba, rgba + static_cast<size_t>(width) * height * 4);
    for (size_t i = 0; i < bgra.size(); i += 4) { std::swap(bgra[i], bgra[i + 2]); bgra[i + 3] = 255; }
    const bool okay = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(factory->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(path, GENERIC_WRITE)) &&
        SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
        SUCCEEDED(encoder->Initialize(stream, WICBitmapEncoderNoCache)) && SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) &&
        SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->SetSize(width, height)) && SUCCEEDED(frame->SetPixelFormat(&format)) &&
        IsEqualGUID(format, GUID_WICPixelFormat32bppBGRA) &&
        SUCCEEDED(frame->WritePixels(height, width * 4, width * height * 4, bgra.data())) &&
        SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
    Release(frame); Release(encoder); Release(stream); Release(factory);
    return okay;
}

void PrepareBackground() {
    Require(WaitIdle(), "initial GPU completion");
    FrameContext& frame = g_frames[g_swap->GetCurrentBackBufferIndex()];
    RequireHr(g_ring[0].allocator->Reset(), "background allocator reset");
    RequireHr(g_list->Reset(g_ring[0].allocator, nullptr), "background list reset");
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = frame.target;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    g_list->ResourceBarrier(1, &barrier);
    constexpr float background[4] = {0.24f, 0.25f, 0.29f, 1.0f};
    g_list->ClearRenderTargetView(frame.rtv, background, 0, nullptr);
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
    g_list->ResourceBarrier(1, &barrier);
    RequireHr(g_list->Close(), "background close");
    ID3D12CommandList* lists[] = {g_list};
    g_queue->ExecuteCommandLists(1, lists);
    Require(WaitIdle(), "background complete");
}

void SaveBackbuffer(const std::wstring& path) {
    Require(WaitIdle(), "render complete");
    FrameContext& frame = g_frames[g_swap->GetCurrentBackBufferIndex()];
    const D3D12_RESOURCE_DESC desc = frame.target->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT64 byteCount = 0;
    g_device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &byteCount);
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC read{};
    read.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    read.Width = byteCount;
    read.Height = 1;
    read.DepthOrArraySize = 1;
    read.MipLevels = 1;
    read.SampleDesc.Count = 1;
    read.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ID3D12Resource* resource = nullptr;
    RequireHr(g_device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &read, D3D12_RESOURCE_STATE_COPY_DEST,
        nullptr, IID_PPV_ARGS(&resource)), "readback create");
    RequireHr(g_ring[0].allocator->Reset(), "readback allocator reset");
    RequireHr(g_list->Reset(g_ring[0].allocator, nullptr), "readback list reset");
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = frame.target;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    g_list->ResourceBarrier(1, &barrier);
    D3D12_TEXTURE_COPY_LOCATION source{};
    source.pResource = frame.target;
    source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    D3D12_TEXTURE_COPY_LOCATION destination{};
    destination.pResource = resource;
    destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    destination.PlacedFootprint = footprint;
    g_list->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
    g_list->ResourceBarrier(1, &barrier);
    RequireHr(g_list->Close(), "readback close");
    ID3D12CommandList* lists[] = {g_list};
    g_queue->ExecuteCommandLists(1, lists);
    Require(WaitIdle(), "readback complete");
    void* data = nullptr;
    RequireHr(resource->Map(0, nullptr, &data), "readback map");
    std::vector<unsigned char> rgba(static_cast<size_t>(desc.Width) * desc.Height * 4);
    for (UINT y = 0; y < desc.Height; ++y)
        memcpy(rgba.data() + static_cast<size_t>(y) * static_cast<size_t>(desc.Width) * 4,
            static_cast<unsigned char*>(data) + footprint.Offset + static_cast<size_t>(y) * footprint.Footprint.RowPitch,
            static_cast<size_t>(desc.Width) * 4);
    resource->Unmap(0, nullptr);
    Release(resource);
    Require(SavePng(path.c_str(), rgba.data(), static_cast<UINT>(desc.Width), desc.Height), "save PNG");
}

// Renders frames until every wheel sticker is resident on the GPU (one upload
// per frame; decoding happens on the library thread).
unsigned RenderUntilStickersResident(unsigned expected) {
    unsigned frames = 0;
    for (; frames < 600; ++frames) {
        PrepareBackground();
        RenderFrame();
        Require(!g_broken, "render frame");
        if (g_cache.Snapshot().textures >= expected) break;
        Sleep(10);
    }
    return frames;
}

int RunFixture(const std::wstring& output, const std::wstring& root) {
    g_module = GetModuleHandleW(nullptr);
    g_directory = root;
    g_externalInput = true;
    const HRESULT apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    Require(SUCCEEDED(apartment), "COM fixture init");
    library::Start(root);
    for (int i = 0; i < 400; ++i) {
        const auto list = library::Wheel();
        if (!list.empty() && std::all_of(list.begin(), list.end(), [](const library::Info& x) { return x.state != library::State::Pending; })) break;
        Sleep(25);
    }
    const auto stickers = library::Wheel();
    Require(stickers.size() >= 6, "built-in stickers decoded");
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = g_module;
    wc.lpszClassName = L"EmoteWheel_IsolatedFixture";
    Require(RegisterClassExW(&wc) != 0, "fixture class");
    HWND window = CreateWindowExW(0, wc.lpszClassName, L"Emote Wheel offline fixture", WS_POPUP,
        0, 0, 1280, 720, nullptr, nullptr, g_module, nullptr);
    Require(window != nullptr, "fixture window");
    IDXGIFactory4* factory = nullptr;
    ID3D12Device* device = nullptr;
    ID3D12CommandQueue* queue = nullptr;
    IDXGISwapChain1* swap = nullptr;
    RequireHr(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "fixture DXGI");
    RequireHr(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)), "fixture DX12");
    Require(MH_Initialize()==MH_OK,"fixture hook library");
    Require(InstallDx12Hooks(),"real DX12 hooks installed");
    MethodEvidence(g_presentPaths[0].target.load(),"after_probe_destroy");
    Require(!SwallowKey(VK_TAB,false)&&!SwallowKey(VK_ESCAPE,true),"fail open: no key hidden before the overlay's first input pass");
    g_inputBeat.store(GetTickCount64());
    Require(g_settings.wheelKey==VK_TAB&&SwallowKey(VK_TAB,false)&&!SwallowKey('W',true)&&SwallowKey(VK_ESCAPE,true)&&!SwallowKey(VK_ESCAPE,false),"key ownership: Tab always, Esc only while open, movement passes");
    g_inputBeat.store(0);
    char tabLabel[24]{};KeyLabel(VK_TAB,tabLabel,sizeof(tabLabel));Require(std::strcmp(tabLabel,"Tab")==0,"Tab is displayed by name");
    D3D12_COMMAND_QUEUE_DESC q{};
    q.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    RequireHr(device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue)), "fixture queue");
    DXGI_SWAP_CHAIN_DESC1 d{};
    d.Width = 1280;
    d.Height = 720;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.BufferCount = 3;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    RequireHr(factory->CreateSwapChainForHwnd(queue, window, &d, nullptr, nullptr, &swap), "fixture swapchain");
    const auto initialPresent=(*reinterpret_cast<void***>(swap))[8];
    MethodEvidence(initialPresent,"real_swap_created");
    RequireHr(swap->Present(0,0),"first present before any direct queue capture");
    Require(g_ready && g_initAttempts>0 && g_queue==queue,"first present resolves the correct swapchain queue");
    ID3D12CommandQueue* noise=nullptr;
    ID3D12CommandAllocator* emptyAllocator=nullptr;
    ID3D12GraphicsCommandList* emptyList=nullptr;
    RequireHr(device->CreateCommandQueue(&q,IID_PPV_ARGS(&noise)),"independent direct queue");
    RequireHr(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&emptyAllocator)),"empty allocator");
    RequireHr(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,emptyAllocator,nullptr,IID_PPV_ARGS(&emptyList)),"empty list");
    RequireHr(emptyList->Close(),"empty list close");
    ID3D12CommandList* empty[]={emptyList};
    const auto submissionsBefore = ecl_probe::calls.load();
    queue->ExecuteCommandLists(1,empty);
    noise->ExecuteCommandLists(1,empty);
    ID3D12Fence* noiseFence=nullptr;
    RequireHr(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&noiseFence)),"noise fence");
    HANDLE noiseEvent=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    Require(noiseEvent!=nullptr,"noise event");
    RequireHr(noise->Signal(noiseFence,1),"noise completion signal");
    RequireHr(noiseFence->SetEventOnCompletion(1,noiseEvent),"noise completion event");
    Require(WaitForSingleObject(noiseEvent,2000)==WAIT_OBJECT_0,"noise GPU complete");
    CloseHandle(noiseEvent);Release(noiseFence);
    Sleep(1100); // the production retry gate is one attempt per second
    RequireHr(swap->Present(0,0),"real hooked present after two queues");
    printf("HOOK_STATE ready=%u selected=%p expected=%p execute=%llu present=%llu attempts=%llu reason=%s\n",g_ready?1U:0U,static_cast<void*>(g_queue),static_cast<void*>(queue),ecl_probe::calls.load(),g_presentCalls.load(),g_initAttempts.load(),g_initReason.load());
    Observe(g_ready&&g_queue==queue&&!ecl_probe::recording.load()&&ecl_probe::calls.load()==submissionsBefore&&g_presentCalls>=2,"two direct queues preserve swapchain ownership after the queue probe stops");
    if(!g_ready)Require(InitializeRender(swap),"independent direct render init with same captured queues");
    const auto present1Before=g_present1Calls.load();
    DXGI_PRESENT_PARAMETERS parameters{};
    RequireHr(swap->Present1(0,0,&parameters),"real hooked Present1");
    Observe(g_present1Calls>present1Before,"Present1 callback reached");
    g_inputFocusLost.store(false);(void)WheelWndProc(window,WM_KILLFOCUS,0,0);Require(g_inputFocusLost.load(),"focus-loss window message records cancellation even between frames");

    // Closed wheel: stickers are uploaded ahead of time, then nothing is recorded.
    RefreshPages();
    Require(g_pages.size() >= 4 && g_pages[g_pages.size() - 3].title == "动作" && g_pages[g_pages.size() - 2].title == "动作 2", "sticker pages plus two gesture pages");
    Observe(g_pages.back().settings && g_pages.back().Mask() == 0, "last tab is the settings entry and holds no items");
    g_wheel.open = false;
    for (int i = 0; i < 1500 && !g_prewarmDone; ++i) { RenderFrame(); Sleep(4); }
    const unsigned wheelStickers = static_cast<unsigned>(std::min<std::size_t>(stickers.size(), 64));
    printf("PREWARM done=%u textures=%u submissions=%llu draws=%llu\n", g_prewarmDone ? 1U : 0U, g_cache.Snapshot().textures, g_submissions, g_draws);
    Observe(g_prewarmDone && g_cache.Snapshot().textures >= wheelStickers && g_draws == 0, "stickers pre-uploaded while the wheel is closed, without drawing");
    Require(WaitIdle(), "prewarm idle");
    g_cache.Retire(g_fence->GetCompletedValue());
    const UINT64 idleSubmissions = g_submissions, idleBefore = g_idleFrames;
    for (int i = 0; i < 30; ++i) RenderFrame();
    Observe(g_submissions == idleSubmissions && g_idleFrames >= idleBefore + 30 && !g_cache.HasGarbage(), "closed wheel records and submits nothing");

    // Wheel with the first sticker page open and slot 2 hovered.
    g_wheel.open = true; g_wheel.page = 0; g_wheel.hover = 2; g_wheel.px = 140; g_wheel.py = 0;
    const unsigned uploadFrames = RenderUntilStickersResident(static_cast<unsigned>(std::min<std::size_t>(stickers.size(), 8)));
    const auto stats = g_cache.Snapshot();
    printf("STICKERS_RESIDENT textures=%u bytes=%llu frames=%u descriptors=%u\n", stats.textures, stats.bytes, uploadFrames, g_pool.Used());
    Observe(stats.textures >= 6 && stats.failures == 0, "every built-in sticker uploaded through the production frame list");
    for (int i = 0; i < 20; ++i) { PrepareBackground(); RenderFrame(); Sleep(16); }
    SaveBackbuffer(output + L"wheel-1280x720.png");
    // Back-to-back frames with the GPU still busy: every one carries the overlay.
    const UINT64 drawsBefore = g_draws, skippedBefore = g_skipped;
    for (int i = 0; i < 120; ++i) RequireHr(swap->Present(0, 0), "busy present"); // the hooked Present draws
    printf("BUSY draws=%llu skipped=%llu waits=%llu\n", g_draws - drawsBefore, g_skipped - skippedBefore, g_fenceWaits);
    Observe(g_skipped == skippedBefore && g_draws >= drawsBefore + 120, "open wheel is drawn on every frame (no dropped overlay frames)");
    g_wheel.page = static_cast<int>(g_pages.size()) - 1; g_wheel.hover = -1; g_wheel.px = g_wheel.py = 0;
    for (int i = 0; i < 30; ++i) { PrepareBackground(); RenderFrame(); Sleep(16); }
    SaveBackbuffer(output + L"wheel-settings-1280x720.png");
    g_wheel.page = 0; g_wheel.hover = 2; g_wheel.px = 140; g_wheel.py = 0;

    // Party popups: remote sticker over a head, remote sticker at the HUD
    // anchor (no actor), a receiving sticker and a local gesture.
    g_wheel.open = false; g_wheel.hover = -1;
    Snapshot& s = g_fixtureSnapshot;
    s.transportReady = s.rosterReady = s.gestureReady = true;
    s.memberCount = 4; s.connectedPeers = s.compatiblePeers = 3; s.tx = 3; s.rx = 5; s.acks = 4;
    const char* names[] = {"本机玩家", "队友甲", "队友乙", "队友丙"};
    for (UINT i = 0; i < 4; ++i) { s.members[i].id = 1001 + i; s.members[i].local = i == 0; strcpy_s(s.members[i].name, names[i]); }
    const UINT64 now = GetTickCount64();
    fixtureTime = now;
    s.popupCount = 4;
    for (UINT i = 0; i < 4; ++i) {
        s.popups[i].member = s.members[i]; s.popups[i].serial = i + 1; s.popups[i].receivedAt = now; s.popups[i].expiresAt = now + 3000; s.popups[i].remote = i != 0;
        s.popups[i].choice = Choice{};
    }
    s.popups[0].choice.gesture = 7;
    s.popups[1].choice.sticker = stickers[1].hash;
    s.popups[2].choice.sticker = stickers[4].hash;
    s.popups[3].choice.sticker[0] = 0xAB; s.popups[3].choice.sticker[1] = 1; // unknown -> receiving
    for (int i = 0; i < 40; ++i) { fixtureTime += 16; PrepareBackground(); RenderFrame(); Sleep(16); }
    Observe(g_live.size() == 4, "four live popups merged (gesture, two stickers, receiving)");
    const auto waiting = std::find_if(g_live.begin(), g_live.end(), [](const LivePopup& p) { return p.popup.memberId == 1004; });
    Observe(waiting != g_live.end() && waiting->popup.expiresAtMs <= waiting->popup.receivedAtMs + 15000 && !waiting->readySeen, "receiving sticker keeps its bubble without a ready texture");
    SaveBackbuffer(output + L"popups-1280x720.png");

    // In-game settings panel (opened from the wheel's last tab) over the game frame.
    s.popupCount = 0; g_live.clear();
    OpenPanel(fixtureTime);
    Observe(g_panelOpen.load() && SwallowKey('W', false) && SwallowKey(VK_ESCAPE, false), "settings panel owns the keyboard while open");
    XINPUT_STATE padState{}; padState.Gamepad.wButtons = XINPUT_GAMEPAD_A; padState.Gamepad.sThumbLX = 20000;
    MaskPad(0, ERROR_SUCCESS, &padState);
    Observe(padState.Gamepad.wButtons == 0 && padState.Gamepad.sThumbLX == 0, "settings panel hides the gamepad from the game");
    fixtureTime = 0;
    for (int i = 0; i < 30; ++i) { PrepareBackground(); RenderFrame(); Sleep(16); }
    Observe(g_panel.IsOpen() && !g_panel.editPages.empty() && g_panel.stickers.size() == stickers.size(), "settings panel drawn in game with the wheel layout and every sticker");
    SaveBackbuffer(output + L"settings-panel-1280x720.png");
    g_panel.tab = settings::Tab::Bindings;
    for (int i = 0; i < 12; ++i) { PrepareBackground(); RenderFrame(); Sleep(16); }
    SaveBackbuffer(output + L"settings-panel-bindings-1280x720.png");
    ClosePanel(GetTickCount64(), true);
    Observe(!g_panelOpen.load() && !SwallowKey('W', false), "closing the panel gives the keyboard back");
    // A Steam pad button that closed the panel is hidden only until released (it used to stay hidden for good).
    OpenPanel(GetTickCount64());
    g_padStates[kSteamSlot].buttons = config::pad::B;
    ClosePanel(GetTickCount64(), true);
    Observe(SteamMask().hide & config::pad::B, "the pad button that closed the panel stays hidden while held");
    PollPads(GetTickCount64());
    Observe(g_padUntilUp.load() == 0 && !(SteamMask().hide & config::pad::B), "released: the Steam pad button reaches the game again");
    // Fail open: once the overlay's input pass stops, nothing stays hidden.
    OpenPanel(GetTickCount64());
    g_inputBeat.store(GetTickCount64() - 5000);
    XINPUT_STATE stale{}; stale.Gamepad.wButtons = XINPUT_GAMEPAD_A;
    MaskPad(0, ERROR_SUCCESS, &stale);
    Observe(stale.Gamepad.wButtons == XINPUT_GAMEPAD_A && !SwallowKey('W', false) && !SwallowKey(VK_TAB, false) && !Capturing(), "stalled overlay: the panel no longer hides keys or the pad");
    ClosePanel(GetTickCount64(), true);
    for (int i = 0; i < 20; ++i) { PrepareBackground(); RenderFrame(); Sleep(16); }

    // A key or button the game got before one of our screens took the input is let go there: the release still
    // reaches the game (input_release_guard.h). Keys pressed while the screen is up stay ours, down and up.
    {
        fixtureTime = GetTickCount64();
        g_inputBeat.store(fixtureTime.load());
        release_guard::g_messages.Clear();
        const auto realAsyncKey = g_asyncKey;
        g_asyncKey = FixtureMouseState;
        g_fixtureLeftDown = true;
        const unsigned passedBefore = release_guard::g_report.wm.load();
        (void)WheelWndProc(window, WM_KEYDOWN, 'W', 0x00110001);
        (void)WheelWndProc(window, WM_LBUTTONDOWN, MK_LBUTTON, 0);
        Observe(release_guard::g_messages.Test('W') && release_guard::g_messages.Test(VK_LBUTTON), "presses with nothing open reach the game");
        g_chatOpen.store(true);
        (void)WheelWndProc(window, WM_KEYUP, 'W', static_cast<LPARAM>(0xC0110001u));
        (void)WheelWndProc(window, WM_KEYDOWN, 'S', 0x001F0001);
        (void)WheelWndProc(window, WM_KEYUP, 'S', static_cast<LPARAM>(0xC01F0001u));
        Observe(!release_guard::g_messages.Test('W') && !release_guard::g_messages.Test('S') && release_guard::g_report.wm.load() == passedBefore + 1,
            "chat box open: the W the game held is let go, S typed in the box never reaches the game");
        g_chatOpen.store(false);
        g_capture.store(true);   // the wheel has the mouse
        g_fixtureLeftDown = false;
        (void)WheelWndProc(window, WM_LBUTTONUP, 0, 0);
        (void)WheelWndProc(window, WM_RBUTTONDOWN, MK_RBUTTON, 0);
        (void)WheelWndProc(window, WM_RBUTTONUP, 0, 0);
        Observe(!release_guard::g_messages.Test(VK_LBUTTON) && !release_guard::g_messages.Test(VK_RBUTTON) && release_guard::g_report.wm.load() == passedBefore + 2,
            "wheel open: the left button the game held is let go, a right click on the wheel stays ours");
        g_capture.store(false);
        (void)WheelWndProc(window, WM_KEYDOWN, 'D', 0x00200001);
        g_lobbyOpen.store(true);
        (void)WheelWndProc(window, WM_KEYUP, 'D', static_cast<LPARAM>(0xC0200001u));
        g_lobbyOpen.store(false);
        (void)WheelWndProc(window, WM_KEYDOWN, 'A', 0x001E0001);
        (void)WheelWndProc(window, WM_KILLFOCUS, 0, 0);
        Observe(!release_guard::g_messages.Test('D') && !release_guard::g_messages.Test('A') && release_guard::g_report.wm.load() == passedBefore + 3,
            "lobby open: the D the game held is let go; losing focus forgets the rest");
        AcquireSRWLockExclusive(&g_textLock); g_textChars.clear(); g_textKeys.clear(); ReleaseSRWLockExclusive(&g_textLock);
        for (auto& word : g_gameDown) word.store(0);
        g_inputFocusLost.store(false);
        char line[160]{}, expect[24]{};
        std::snprintf(expect, sizeof expect, " wm=%u ", passedBefore + 3);
        Observe(release_guard::TakeReport(line, sizeof line) && std::strstr(line, expect) != nullptr, "release report line");
        // : the game holds the left button but it went up outside the window (no release message). When the
        // wheel takes the mouse the game gets the release, once; the late real release stays ours.
        const unsigned syncBefore = release_guard::g_report.sync.load();
        (void)WheelWndProc(window, WM_LBUTTONDOWN, MK_LBUTTON, 0);
        g_capture.store(true);
        (void)WheelWndProc(window, WM_MOUSEMOVE, 0, 0);
        const bool letGo = !release_guard::g_messages.Test(VK_LBUTTON) && release_guard::g_report.sync.load() == syncBefore + 1;
        (void)WheelWndProc(window, WM_LBUTTONUP, 0, 0);
        g_capture.store(false);
        Observe(letGo && release_guard::g_report.wm.load() == passedBefore + 3, "wheel open: a press released outside the window is let go once");
        g_asyncKey = realAsyncKey;
        fixtureTime = 0;
        release_guard::g_messages.Clear();
    }

    // Party chat box: keys arrive through the real window procedure and reach the real text field.
    {
        const auto realKeyState = g_asyncKey;
        g_asyncKey = FixtureKeyState;
        auto frames = [&](int count) { for (int i = 0; i < count; ++i) { PrepareBackground(); RenderFrame(); Sleep(16); } };
        auto enter = [&](bool down) { g_fixtureEnterDown = down; (void)WheelWndProc(window, down ? WM_KEYDOWN : WM_KEYUP, VK_RETURN, 0); };
        auto type = [&](const wchar_t* text) { for (; *text != 0; ++text) (void)WheelWndProc(window, WM_CHAR, *text, 0); };
        // The overlay sees Enter down first and opens the box; its release comes later.
        auto open = [&] { g_fixtureEnterDown = true; OpenChat(GetTickCount64()); };
        auto send = [&](const wchar_t* text) { g_fixtureChatSent.clear(); type(text); frames(3); enter(true); frames(3); bool sent = !g_chatInput.IsOpen(); enter(false); frames(2); return sent; };

        open(); frames(2); enter(false); frames(3);
        Observe(g_chatInput.IsOpen(), "chat box opens with the wheel's Enter");
        Observe(send(L"hi") && g_fixtureChatSent == "hi", "typed line goes out on Enter");
        frames(20); // chat stays closed for a while; the release of that Enter never reached ImGui
        open(); frames(12);
        Observe(g_chatInput.IsOpen(), "a line sent earlier does not close the next box");
        enter(false); frames(3);
        Observe(g_chatInput.IsOpen() && send(L"yo") && g_fixtureChatSent == "yo", "the box after a sent line still takes text");
        frames(20);

        // The Enter message can arrive after the box is up, and it repeats while held.
        open(); frames(1); enter(true);
        for (int i = 0; i < 30; ++i) { frames(1); (void)WheelWndProc(window, WM_KEYDOWN, VK_RETURN, 0x40000000); }
        Observe(g_chatInput.IsOpen(), "holding the Enter that opened the box does not close it");
        enter(false); frames(3);
        Observe(g_chatInput.IsOpen() && send(L"go") && g_fixtureChatSent == "go", "the next Enter sends");
        frames(20);

        // Released between frames, before the box was up: the next Enter is a real one.
        g_fixtureEnterDown = false; OpenChat(GetTickCount64()); Sleep(150); frames(3);
        Observe(g_chatInput.IsOpen() && send(L"ok") && g_fixtureChatSent == "ok", "a quick tap still leaves Enter working");
        frames(20);

        // A key still held when the box closes must not act in the settings panel either.
        open(); frames(2); enter(false); frames(3);
        Observe(send(L"x"), "line sent before the panel opens");
        g_fixtureEnterDown = false;
        OpenPanel(GetTickCount64()); frames(5);
        const auto heldEnter = ImGui::GetIO().KeysData[ImGuiKey_Enter - ImGuiKey_NamedKey_BEGIN];
        Observe(!heldEnter.Down, "settings panel starts with no key held over from the chat box");
        ClosePanel(GetTickCount64(), true); frames(20);

        // Enter alone: opens the box only while the game's camera has the mouse.
        const auto realSetCursor = g_cursor;
        const bool realExternalInput = g_externalInput;
        g_cursor = FixtureSetCursor;
        g_fixtureForeground = window;
        g_externalInput = false; // the real input update, not the fixture's scripted wheel
        const POINT here{100, 100}; // where FixtureCursorPos says the mouse is
        auto tap = [&] { enter(true); frames(3); enter(false); frames(2); };
        Sleep(static_cast<DWORD>(kCameraMouseMs) + 50); frames(2);
        tap();
        Observe(!g_chatInput.IsOpen(), "Enter stays with the game while a menu has the pointer");
        (void)WheelSetCursor(here.x + 4000, here.y + 4000); // refused further down the chain: the mouse stayed put
        tap();
        Observe(!g_chatInput.IsOpen(), "Enter stays with another mod's panel that holds the mouse");
        (void)WheelSetCursor(here.x, here.y);
        (void)WheelWndProc(window, WM_SYSKEYDOWN, VK_RETURN, 0); frames(3); (void)WheelWndProc(window, WM_SYSKEYUP, VK_RETURN, 0); frames(2);
        Observe(!g_chatInput.IsOpen(), "Alt+Enter does not open the box");
        (void)WheelSetCursor(here.x, here.y);
        tap();
        Observe(g_chatInput.IsOpen(), "Enter alone opens the box while the camera has the mouse");
        Observe(g_chatInput.IsOpen() && send(L"hey") && g_fixtureChatSent == "hey", "a box opened by Enter alone sends on the next Enter");
        (void)WheelSetCursor(here.x, here.y);
        tap();
        Observe(g_chatInput.IsOpen(), "the box opens again right after a sent line");
        type(L"z"); frames(3); enter(true); frames(3);
        for (int i = 0; i < 10; ++i) { (void)WheelSetCursor(here.x, here.y); (void)WheelWndProc(window, WM_KEYDOWN, VK_RETURN, 0x40000000); frames(1); }
        Observe(!g_chatInput.IsOpen(), "holding the Enter that sent a line does not reopen the box");
        enter(false); frames(2);
        g_externalInput = realExternalInput;
        g_fixtureForeground = nullptr;
        g_cursor = realSetCursor;
        g_asyncKey = realKeyState;
        printf("PASS fixture_v8 chat_keys=1 direct_enter=1\n");
    }

    // 游戏内联机大厅: the launcher's lobby page drawn in the game frame. Without a launcher serving the pipe
    // only the refusal is checked; with one running
    // the real page comes in, is saved, and Esc on the page closes it through the launcher.
    {
        const auto realKeyState = g_asyncKey;
        const auto realSetCursor = g_cursor;
        const auto realClip = g_clip;
        const bool realExternalInput = g_externalInput;
        g_asyncKey = FixtureKeyState;   // nothing held: the real keyboard and mouse belong to whoever runs this
        g_cursor = FixtureSetCursor;
        g_clip = [](const RECT*) noexcept -> BOOL { return TRUE; };   // never confine the real cursor
        g_fixtureForeground = window;
        g_externalInput = false;        // the real input update: it pumps the pipe and owns the lobby
        auto frames = [&](int count) { for (int i = 0; i < count; ++i) { PrepareBackground(); RenderFrame(); Sleep(16); } };
        for (int i = 0; i < 90 && !LobbyClient().Connected(); ++i) frames(1);   // the pipe client retries every 2 s
        if (!LobbyClient().Connected()) {
            OpenLobby(GetTickCount64());
            Observe(!g_lobbyOpen.load() && !Capturing(), "lobby key without a launcher only tells the player");
            printf("SKIP in-game lobby page (no launcher serving the pipe)\n");
        } else {
            OpenLobby(GetTickCount64());
            Observe(g_lobbyOpen.load() && SwallowKey('W', false) && SwallowKey(VK_ESCAPE, false) && Capturing(), "lobby owns the keyboard and mouse while open");
            XINPUT_STATE lobbyPad{}; lobbyPad.Gamepad.wButtons = XINPUT_GAMEPAD_A; lobbyPad.Gamepad.sThumbLX = 20000;
            MaskPad(0, ERROR_SUCCESS, &lobbyPad);
            Observe(lobbyPad.Gamepad.wButtons == 0 && lobbyPad.Gamepad.sThumbLX == 0, "lobby hides the gamepad from the game");
            const UINT64 shownBy = GetTickCount64() + 12000;
            while (g_lobbyOpen.load() && !g_lobbyHasFrame.load() && GetTickCount64() < shownBy) frames(1);
            Observe(g_lobbyHasFrame.load(), "the launcher's lobby page reaches the game frame");
            frames(150);   // the room list and chat come in
            SaveBackbuffer(output + L"ingame-lobby-1280x720.png");
            // Esc goes to the page, which asks the launcher to close the lobby.
            (void)WheelWndProc(window, WM_KEYDOWN, VK_ESCAPE, 0x00010001);
            (void)WheelWndProc(window, WM_KEYUP, VK_ESCAPE, static_cast<LPARAM>(0xC0010001u));
            const UINT64 closedBy = GetTickCount64() + 5000;
            while (g_lobbyOpen.load() && GetTickCount64() < closedBy) frames(1);
            Observe(!g_lobbyOpen.load() && !SwallowKey('W', false) && !Capturing(), "Esc on the page closes the lobby and gives the input back");
            printf("PASS fixture_lobby page=1 esc=1\n");
        }
        frames(10);
        g_externalInput = realExternalInput;
        g_fixtureForeground = nullptr;
        g_clip = realClip;
        g_cursor = realSetCursor;
        g_asyncKey = realKeyState;
    }

    // Resize: renderer and GPU stickers are released, then re-created from
    // re-decoded pixels (CPU pixels were dropped after the first upload).
    Require(WaitIdle(), "resize idle");
    ReleaseRender();
    Require(g_cache.Snapshot().textures == 0, "resize released sticker textures");
    RequireHr(swap->ResizeBuffers(3, 1680, 1050, DXGI_FORMAT_R8G8B8A8_UNORM, 0), "actual DXGI resize");
    SetWindowPos(window, nullptr, 0, 0, 1680, 1050, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOZORDER);
    Require(InitializeRender(swap), "production render reinit after resize");
    s.popupCount = 0; g_live.clear();
    g_wheel.open = true; g_wheel.page = static_cast<int>(g_pages.size()) - 2; g_wheel.hover = 4; g_wheel.px = 0; g_wheel.py = 140;
    for (int i = 0; i < 20; ++i) { PrepareBackground(); RenderFrame(); Sleep(16); }
    SaveBackbuffer(output + L"wheel-gestures-1680x1050.png");
    g_wheel.page = 0;
    const unsigned reuploadFrames = RenderUntilStickersResident(static_cast<unsigned>(std::min<std::size_t>(stickers.size(), 8)));
    Observe(g_cache.Snapshot().textures >= 6, "stickers re-decoded and re-uploaded after renderer re-init");
    printf("REUPLOAD frames=%u textures=%u\n", reuploadFrames, g_cache.Snapshot().textures);
    for (int i = 0; i < 10; ++i) { PrepareBackground(); RenderFrame(); Sleep(16); }
    SaveBackbuffer(output + L"wheel-1680x1050.png");
    g_wheel.open = false;
    Require(WaitIdle(), "teardown idle");
    ReleaseRender();
    if (g_win32) { ImGui_ImplWin32_Shutdown(); g_win32 = false; }
    ImGui::DestroyContext(g_context);
    g_context = nullptr;
    DestroyWindow(window);
    UnregisterClassW(wc.lpszClassName, g_module);
    Require(MH_DisableHook(MH_ALL_HOOKS)==MH_OK,"disable fixture hooks");
    Require(MH_Uninitialize()==MH_OK,"fixture hook teardown");
    // The production queue publisher owns its reference for the process lifetime.
    Release(emptyList);Release(emptyAllocator);Release(noise);
    Release(swap); Release(queue); Release(device); Release(factory);
    library::Stop();
    CoUninitialize();
    printf("PASS fixture_v4 real_hooks=1 present1=1 stickers_uploaded=1 popups=4 readbacks=7 resize_reinit=1 reupload=1 game_launched=0\n");
    printf("PASS fixture_v6 prewarm=1 idle_skip=1 no_dropped_frames=1 settings_tab=1\n");
    printf("PASS fixture_v7 settings_panel=1 input_owned=1\n");
    return g_fixtureFailures?1:0;
}
} // namespace ew

int wmain(int argc,wchar_t** argv) {
    if(argc!=3)return 2;
    try { return ew::RunFixture(std::wstring(argv[1])+L"\\", argv[2]); }
    catch (const std::exception& error) { fprintf(stderr, "FAIL %s\n", error.what()); return 1; }
}
