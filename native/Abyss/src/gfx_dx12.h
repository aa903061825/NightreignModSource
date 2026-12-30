// D3D12 side shared by the preview host and the in-game hook:
// a shader-visible SRV heap (also handed to ImGui) and the sprite textures from abyss_ui.pak.
#pragma once
#include <d3d12.h>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>
#include "imgui.h"

struct ImGui_ImplDX12_InitInfo;

struct Sprite {
    ImTextureID tex = 0;
    float w = 0, h = 0;
    explicit operator bool() const { return tex != 0; }
};

class SrvHeap {
public:
    bool Create(ID3D12Device* dev, UINT capacity);
    void Destroy();
    bool Alloc(D3D12_CPU_DESCRIPTOR_HANDLE* cpu, D3D12_GPU_DESCRIPTOR_HANDLE* gpu);
    void Free(D3D12_CPU_DESCRIPTOR_HANDLE cpu);
    ID3D12DescriptorHeap* heap = nullptr;
    // ImGui_ImplDX12_InitInfo callbacks (UserData must point at this heap)
    static void ImGuiAlloc(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE* cpu, D3D12_GPU_DESCRIPTOR_HANDLE* gpu);
    static void ImGuiFree(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE cpu, D3D12_GPU_DESCRIPTOR_HANDLE gpu);
private:
    UINT inc_ = 0;
    D3D12_CPU_DESCRIPTOR_HANDLE cpu0_{};
    D3D12_GPU_DESCRIPTOR_HANDLE gpu0_{};
    std::vector<UINT> free_;
};

class SpriteBank {
public:
    // Optional owner notification on failed GPU work only (preview has no DLL log).
    void (*onGpuFailure)(const char*, HRESULT) = nullptr;
    // Initialization only. Uploads are retained until their checked fence completes.
    bool Load(const std::wstring& pakPath, ID3D12Device* dev, ID3D12CommandQueue* queue, SrvHeap& heap);
    bool AddRgba(const char* name, UINT width, UINT height, const unsigned char* pixels,
                 ID3D12Device* dev, ID3D12CommandQueue* queue, SrvHeap& heap);
    // One byte per pixel (the font atlas): an R8 texture the shaders read as (1, 1, 1, value).
    bool AddAlpha8(const char* name, UINT width, UINT height, const unsigned char* pixels,
                   ID3D12Device* dev, ID3D12CommandQueue* queue, SrvHeap& heap);
    // While frames run (Steam names/avatars): several textures in one copy, submitted without a CPU
    // wait. Draws recorded later on the same queue run after the copy; the staging memory goes on a
    // later call once the fence has passed. false = the previous batch is still copying (try later)
    // or the batch failed (`error`); names already present are skipped.
    struct RgbaItem { std::string name; UINT width = 0, height = 0; const unsigned char* pixels = nullptr; };
    bool AddRgbaAsync(const std::vector<RgbaItem>& items, ID3D12Device* dev, ID3D12CommandQueue* queue, SrvHeap& heap);
    // 记录, the name atlas: an Alpha8 texture made empty (zeroed, no copy), then rows [y0, y0 + rows) changed in
    // place from `pixels` (its full width, packed). The row copies have their own list, fence and staging buffer, kept
    // and reused (one in flight; draws recorded later on the same queue run after it): false + empty error = the last
    // copy is still running (try later).
    bool AddAlpha8Empty(const char* name, UINT width, UINT height, ID3D12Device* dev, SrvHeap& heap);
    bool UpdateAlpha8RowsAsync(const char* name, UINT y0, UINT rows, const unsigned char* pixels, ID3D12Device* dev, ID3D12CommandQueue* queue);
    bool UploadIdle() { return ReleaseUpload(); }
    //a texture AddRgbaAsync made and nothing will draw any more gives its descriptor back. Draws
    // already recorded may still read it, so it goes once the caller's frame fence has passed `fence` (Reclaim).
    // false = no such texture, or a batch is still copying (try later).
    bool Retire(const std::string& name, UINT64 fence);
    size_t Reclaim(UINT64 completedFence);   // frees the retired textures whose fence has passed; how many
    size_t Retired() const { return retired_.size(); }
    void Release();
    const Sprite& Get(const char* name) const;
    // YY_ICONS_S's cells (16 per row) hashed while the pak loads, row by row (0 = an empty cell): the talent
    // page finds its icons by their pixels, so an older abyss_ui.pak beside a newer DLL still shows the right art.
    static constexpr UINT kIconCols = 16;
    static uint64_t CellHash(const unsigned char* atlas, UINT width, UINT cell);   // square cells, width / kIconCols px
    const std::vector<uint64_t>& IconCellHashes() const { return iconCells_; }
    std::string error;
    double uploadMs = 0, fenceWaitMs = 0;
    //  (VRAM): Load takes a sprite from abyss_ui_bc7.pak beside the pak (BC7 copies built by
    // pak; otherwise the RGBA. stale = copies whose sprite changed since they were built (rebuild the BC7 pak).
    unsigned bc7Sprites = 0, rgbaSprites = 0, staleBc7 = 0;
    double spriteMB = 0, hashMs = 0;
    static uint64_t ContentHash(const unsigned char* p, size_t len);   // = UiPakHash.Hash in the build script
private:
    bool BeginUpload(ID3D12Device* dev);
    bool RecordRgba(const char* name, UINT width, UINT height, const unsigned char* pixels,
                    ID3D12Device* dev, SrvHeap& heap, bool alpha8 = false);
    bool RecordTexture(const char* name, UINT width, UINT height, DXGI_FORMAT format, const unsigned char* data,
                       ID3D12Device* dev, SrvHeap& heap);
    bool EndUpload(ID3D12CommandQueue* queue);
    bool ReleaseUpload();
    std::unordered_map<std::string, Sprite> map_;
    std::vector<uint64_t> iconCells_;
    std::unordered_map<std::string, size_t> resOf_;   // AddAlpha8Empty's: name -> res_ (UpdateAlpha8RowsAsync)
    std::unordered_map<std::string, size_t> asyncOf_;   // AddRgbaAsync's: name -> res_ (Retire)
    std::vector<std::pair<size_t, UINT64>> retired_;    // res_ index, fence; a freed res_ entry is null
    std::vector<ID3D12Resource*> res_;
    std::vector<D3D12_CPU_DESCRIPTOR_HANDLE> cpu_;
    SrvHeap* heap_ = nullptr;
    ID3D12CommandAllocator* uploadAlloc_ = nullptr;
    ID3D12GraphicsCommandList* uploadList_ = nullptr;
    ID3D12Fence* uploadFence_ = nullptr;
    HANDLE uploadEvent_ = nullptr;
    std::vector<ID3D12Resource*> uploads_;
    bool uploadSubmitted_ = false, uploadSignaled_ = false;
    LARGE_INTEGER uploadStarted_{};
    ID3D12CommandAllocator* rowAlloc_ = nullptr;   // UpdateAlpha8RowsAsync's, kept
    ID3D12GraphicsCommandList* rowList_ = nullptr;
    ID3D12Fence* rowFence_ = nullptr;
    UINT64 rowValue_ = 0;
    ID3D12Resource* rowBuf_ = nullptr;
    unsigned char* rowMap_ = nullptr;
    UINT64 rowBufSize_ = 0;
    bool RowsIdle() const;
    void ReleaseRows();
};

std::wstring ModuleDir(HMODULE mod);
