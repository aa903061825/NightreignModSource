// Real D3D12 queue-backlog comparison. Never loads the game or a game DLL.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <thread>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <algorithm>
#include "overlay_core.h"
#include "imgui_impl_dx12.h"
#include "imgui_impl_win32.h"
using Microsoft::WRL::ComPtr;
static void Check(HRESULT hr) { if (FAILED(hr)) throw std::runtime_error("HRESULT=" + std::to_string(hr)); }
static double Milliseconds(LARGE_INTEGER start) {
    LARGE_INTEGER end{}, frequency{}; QueryPerformanceCounter(&end); QueryPerformanceFrequency(&frequency);
    return double(end.QuadPart - start.QuadPart) * 1000.0 / double(frequency.QuadPart);
}
static void Complete(ID3D12CommandQueue* queue, ID3D12Fence* fence, UINT64 value) {
    Check(queue->Signal(fence, value));
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!event) throw std::runtime_error("completion event");
    Check(fence->SetEventOnCompletion(value, event));
    const DWORD waited = WaitForSingleObject(event, 5000); CloseHandle(event);
    if (waited != WAIT_OBJECT_0 || fence->GetCompletedValue() == UINT64_MAX || fence->GetCompletedValue() < value)
        throw std::runtime_error("GPU completion");
}

