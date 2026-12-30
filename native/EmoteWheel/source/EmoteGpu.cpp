#include "EmoteGpu.h"
#include "EmoteLibrary.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace ew { void Trace(const char* stage, const char* format, ...) noexcept; }

namespace ew::gpu {
namespace {
template<class T> void Release(T*& p) noexcept { if (p) p->Release(); p = nullptr; }
constexpr unsigned Gutter = 1, MaximumAtlasEdge = 8192;
}

bool DescriptorPool::Create(ID3D12Device* device, unsigned count, unsigned reserve) {
    Destroy();
    D3D12_DESCRIPTOR_HEAP_DESC desc{};
    desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; desc.NumDescriptors = count; desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&heap_)))) { heap_ = nullptr; return false; }
    increment_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    free_.assign(count, true); used_ = 0; reserve_ = std::min(reserve, count);
    return true;
}
void DescriptorPool::Destroy() noexcept { Release(heap_); free_.clear(); used_ = 0; reserve_ = 0; increment_ = 0; }
bool DescriptorPool::Allocate(D3D12_CPU_DESCRIPTOR_HANDLE* cpu, D3D12_GPU_DESCRIPTOR_HANDLE* gpu, bool reserved) noexcept {
    *cpu = {}; *gpu = {};
    if (!heap_ || !Available(reserved)) return false;
    for (std::size_t i = 0; i < free_.size(); ++i) {
        if (!free_[i]) continue;
        free_[i] = false; ++used_;
        *cpu = heap_->GetCPUDescriptorHandleForHeapStart(); *gpu = heap_->GetGPUDescriptorHandleForHeapStart();
        cpu->ptr += i * increment_; gpu->ptr += i * increment_;
        return true;
    }
    return false;
}
void DescriptorPool::Free(D3D12_CPU_DESCRIPTOR_HANDLE cpu) noexcept {
    if (!heap_ || !increment_ || !cpu.ptr) return;
    const SIZE_T base = heap_->GetCPUDescriptorHandleForHeapStart().ptr;
    if (cpu.ptr < base || (cpu.ptr - base) % increment_) return;
    const std::size_t i = (cpu.ptr - base) / increment_;
    if (i < free_.size() && !free_[i]) { free_[i] = true; --used_; }
}

void StickerCache::Attach(ID3D12Device* device, Descriptors descriptors) {
    device_ = device; descriptors_ = std::move(descriptors);
}

void StickerCache::Detach() noexcept {
    for (auto& [hash, e] : entries_) {
        if (e.cpu.ptr && descriptors_.release) descriptors_.release(e.cpu);
        Release(e.texture);
    }
    entries_.clear();
    for (auto& g : garbage_) { if (g.cpu.ptr && descriptors_.release) descriptors_.release(g.cpu); Release(g.resource); }
    garbage_.clear(); wanted_.clear();
    device_ = nullptr; descriptors_ = {}; stats_ = {}; lastSubmitFence_ = 0;
}

ui::StickerRef StickerCache::Get(const Hash& hash, U64 nowMs) {
    ui::StickerRef ref; nowMs_ = nowMs;
    auto it = entries_.find(hash);
    if (it != entries_.end() && it->second.texture) {
        Entry& e = it->second;
        e.lastUsedMs = nowMs; e.usedThisFrame = true;
        ref.state = ui::StickerState::Ready; ref.progress = 1;
        auto& t = ref.texture;
        t.id = static_cast<ImTextureID>(e.gpu.ptr); t.cols = e.cols; t.frames = e.frames; t.width = e.width; t.height = e.height;
        t.cellU = static_cast<float>(e.width + Gutter * 2) / static_cast<float>(e.atlasW);
        t.cellV = static_cast<float>(e.height + Gutter * 2) / static_cast<float>(e.atlasH);
        t.padU = static_cast<float>(Gutter) / static_cast<float>(e.atlasW);
        t.padV = static_cast<float>(Gutter) / static_cast<float>(e.atlasH);
        t.delays = e.delays.data(); t.totalMs = e.totalMs;
        return ref;
    }
    if (it != entries_.end() && it->second.failed) { ref.state = ui::StickerState::Failed; return ref; }
    library::Info info;
    if (!library::Lookup(hash, info)) return ref; // Missing: the caller may show transfer progress
    if (info.state == library::State::Failed) { ref.state = ui::StickerState::Failed; return ref; }
    ref.state = ui::StickerState::Loading;
    if (info.state == library::State::Ready && info.animation && !info.animation->rgba.empty()) {
        if (std::find(wanted_.begin(), wanted_.end(), hash) == wanted_.end()) wanted_.push_back(hash);
    } else library::Request(hash);
    return ref;
}

