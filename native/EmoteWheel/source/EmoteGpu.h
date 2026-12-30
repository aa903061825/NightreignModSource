#pragma once
#include "EmoteUi.h"
#include <d3d12.h>
#include <cstdint>
#include <functional>
#include <map>
#include <vector>

// DX12 textures for stickers. Each sticker becomes one atlas texture holding
// all decoded frames (1px edge gutter per cell). Render thread only.
// Uploads are recorded into the caller's frame command list (at most one new
// sticker per frame), so there is no extra queue submission or CPU wait.
namespace ew::gpu {
using U64 = std::uint64_t;
using Hash = ui::Hash;
struct Descriptors {
    std::function<bool(D3D12_CPU_DESCRIPTOR_HANDLE*, D3D12_GPU_DESCRIPTOR_HANDLE*)> allocate;
    std::function<void(D3D12_CPU_DESCRIPTOR_HANDLE)> release;
};
// Fixed shader-visible SRV heap shared by ImGui's backend and the sticker cache.
class DescriptorPool {
public:
    // reserve = slots only Allocate(..., true) may take: ImGui's font textures, whose backend
    // can't handle a failed allocation (it writes the view to address 0).
    bool Create(ID3D12Device* device, unsigned count, unsigned reserve = 0);
    void Destroy() noexcept;
    bool Allocate(D3D12_CPU_DESCRIPTOR_HANDLE* cpu, D3D12_GPU_DESCRIPTOR_HANDLE* gpu, bool reserved = false) noexcept;
    void Free(D3D12_CPU_DESCRIPTOR_HANDLE cpu) noexcept;
    ID3D12DescriptorHeap* Heap() const noexcept { return heap_; }
    unsigned Used() const noexcept { return used_; }
    unsigned Capacity() const noexcept { return static_cast<unsigned>(free_.size()); }
    unsigned Available(bool reserved) const noexcept {
        const unsigned left = Capacity() - used_;
        return reserved ? left : (left > reserve_ ? left - reserve_ : 0);
    }
    Descriptors Callbacks() { return {[this](D3D12_CPU_DESCRIPTOR_HANDLE* c, D3D12_GPU_DESCRIPTOR_HANDLE* g) { return Allocate(c, g); }, [this](D3D12_CPU_DESCRIPTOR_HANDLE c) { Free(c); }}; }
private:
    ID3D12DescriptorHeap* heap_ = nullptr; UINT increment_ = 0; std::vector<bool> free_; unsigned used_ = 0, reserve_ = 0;
};
struct Stats { unsigned textures = 0, uploads = 0, evictions = 0, failures = 0, descriptorWaits = 0; U64 bytes = 0; };
class StickerCache {
public:
    static constexpr U64 BudgetBytes = 192ull * 1024 * 1024;
    // Each texture holds a descriptor: small stickers would empty the pool long before the byte budget.
    static constexpr unsigned MaxTextures = 192;
    void Attach(ID3D12Device* device, Descriptors descriptors);
    // Releases every resource. Caller guarantees the GPU is idle.
    void Detach() noexcept;
    // Sticker for drawing this frame. Unknown/undecoded stickers ask the
    // library to decode; ready pixels are queued for upload.
    ui::StickerRef Get(const Hash& hash, U64 nowMs);
    // Records at most one pending upload. submitFence = the fence value the
    // caller will signal after executing this list.
    void Record(ID3D12GraphicsCommandList* list, U64 submitFence);
    // Frees staging buffers and evicted textures the GPU no longer uses.
    void Retire(U64 completedFence) noexcept;
    Stats Snapshot() const noexcept { return stats_; }
    // True while an upload is queued (the owner must submit a list to record it).
    bool Pending() const noexcept { return !wanted_.empty(); }
    //  (low-VRAM cards): textures not drawn for idleMs go (freed by Retire once the GPU is past them);
    // the next Get() decodes and uploads them again. Returns how many went.
    unsigned EvictIdle(U64 nowMs, U64 idleMs) noexcept;
    bool HasGarbage() const noexcept { return !garbage_.empty(); }
private:
    struct Entry {
        ID3D12Resource* texture = nullptr; D3D12_CPU_DESCRIPTOR_HANDLE cpu{}; D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
        unsigned cols = 1, frames = 1, width = 0, height = 0, atlasW = 0, atlasH = 0;
        std::vector<std::uint32_t> delays; std::uint32_t totalMs = 0;
        U64 bytes = 0, lastUsedMs = 0, lastFence = 0; bool failed = false, usedThisFrame = false;
    };
    struct Garbage { ID3D12Resource* resource = nullptr; D3D12_CPU_DESCRIPTOR_HANDLE cpu{}; U64 fence = 0; };
    ID3D12Device* device_ = nullptr; Descriptors descriptors_{};
    std::map<Hash, Entry> entries_;
    std::vector<Hash> wanted_;
    std::vector<Garbage> garbage_;
    U64 lastSubmitFence_ = 0, nowMs_ = 0;
    Stats stats_{};
    bool Upload(ID3D12GraphicsCommandList* list, const Hash& hash, U64 submitFence);
    void Evict(U64 nowMs, U64 needBytes);
    bool EvictOldest(U64 nowMs);
};
}