int wmain(int argc, wchar_t** argv) {
    try {
        if (argc != 2) throw std::runtime_error("Supply copied runtime-assets directory");
        const auto assets = std::filesystem::path(argv[1]);
        WNDCLASSW wc{}; wc.hInstance = GetModuleHandleW(nullptr); wc.lpfnWndProc = DefWindowProcW; wc.lpszClassName = L"AbyssOverlayLatencyTest";
        RegisterClassW(&wc);
        HWND hwnd = CreateWindowW(wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 1600, 900, nullptr, nullptr, wc.hInstance, nullptr);
        if (!hwnd) throw std::runtime_error("hidden window");
        ComPtr<ID3D12Device> device; Check(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)));
        D3D12_COMMAND_QUEUE_DESC qd{};
        ComPtr<ID3D12CommandQueue> queue; Check(device->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue)));
        ComPtr<ID3D12Fence> gate, complete;
        Check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate)));
        Check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&complete)));

        // Reproduce the exact original backend path after UI construction. The
        // The controlled queue isolates the source of waits.
        SrvHeap dynamicHeap; if (!dynamicHeap.Create(device.Get(), 16)) throw std::runtime_error("dynamic heap");
        ImGui::CreateContext(); ImGui::GetIO().IniFilename = nullptr;
        ImGui_ImplWin32_Init(hwnd);
        ImGui_ImplDX12_InitInfo ii{}; ii.Device = device.Get(); ii.CommandQueue = queue.Get(); ii.NumFramesInFlight = 3;
        ii.RTVFormat = DXGI_FORMAT_R8G8B8A8_UNORM; ii.UserData = &dynamicHeap; ii.SrvDescriptorHeap = dynamicHeap.heap;
        ii.SrvDescriptorAllocFn = SrvHeap::ImGuiAlloc; ii.SrvDescriptorFreeFn = SrvHeap::ImGuiFree;
        if (!ImGui_ImplDX12_Init(&ii)) throw std::runtime_error("dynamic backend");
        auto fontPath = (assets / L"fonts/NotoSerifSC-Regular.ttf").u8string();
        ImFont* dynamicFont = ImGui::GetIO().Fonts->AddFontFromFileTTF(reinterpret_cast<const char*>(fontPath.c_str()), 24.0f);
        if (!dynamicFont) throw std::runtime_error("dynamic font");
        ImGui_ImplDX12_NewFrame(); ImGui_ImplWin32_NewFrame(); ImGui::GetIO().DisplaySize = {1600, 900}; ImGui::NewFrame();
        ImGui::GetBackgroundDrawList()->AddText(dynamicFont, 31.0f, {100, 100}, IM_COL32_WHITE, "层数越高，奖励越多 445 / 9999");
        ImGui::Render();
        Check(queue->Wait(gate.Get(), 1));
        std::thread unblock([&]() { Sleep(40); gate->Signal(1); });
        LARGE_INTEGER begin{}; QueryPerformanceCounter(&begin);
        unsigned dynamicUploads = 0;
        for (auto* texture : *ImGui::GetDrawData()->Textures) if (texture->Status != ImTextureStatus_OK) {
            ++dynamicUploads; ImGui_ImplDX12_UpdateTexture(texture);
        }
        const double dynamicWait = Milliseconds(begin); unblock.join();
        if (!dynamicUploads || dynamicWait < 25) throw std::runtime_error("dynamic upload backlog was not reproduced");
        Complete(queue.Get(), complete.Get(), 1);
        ImGui_ImplDX12_Shutdown(); ImGui_ImplWin32_Shutdown(); ImGui::DestroyContext(); dynamicHeap.Destroy();

        OverlayCore fixed;
        if (!fixed.Init(hwnd, device.Get(), queue.Get(), 3, DXGI_FORMAT_R8G8B8A8_UNORM, assets.wstring(),
                        (assets / L"latency-test-progress.ini").wstring())) throw std::runtime_error(fixed.error);
        fixed.ui.Open(); fixed.ui.DebugSkipIntro();
        if (!fixed.FixedFontAtlas()) throw std::runtime_error("font atlas not fixed");
        const auto textureId = ImGui::GetIO().Fonts->TexData->UniqueID;
        ComPtr<ID3D12CommandAllocator> allocators[3];
        for (auto& allocator : allocators) Check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)));
        ComPtr<ID3D12GraphicsCommandList> commands;
        Check(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocators[0].Get(), nullptr, IID_PPV_ARGS(&commands)));
        Check(commands->Close());
        D3D12_RESOURCE_DESC td{}; td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; td.Width = 1920; td.Height = 1080;
        td.DepthOrArraySize = td.MipLevels = td.SampleDesc.Count = 1; td.Format = DXGI_FORMAT_R8G8B8A8_UNORM; td.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
        ComPtr<ID3D12Resource> target; Check(device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, IID_PPV_ARGS(&target)));
        D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1};
        ComPtr<ID3D12DescriptorHeap> rtvHeap; Check(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&rtvHeap)));
        const auto rtv = rtvHeap->GetCPUDescriptorHandleForHeapStart(); device->CreateRenderTargetView(target.Get(), nullptr, rtv);
        double firstBuild = 0, firstRecord = 0, steadyBuild = 0, steadyRecord = 0, fixedBacklogRecord = 0;
        UINT64 completedValue = 1;
        for (unsigned i = 0; i < 120; ++i) {
            UiInput input{}; input.catNext = i == 60;
            const ImVec2 display = i % 2 ? ImVec2{1600, 900} : ImVec2{1920, 1080};
            if (!fixed.BuildFrame(input, true, display)) throw std::runtime_error("production frame not built");
            const UINT slot = i % 3;
            Check(allocators[slot]->Reset()); Check(commands->Reset(allocators[slot].Get(), nullptr));
            commands->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
            if (i == 3) Check(queue->Wait(gate.Get(), 2));
            QueryPerformanceCounter(&begin);
            const bool recorded = fixed.Render(commands.Get(), slot);
            const double elapsed = Milliseconds(begin);
            if (!recorded || ImGui_ImplDX12_GetFrameSlot() != slot) throw std::runtime_error("production backend slot mismatch");
            if (i == 0) { firstBuild = fixed.timing.uiBuildMs; firstRecord = elapsed; }
            else { steadyBuild = (std::max)(steadyBuild, fixed.timing.uiBuildMs); steadyRecord = (std::max)(steadyRecord, elapsed); }
            Check(commands->Close()); ID3D12CommandList* lists[] = {commands.Get()}; queue->ExecuteCommandLists(1, lists);
            if (i == 3) {
                fixedBacklogRecord = elapsed;
                // The recording path returned while the same real queue gate was
                // still closed. No font copy or fence wait was entered.
                if (gate->GetCompletedValue() >= 2) throw std::runtime_error("fixed backlog gate opened before recording returned");
                Check(gate->Signal(2));
            }
            Complete(queue.Get(), complete.Get(), ++completedValue);
            if (!fixed.FixedFontAtlas() || ImGui::GetIO().Fonts->TexData->UniqueID != textureId)
                throw std::runtime_error("font atlas changed for a different page/size");
            Check(device->GetDeviceRemovedReason());
        }
        fixed.Shutdown(); DestroyWindow(hwnd);
        if ((std::max)(firstBuild + firstRecord, steadyBuild + steadyRecord) >= 8 || fixedBacklogRecord >= 8)
            throw std::runtime_error("production frame exceeded 8 ms");
        std::cout << "{\"status\":\"PASS\",\"dynamicQueueGateMs\":40,\"dynamicUploads\":" << dynamicUploads
            << ",\"dynamicRenderUploadMs\":" << dynamicWait << ",\"fixedFirstUiBuildMs\":" << firstBuild
            << ",\"fixedFirstRecordMs\":" << firstRecord << ",\"fixedSteadyUiBuildMaxMs\":" << steadyBuild
            << ",\"fixedSteadyRecordMaxMs\":" << steadyRecord << ",\"fixedClosedQueueRecordMs\":" << fixedBacklogRecord
            << ",\"fixedVisibleTextureUploads\":0,\"frameSlotChecks\":120,\"sizeAndPageAtlasStable\":true,\"gpuCompleted\":true}\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << "\n"; return 1; }
}