bool StickerCache::Upload(ID3D12GraphicsCommandList* list, const Hash& hash, U64 submitFence) {
    library::Info info;
    if (!library::Lookup(hash, info) || info.state != library::State::Ready || !info.animation || info.animation->rgba.empty()) return false;
    const gif::Animation& a = *info.animation;
    const unsigned frames = static_cast<unsigned>(a.FrameCount());
    if (!frames || !a.width || !a.height) return false;
    const unsigned cw = a.width + Gutter * 2, ch = a.height + Gutter * 2;
    unsigned cols = static_cast<unsigned>(std::ceil(std::sqrt(static_cast<double>(frames))));
    cols = std::max(1u, std::min(cols, MaximumAtlasEdge / cw));
    const unsigned rows = (frames + cols - 1) / cols;
    const unsigned atlasW = cols * cw, atlasH = rows * ch;
    Entry& e = entries_[hash];
    if (atlasH > MaximumAtlasEdge) { e.failed = true; ++stats_.failures; return false; }
    const U64 bytes = static_cast<U64>(atlasW) * atlasH * 4;
    Evict(nowMs_, bytes);
    // The descriptor first: when the pool is short, wait for an evicted one (a later frame) instead of failing the sticker for good.
    D3D12_CPU_DESCRIPTOR_HANDLE cpu{}; D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
    if (!descriptors_.allocate || !descriptors_.allocate(&cpu, &gpu) || !cpu.ptr) {
        if (cpu.ptr && descriptors_.release) descriptors_.release(cpu);
        ++stats_.descriptorWaits; const bool evicted = EvictOldest(nowMs_);
        if (stats_.descriptorWaits == 1 || stats_.descriptorWaits % 100 == 0)
            Trace("STICKER_DESCRIPTOR_WAIT", "count=%u|textures=%u|garbage=%zu|evicted=%u", stats_.descriptorWaits, stats_.textures, garbage_.size(), evicted ? 1U : 0U);
        return false;
    }

    D3D12_HEAP_PROPERTIES gpuHeap{}; gpuHeap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; desc.Width = atlasW; desc.Height = atlasH; desc.DepthOrArraySize = 1;
    desc.MipLevels = 1; desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; desc.SampleDesc.Count = 1;
    ID3D12Resource* texture = nullptr; ID3D12Resource* upload = nullptr;
    if (FAILED(device_->CreateCommittedResource(&gpuHeap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&texture)))) {
        if (descriptors_.release) descriptors_.release(cpu);
        e.failed = true; ++stats_.failures; return false;
    }
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{}; U64 total = 0;
    device_->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
    D3D12_RESOURCE_DESC bufferDesc{};
    bufferDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bufferDesc.Width = total; bufferDesc.Height = 1; bufferDesc.DepthOrArraySize = 1;
    bufferDesc.MipLevels = 1; bufferDesc.SampleDesc.Count = 1; bufferDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    D3D12_HEAP_PROPERTIES cpuHeap{}; cpuHeap.Type = D3D12_HEAP_TYPE_UPLOAD;
    void* mapped = nullptr; const D3D12_RANGE noRead{0, 0};
    if (FAILED(device_->CreateCommittedResource(&cpuHeap, D3D12_HEAP_FLAG_NONE, &bufferDesc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload))) ||
        FAILED(upload->Map(0, &noRead, &mapped))) {
        if (cpu.ptr && descriptors_.release) descriptors_.release(cpu);
        Release(upload); Release(texture); e.failed = true; ++stats_.failures; return false;
    }
    auto* base = static_cast<std::uint8_t*>(mapped) + footprint.Offset;
    const std::size_t pitch = footprint.Footprint.RowPitch;
    std::memset(base, 0, pitch * atlasH);
    const std::size_t rowBytes = static_cast<std::size_t>(a.width) * 4;
    for (unsigned f = 0; f < frames; ++f) {
        const unsigned x0 = (f % cols) * cw, y0 = (f / cols) * ch;
        const std::uint8_t* src = a.Frame(f);
        for (unsigned y = 0; y < ch; ++y) {
            // Gutter rows/columns repeat the frame's edge pixels so bilinear
            // filtering never pulls in a neighboring frame.
            const unsigned sy = y == 0 ? 0 : std::min(y - 1, a.height - 1);
            const std::uint8_t* row = src + static_cast<std::size_t>(sy) * rowBytes;
            std::uint8_t* dst = base + static_cast<std::size_t>(y0 + y) * pitch + static_cast<std::size_t>(x0) * 4;
            std::memcpy(dst, row, 4);
            std::memcpy(dst + 4, row, rowBytes);
            std::memcpy(dst + 4 + rowBytes, row + rowBytes - 4, 4);
        }
    }
    upload->Unmap(0, nullptr);
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM; srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; srv.Texture2D.MipLevels = 1;
    device_->CreateShaderResourceView(texture, &srv, cpu);
    D3D12_TEXTURE_COPY_LOCATION source{}; source.pResource = upload; source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; source.PlacedFootprint = footprint;
    D3D12_TEXTURE_COPY_LOCATION target{}; target.pResource = texture; target.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    list->CopyTextureRegion(&target, 0, 0, 0, &source, nullptr);
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; barrier.Transition.pResource = texture;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST; barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    list->ResourceBarrier(1, &barrier);
    garbage_.push_back({upload, {}, submitFence});

    e.texture = texture; e.cpu = cpu; e.gpu = gpu; e.cols = cols; e.frames = frames; e.width = a.width; e.height = a.height;
    e.atlasW = atlasW; e.atlasH = atlasH; e.delays = a.delaysMs; e.totalMs = a.totalMs; e.bytes = bytes; e.lastFence = submitFence; e.failed = false;
    ++stats_.textures; ++stats_.uploads; stats_.bytes += bytes;
    library::ReleasePixels(hash);
    Trace("STICKER_GPU_UPLOAD", "hash=%.16s|frames=%u|atlas=%ux%u|bytes=%llu|resident=%llu|textures=%u", gif::HashHex(hash).c_str(), frames, atlasW, atlasH, bytes, stats_.bytes, stats_.textures);
    return true;
}

