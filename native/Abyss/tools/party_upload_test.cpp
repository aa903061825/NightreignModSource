// SpriteBank::AddRgbaAsync (永夜 party room names/avatars) on a real D3D12 queue held behind a gate
// fence: the batch is submitted without a CPU wait, a second batch waits for the first, duplicates
// and bad items are skipped, a full descriptor heap keeps what fit. Never loads the game.
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include "gfx_dx12.h"
using Microsoft::WRL::ComPtr;
static unsigned checks = 0;
static void Check(bool okay, const char* why) { ++checks; if (!okay) throw std::runtime_error(why); }
static void Hr(HRESULT hr, const char* why) { if (FAILED(hr)) throw std::runtime_error(std::string(why) + " HRESULT=" + std::to_string(hr)); }
static double Ms(LARGE_INTEGER a) { LARGE_INTEGER b{}, f{}; QueryPerformanceCounter(&b); QueryPerformanceFrequency(&f); return double(b.QuadPart - a.QuadPart) * 1000.0 / double(f.QuadPart); }
static void Drain(ID3D12Device* dev, ID3D12CommandQueue* q) {
    ComPtr<ID3D12Fence> f; Hr(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&f)), "drain fence");
    HANDLE e = CreateEventW(nullptr, FALSE, FALSE, nullptr); Hr(q->Signal(f.Get(), 1), "drain signal"); Hr(f->SetEventOnCompletion(1, e), "drain event");
    const DWORD w = WaitForSingleObject(e, 5000); CloseHandle(e); Check(w == WAIT_OBJECT_0 && f->GetCompletedValue() == 1, "queue drained");
}

int main() {
    try {
        ComPtr<ID3D12Device> dev; Hr(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev)), "device");
        D3D12_COMMAND_QUEUE_DESC qd{}; ComPtr<ID3D12CommandQueue> queue; Hr(dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue)), "queue");
        ComPtr<ID3D12Fence> gate; Hr(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate)), "gate");
        SrvHeap heap; Check(heap.Create(dev.Get(), 6), "heap");
        SpriteBank bank;
        std::vector<unsigned char> avatar(64 * 64 * 4, 0x7f), strip(301 * 59 * 4, 0xff), dot(4, 0x10);
        // the queue cannot run anything until the gate opens: a CPU wait inside the call would hang
        Hr(queue->Wait(gate.Get(), 1), "gate wait");
        LARGE_INTEGER t0{}; QueryPerformanceCounter(&t0);
        const bool first = bank.AddRgbaAsync({{"PARTY_AVATAR_2", 64, 64, avatar.data()}, {"PARTY_NAME_2", 301, 59, strip.data()},
                                              {"BAD_NULL", 4, 4, nullptr}, {"BAD_EMPTY", 0, 4, dot.data()}, {"", 1, 1, dot.data()},
                                              {"BAD_HUGE", D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION + 1, 1, dot.data()}}, dev.Get(), queue.Get(), heap);
        const double submitMs = Ms(t0);
        Check(first && bank.error.empty(), "batch submitted behind a closed gate");
        Check(submitMs < 1000.0, "submission did not wait for the GPU");
        Check(bank.Get("PARTY_AVATAR_2").w == 64 && bank.Get("PARTY_NAME_2").w == 301 && bank.Get("PARTY_NAME_2").h == 59, "sprites registered with their sizes");
        Check(!bank.Get("BAD_NULL") && !bank.Get("BAD_EMPTY") && !bank.Get("BAD_HUGE"), "bad items skipped");
        // a second batch while the first is still copying: refused without an error, nothing registered
        const bool busy = bank.AddRgbaAsync({{"PARTY_AVATAR_3", 1, 1, dot.data()}}, dev.Get(), queue.Get(), heap);
        Check(!busy && bank.error.empty() && !bank.Get("PARTY_AVATAR_3"), "in-flight batch makes the next one wait");
        Check(!bank.UploadIdle(), "staging retained while the copy is pending");
        Hr(gate->Signal(1), "open gate"); Drain(dev.Get(), queue.Get());
        Check(bank.UploadIdle(), "staging released after the fence");
        // duplicates are skipped and are not an error
        Check(bank.AddRgbaAsync({{"PARTY_AVATAR_2", 64, 64, avatar.data()}}, dev.Get(), queue.Get(), heap) && bank.error.empty(), "duplicate is a no-op");
        // heap of 6: 2 used; four more fit, the fifth reports and the four still go
        std::vector<SpriteBank::RgbaItem> crowd;
        for (int i = 0; i < 5; ++i) crowd.push_back({"PARTY_NAME_" + std::to_string(10 + i), 1, 1, dot.data()});
        const bool full = bank.AddRgbaAsync(crowd, dev.Get(), queue.Get(), heap);
        Check(full && bank.error == "texture descriptor capacity", "a full heap keeps what fit and says why");
        for (int i = 0; i < 4; ++i) Check(bool(bank.Get(("PARTY_NAME_" + std::to_string(10 + i)).c_str())), "fitted items registered");
        Check(!bank.Get("PARTY_NAME_14"), "the item that did not fit is absent");
        Drain(dev.Get(), queue.Get());
        //  a retired name gives its descriptor back only after its fence; then a new one fits
        bank.error.clear();
        Check(!bank.Retire("PARTY_NAME_14", 5) && !bank.Retire("NOT_THERE", 5), "only uploaded names retire");
        Check(bank.Retire("PARTY_NAME_10", 5) && !bank.Get("PARTY_NAME_10") && bank.Retired() == 1, "retired name is gone at once");
        Check(bank.Reclaim(4) == 0 && bank.Retired() == 1, "kept while its fence is pending");
        Check(!bank.AddRgbaAsync({{"PARTY_NAME_20", 1, 1, dot.data()}}, dev.Get(), queue.Get(), heap) && bank.error == "texture descriptor capacity", "heap still full");
        Check(bank.Reclaim(5) == 1 && bank.Retired() == 0, "freed once the fence passed");
        Hr(queue->Wait(gate.Get(), 2), "gate wait 2");
        Check(bank.AddRgbaAsync({{"PARTY_NAME_20", 1, 1, dot.data()}}, dev.Get(), queue.Get(), heap) && bank.error.empty() && bool(bank.Get("PARTY_NAME_20")), "the freed slot is reused");
        Check(!bank.Retire("PARTY_NAME_20", 6), "no retire while its copy may run");
        Hr(gate->Signal(2), "open gate 2");
        Drain(dev.Get(), queue.Get());
        Check(bank.Retire("PARTY_NAME_20", 6) && bank.Reclaim(UINT64_MAX) == 1, "device removal frees");
        bank.error.clear(); bank.Release(); Check(bank.error.empty() && !bank.Get("PARTY_AVATAR_2"), "release after the copies");
        heap.Destroy();
        std::cout << "{\"status\":\"PASS\",\"checks\":" << checks << ",\"submitMsBehindClosedGate\":" << submitMs
                  << ",\"cpuWait\":false,\"inFlightRefused\":true,\"heapFullKeepsFitted\":true,\"gameLaunched\":false}" << std::endl;
        return 0;
    } catch (const std::exception& e) { std::cerr << "PARTY_UPLOAD_TEST_FAILED: " << e.what() << std::endl; return 1; }
}
