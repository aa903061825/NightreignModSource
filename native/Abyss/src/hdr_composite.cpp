#include <windows.h>
#include "hdr_composite.h"
#include <d3dcompiler.h>
#include "gfx_dx12.h"

static const char kShader[] = R"(
Texture2D<float4> ui : register(t0);
cbuffer C : register(b0) { float nits; float mode; };
struct V { float4 p : SV_Position; };
V vs(uint id : SV_VertexID) {
    V o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.p = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
float3 SrgbToLinear(float3 c) { return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4); }
float3 Pq(float3 l) {
    const float m1 = 0.1593017578125, m2 = 78.84375, c1 = 0.8359375, c2 = 18.8515625, c3 = 18.6875;
    float3 p = pow(max(l, 0), m1);
    return pow((c1 + c2 * p) / (1 + c3 * p), m2);
}
float4 ps(V i) : SV_Target {
    float4 c = ui.Load(int3(i.p.xy, 0));   // premultiplied (ImGui blended onto a transparent target)
    if (c.a <= 0.0005) discard;
    float3 lin = SrgbToLinear(saturate(c.rgb / c.a));
    if (mode < 1.5) {
        const float3x3 toBt2020 = { 0.6274, 0.3293, 0.0433,  0.0691, 0.9195, 0.0114,  0.0164, 0.0880, 0.8956 };
        return float4(Pq(mul(toBt2020, lin) * (nits / 10000.0)), c.a);
    }
    return float4(lin * (nits / 80.0), c.a);   // scRGB: 1.0 = 80 nits
}
)";

static ID3DBlob* Compile(const char* entry, const char* target, std::string& err) {
    ID3DBlob *code = nullptr, *msg = nullptr;
    HRESULT hr = D3DCompile(kShader, sizeof(kShader) - 1, "abyss_hdr", nullptr, nullptr, entry, target,
                            D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &msg);
    if (FAILED(hr)) err = msg ? std::string((const char*)msg->GetBufferPointer(), msg->GetBufferSize()) : "D3DCompile failed";
    if (msg) msg->Release();
    return SUCCEEDED(hr) ? code : nullptr;
}

bool HdrComposite::Init(ID3D12Device* dev, DXGI_FORMAT bbFormat, Mode m, SrvHeap* heap) {
    dev_ = dev;
    heap_ = heap;
    mode = m;
    if (mode == kNone) return true;

    D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
    D3D12_ROOT_PARAMETER params[2]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[0].DescriptorTable = {1, &range};
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[1].Constants = {0, 0, 2};
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC rsd{2, params, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ID3DBlob *sig = nullptr, *serr = nullptr;
    if (FAILED(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &serr))) { error = "root signature"; return false; }
    HRESULT hr = dev->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), IID_PPV_ARGS(&rs_));
    sig->Release();
    if (serr) serr->Release();
    if (FAILED(hr)) { error = "CreateRootSignature"; return false; }

    ID3DBlob* vs = Compile("vs", "vs_5_0", error);
    ID3DBlob* ps = vs ? Compile("ps", "ps_5_0", error) : nullptr;
    if (!vs || !ps) { if (vs) vs->Release(); return false; }

    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
    pd.pRootSignature = rs_;
    pd.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
    pd.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
    D3D12_RENDER_TARGET_BLEND_DESC& b = pd.BlendState.RenderTarget[0];
    b.BlendEnable = TRUE;
    b.SrcBlend = D3D12_BLEND_SRC_ALPHA;
    b.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    b.BlendOp = D3D12_BLEND_OP_ADD;
    b.SrcBlendAlpha = D3D12_BLEND_ONE;
    b.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    b.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    b.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pd.SampleMask = UINT_MAX;
    pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pd.RasterizerState.DepthClipEnable = TRUE;
    pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pd.NumRenderTargets = 1;
    pd.RTVFormats[0] = bbFormat;
    pd.SampleDesc.Count = 1;
    hr = dev->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&pso_));
    vs->Release();
    ps->Release();
    if (FAILED(hr)) { error = "CreateGraphicsPipelineState"; return false; }

    D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1};
    if (FAILED(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&rtvHeap_)))) { error = "rtv heap"; return false; }
    if (!heap_->Alloc(&srvCpu_, &srvGpu_)) { error = "srv slot"; return false; }
    srvAllocated_ = true;
    return true;
}

bool HdrComposite::Resize(UINT w, UINT h) {
    if (mode == kNone) return true;
    if (tex_ && w == w_ && h == h_) return true;
    if (tex_) { tex_->Release(); tex_ = nullptr; }
    D3D12_RESOURCE_DESC td{};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = w;
    td.Height = h;
    td.DepthOrArraySize = 1;
    td.MipLevels = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_CLEAR_VALUE cv{DXGI_FORMAT_R8G8B8A8_UNORM, {0, 0, 0, 0}};
    if (FAILED(dev_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &cv, IID_PPV_ARGS(&tex_)))) {
        error = "offscreen target";
        return false;
    }
    dev_->CreateRenderTargetView(tex_, nullptr, rtvHeap_->GetCPUDescriptorHandleForHeapStart());
    dev_->CreateShaderResourceView(tex_, nullptr, srvCpu_);
    w_ = w;
    h_ = h;
    return true;
}

void HdrComposite::Release() {
    if (tex_) tex_->Release();
    if (pso_) pso_->Release();
    if (rs_) rs_->Release();
    if (rtvHeap_) rtvHeap_->Release();
    if (srvAllocated_ && heap_) heap_->Free(srvCpu_);
    tex_ = nullptr;
    pso_ = nullptr;
    rs_ = nullptr;
    rtvHeap_ = nullptr;
    srvAllocated_ = false;
}

static void Transition(ID3D12GraphicsCommandList* cl, ID3D12Resource* r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) {
    D3D12_RESOURCE_BARRIER br{};
    br.Transition.pResource = r;
    br.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    br.Transition.StateBefore = a;
    br.Transition.StateAfter = b;
    cl->ResourceBarrier(1, &br);
}

void HdrComposite::BeginUi(ID3D12GraphicsCommandList* cl) {
    Transition(cl, tex_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
    const float clear[4] = {0, 0, 0, 0};
    cl->ClearRenderTargetView(rtv, clear, 0, nullptr);
    cl->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
}

void HdrComposite::Composite(ID3D12GraphicsCommandList* cl, D3D12_CPU_DESCRIPTOR_HANDLE bbRtv) {
    Transition(cl, tex_, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    cl->OMSetRenderTargets(1, &bbRtv, FALSE, nullptr);
    D3D12_VIEWPORT vp{0, 0, (float)w_, (float)h_, 0, 1};
    D3D12_RECT sr{0, 0, (LONG)w_, (LONG)h_};
    cl->RSSetViewports(1, &vp);
    cl->RSSetScissorRects(1, &sr);
    ID3D12DescriptorHeap* heaps[] = {heap_->heap};
    cl->SetDescriptorHeaps(1, heaps);
    cl->SetGraphicsRootSignature(rs_);
    cl->SetPipelineState(pso_);
    cl->SetGraphicsRootDescriptorTable(0, srvGpu_);
    float consts[2] = {nits, (float)mode};
    cl->SetGraphicsRoot32BitConstants(1, 2, consts, 0);
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cl->DrawInstanced(3, 1, 0, 0);
}