void StickerCache::Evict(U64 nowMs, U64 needBytes) {
    while ((stats_.bytes + needBytes > BudgetBytes || stats_.textures >= MaxTextures) && EvictOldest(nowMs)) {}
}
// Least recently drawn first; never what was drawn in the last 2 s.
bool StickerCache::EvictOldest(U64 nowMs) {
    Entry* victim = nullptr; const Hash* key = nullptr;
    for (auto& [hash, e] : entries_) {
        if (!e.texture || e.lastUsedMs + 2000 > nowMs) continue;
        if (!victim || e.lastUsedMs < victim->lastUsedMs) { victim = &e; key = &hash; }
    }
    if (!victim) return false;
    garbage_.push_back({victim->texture, victim->cpu, std::max(victim->lastFence, lastSubmitFence_)});
    stats_.bytes -= victim->bytes; --stats_.textures; ++stats_.evictions;
    entries_.erase(*key);
    return true;
}

unsigned StickerCache::EvictIdle(U64 nowMs, U64 idleMs) noexcept {
    unsigned gone = 0;
    for (auto it = entries_.begin(); it != entries_.end();) {
        Entry& e = it->second;
        if (e.texture && e.lastUsedMs + idleMs <= nowMs) {
            garbage_.push_back({e.texture, e.cpu, std::max(e.lastFence, lastSubmitFence_)});
            stats_.bytes -= e.bytes; --stats_.textures; ++stats_.evictions; ++gone;
            it = entries_.erase(it);
        } else ++it;
    }
    return gone;
}

void StickerCache::Record(ID3D12GraphicsCommandList* list, U64 submitFence) {
    for (auto& [hash, e] : entries_) if (e.usedThisFrame) { e.lastFence = submitFence; e.usedThisFrame = false; }
    while (!wanted_.empty()) {
        const Hash hash = wanted_.front();
        wanted_.erase(wanted_.begin());
        auto it = entries_.find(hash);
        if (it != entries_.end() && (it->second.texture || it->second.failed)) continue;
        const unsigned waits = stats_.descriptorWaits;
        if (Upload(list, hash, submitFence) || stats_.descriptorWaits != waits) break;   // waiting for a descriptor: the rest next frame
    }
    lastSubmitFence_ = submitFence;
}

void StickerCache::Retire(U64 completedFence) noexcept {
    for (auto it = garbage_.begin(); it != garbage_.end();) {
        if (completedFence >= it->fence) {
            if (it->cpu.ptr && descriptors_.release) descriptors_.release(it->cpu);
            Release(it->resource); it = garbage_.erase(it);
        } else ++it;
    }
}
}
