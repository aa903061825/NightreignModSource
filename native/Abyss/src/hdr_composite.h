// HDR output path: ImGui draws into an SDR RGBA8 offscreen target, which is then composited onto an
// HDR10 (PQ / BT.2020) or scRGB backbuffer at a configurable UI brightness.
#pragma once
#include <d3d12.h>
#include <string>

class SrvHeap;

class HdrComposite {
public:
    enum Mode { kNone = 0, kPQ = 1, kScRGB = 2 };
    bool Init(ID3D12Device* dev, DXGI_FORMAT backbufferFormat, Mode mode, SrvHeap* heap);
    bool Resize(UINT w, UINT h);
    void Release();
    // Barrier offscreen -> RT, clear it, bind it.
    void BeginUi(ID3D12GraphicsCommandList* cl);
    // Barrier offscreen -> SRV and draw it onto the bound backbuffer RTV (backbuffer must be in RENDER_TARGET).
    void Composite(ID3D12GraphicsCommandList* cl, D3D12_CPU_DESCRIPTOR_HANDLE backbufferRtv);

    Mode mode = kNone;
    float nits = 200.f;
    std::string error;

private:
    ID3D12Device* dev_ = nullptr;
    SrvHeap* heap_ = nullptr;
    ID3D12RootSignature* rs_ = nullptr;
    ID3D12PipelineState* pso_ = nullptr;
    ID3D12Resource* tex_ = nullptr;
    ID3D12DescriptorHeap* rtvHeap_ = nullptr;
    D3D12_CPU_DESCRIPTOR_HANDLE srvCpu_{};
    D3D12_GPU_DESCRIPTOR_HANDLE srvGpu_{};
    bool srvAllocated_ = false;
    UINT w_ = 0, h_ = 0;
};
