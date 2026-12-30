#include <windows.h>
#include "gfx_dx12.h"
#include "imgui_impl_dx12.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

std::wstring ModuleDir(HMODULE mod) {
    wchar_t buf[MAX_PATH];
    DWORD n = GetModuleFileNameW(mod, buf, MAX_PATH);
    std::wstring p(buf, n);
    size_t s = p.find_last_of(L"\\/");
    return s == std::wstring::npos ? L"." : p.substr(0, s);
}

// ---------------------------------------------------------------- SrvHeap
bool SrvHeap::Create(ID3D12Device* dev, UINT capacity) {
    D3D12_DESCRIPTOR_HEAP_DESC d{};
    d.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    d.NumDescriptors = capacity;
    d.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(dev->CreateDescriptorHeap(&d, IID_PPV_ARGS(&heap)))) return false;
    inc_ = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    cpu0_ = heap->GetCPUDescriptorHandleForHeapStart();
    gpu0_ = heap->GetGPUDescriptorHandleForHeapStart();
    free_.clear();
    for (UINT i = capacity; i > 0; --i) free_.push_back(i - 1);
    return true;
}

void SrvHeap::Destroy() {
    if (heap) heap->Release();
    heap = nullptr;
    free_.clear();
}

bool SrvHeap::Alloc(D3D12_CPU_DESCRIPTOR_HANDLE* cpu, D3D12_GPU_DESCRIPTOR_HANDLE* gpu) {
    if (free_.empty()) return false;
    UINT i = free_.back();
    free_.pop_back();
    cpu->ptr = cpu0_.ptr + (SIZE_T)i * inc_;
    gpu->ptr = gpu0_.ptr + (UINT64)i * inc_;
    return true;
}

void SrvHeap::Free(D3D12_CPU_DESCRIPTOR_HANDLE cpu) {
    free_.push_back((UINT)((cpu.ptr - cpu0_.ptr) / inc_));
}

void SrvHeap::ImGuiAlloc(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE* cpu, D3D12_GPU_DESCRIPTOR_HANDLE* gpu) {
    *cpu = {}; *gpu = {};
    static_cast<SrvHeap*>(info->UserData)->Alloc(cpu, gpu);
}

void SrvHeap::ImGuiFree(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE cpu, D3D12_GPU_DESCRIPTOR_HANDLE) {
    static_cast<SrvHeap*>(info->UserData)->Free(cpu);
}

// ---------------------------------------------------------------- SpriteBank
#pragma pack(push, 1)
struct PakEntry { char name[48]; uint32_t w, h, off; };
#pragma pack(pop)

static std::vector<uint8_t> ReadFile(const std::wstring& path) {
    std::vector<uint8_t> out;
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") || !f) return out;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    out.resize(n);
    if (fread(out.data(), 1, n, f) != (size_t)n) out.clear();
    fclose(f);
    return out;
}

static double ElapsedMs(LARGE_INTEGER start) {
    LARGE_INTEGER end{}, freq{}; QueryPerformanceCounter(&end); QueryPerformanceFrequency(&freq);
    return double(end.QuadPart - start.QuadPart) * 1000.0 / double(freq.QuadPart);
}

bool SpriteBank::ReleaseUpload() {
    if (uploadSubmitted_) {
        const UINT64 done = uploadFence_->GetCompletedValue();
        // Device removal permits cleanup, but never counts as a successful upload.
        if (done == UINT64_MAX) {
            if (onGpuFailure) onGpuFailure("upload-release", DXGI_ERROR_DEVICE_REMOVED);
        } else if (!uploadSignaled_ || done < 1) return false;
    }
    for (auto* u : uploads_) u->Release();
    uploads_.clear();
    if (uploadList_) uploadList_->Release(); uploadList_ = nullptr;
    if (uploadAlloc_) uploadAlloc_->Release(); uploadAlloc_ = nullptr;
    if (uploadFence_) uploadFence_->Release(); uploadFence_ = nullptr;
    if (uploadEvent_) CloseHandle(uploadEvent_); uploadEvent_ = nullptr;
    uploadSubmitted_ = uploadSignaled_ = false;
    return true;
}

bool SpriteBank::BeginUpload(ID3D12Device* dev) {
    if (!ReleaseUpload()) { error = "previous texture upload still in flight"; return false; }
    uploadMs = fenceWaitMs = 0;
    QueryPerformanceCounter(&uploadStarted_);
    if (FAILED(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&uploadFence_))) ||
        FAILED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&uploadAlloc_))) ||
        FAILED(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, uploadAlloc_, nullptr, IID_PPV_ARGS(&uploadList_)))) {
        error = "texture upload command objects"; ReleaseUpload(); return false;
    }
    uploadEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!uploadEvent_) { error = "texture upload event"; ReleaseUpload(); return false; }
    return true;
}

bool SpriteBank::RecordRgba(const char* name, UINT width, UINT height, const unsigned char* pixels,
                           ID3D12Device* dev, SrvHeap& heap, bool alpha8) {
    return RecordTexture(name, width, height, alpha8 ? DXGI_FORMAT_R8_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM, pixels, dev, heap);
}

// R8 (font atlas, read as (1, 1, 1, value)), RGBA8, or BC7 (width and height multiples of 4, 16 bytes per 4x4 block).
bool SpriteBank::RecordTexture(const char* name, UINT width, UINT height, DXGI_FORMAT format, const unsigned char* pixels,
                              ID3D12Device* dev, SrvHeap& heap) {
        const bool alpha8 = format == DXGI_FORMAT_R8_UNORM, bc7 = format == DXGI_FORMAT_BC7_UNORM;
        const size_t rowBytes = bc7 ? size_t(width / 4) * 16 : size_t(width) * (alpha8 ? 1 : 4);
        const UINT rows = bc7 ? height / 4 : height;
        D3D12_RESOURCE_DESC td{};
        td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        td.Width = width;
        td.Height = height;
        td.DepthOrArraySize = 1;
        td.MipLevels = 1;
        td.Format = format;
        td.SampleDesc.Count = 1;
        D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
        ID3D12Resource* tex = nullptr;
        if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&tex)))) {
            error = "texture resource"; return false;
        }

        D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp;
        UINT64 total = 0;
        dev->GetCopyableFootprints(&td, 0, 1, 0, &fp, nullptr, nullptr, &total);
        D3D12_RESOURCE_DESC bd{};
        bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        bd.Width = total;
        bd.Height = bd.DepthOrArraySize = bd.MipLevels = 1;
        bd.SampleDesc.Count = 1;
        bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        D3D12_HEAP_PROPERTIES up{D3D12_HEAP_TYPE_UPLOAD};
        ID3D12Resource* buf = nullptr;
        if (FAILED(dev->CreateCommittedResource(&up, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&buf)))) {
            tex->Release();
            error = "texture upload buffer"; return false;
        }
        uint8_t* dst = nullptr;
        D3D12_RANGE empty{0, 0};
        if (FAILED(buf->Map(0, &empty, reinterpret_cast<void**>(&dst)))) {
            buf->Release(); tex->Release(); error = "texture upload map"; return false;
        }
        for (uint32_t y = 0; y < rows; ++y)
            memcpy(dst + fp.Offset + (size_t)y * fp.Footprint.RowPitch, pixels + (size_t)y * rowBytes, rowBytes);
        buf->Unmap(0, nullptr);

        D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
        D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
        if (!heap.Alloc(&cpu, &gpu)) {
            buf->Release(); tex->Release(); error = "texture descriptor capacity"; return false;
        }
        // Retain all referenced resources before recording. An aborted unsubmitted
        // batch is safe to release; a submitted incomplete batch is not.
        uploads_.push_back(buf);
        res_.push_back(tex);
        cpu_.push_back(cpu);

        D3D12_TEXTURE_COPY_LOCATION s{buf, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        s.PlacedFootprint = fp;
        D3D12_TEXTURE_COPY_LOCATION d{tex, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        d.SubresourceIndex = 0;
        uploadList_->CopyTextureRegion(&d, 0, 0, 0, &s, nullptr);
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource = tex;
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        b.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        uploadList_->ResourceBarrier(1, &b);
        D3D12_SHADER_RESOURCE_VIEW_DESC sd{};
        sd.Format = format;
        sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        sd.Shader4ComponentMapping = alpha8 ? D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(
            D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1, D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1,
            D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1, D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0)
                                            : D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        sd.Texture2D.MipLevels = 1;
        dev->CreateShaderResourceView(tex, &sd, cpu);
        Sprite sp;
        sp.tex = (ImTextureID)gpu.ptr;
        sp.w = (float)width;
        sp.h = (float)height;
        map_[name] = sp;
        return true;
}

bool SpriteBank::EndUpload(ID3D12CommandQueue* queue) {
    if (FAILED(uploadList_->Close())) { error = "texture upload list close"; ReleaseUpload(); return false; }
    ID3D12CommandList* lists[] = {uploadList_};
    queue->ExecuteCommandLists(1, lists);
    uploadSubmitted_ = true;
    // On Signal/event/timeout failure keep allocator, list, uploads and textures
    // alive. In particular a failed signal is not evidence that the copy finished.
    if (FAILED(queue->Signal(uploadFence_, 1))) { error = "texture upload queue signal"; return false; }
    uploadSignaled_ = true;
    LARGE_INTEGER wait{}; QueryPerformanceCounter(&wait);
    UINT64 done = uploadFence_->GetCompletedValue();
    if (done != UINT64_MAX && done < 1) {
        if (FAILED(uploadFence_->SetEventOnCompletion(1, uploadEvent_))) {
            error = "texture upload completion event"; return false;
        }
        if (WaitForSingleObject(uploadEvent_, 5000) != WAIT_OBJECT_0) {
            fenceWaitMs = ElapsedMs(wait); error = "texture upload completion timeout"; return false;
        }
        done = uploadFence_->GetCompletedValue();
    }
    fenceWaitMs = ElapsedMs(wait);
    uploadMs = ElapsedMs(uploadStarted_) - fenceWaitMs;
    if (done == UINT64_MAX || done < 1) {
        if (onGpuFailure) onGpuFailure("upload-fence", done == UINT64_MAX ? DXGI_ERROR_DEVICE_REMOVED : E_FAIL);
        error = "texture upload device removed or incomplete"; return false;
    }
    return ReleaseUpload();
}

// FNV-1a over the cell's 8-byte words, row by row; 0 = no visible pixel. Same as the icon_hash column of
// yongye_icons.h.
uint64_t SpriteBank::CellHash(const unsigned char* atlas, UINT width, UINT cell) {
    const UINT px = width / kIconCols, x0 = cell % kIconCols * px, y0 = cell / kIconCols * px;
    uint64_t h = 0xcbf29ce484222325ull, alpha = 0;
    for (UINT y = 0; y < px; ++y) {
        const unsigned char* row = atlas + (size_t(y0 + y) * width + x0) * 4;
        for (UINT k = 0; k < px / 2; ++k) {
            uint64_t w;
            memcpy(&w, row + k * 8, 8);
            alpha |= w & 0xFF000000FF000000ull;
            h = (h ^ w) * 0x100000001b3ull;
        }
    }
    return alpha ? (h ? h : 1) : 0;
}

// Every 8 bytes (the last zero-padded) mixed with their position, summed and xor-folded: tells a changed sprite from
// its BC7 copy, nothing security related. Must stay equal to UiPakHash.Hash (Build-UiBc7Pak.ps1).
uint64_t SpriteBank::ContentHash(const unsigned char* p, size_t len) {
    const uint64_t K1 = 0x9E3779B97F4A7C15ull, M1 = 0xBF58476D1CE4E5B9ull, M2 = 0x94D049BB133111EBull;
    uint64_t sum = 0, x = 0;
    const size_t n = (len + 7) / 8;
    for (size_t i = 0; i < n; ++i) {
        uint64_t w = 0;
        const size_t at = i * 8;
        memcpy(&w, p + at, (std::min)(size_t(8), len - at));
        uint64_t v = w + uint64_t(i + 1) * K1;
        v ^= v >> 30; v *= M1; v ^= v >> 27; v *= M2; v ^= v >> 31;
        sum += v; x ^= v * K1;
    }
    return sum ^ ((x << 32) | (x >> 32)) ^ uint64_t(len);
}

#pragma pack(push, 1)
struct Bc7Entry { char name[48]; uint32_t w, h; uint64_t hash; uint32_t format, off, size; };
#pragma pack(pop)

bool SpriteBank::Load(const std::wstring& pakPath, ID3D12Device* dev, ID3D12CommandQueue* queue, SrvHeap& heap) {
    heap_ = &heap;
    std::vector<uint8_t> pak = ReadFile(pakPath);
    if (pak.size() < 12 || memcmp(pak.data(), "AWPK", 4) != 0) { error = "abyss_ui.pak missing or invalid"; return false; }
    uint32_t count;
    memcpy(&count, pak.data() + 8, 4);
    if (!count || count > (pak.size() - 12) / sizeof(PakEntry)) { error = "invalid sprite table"; return false; }
    const PakEntry* ents = reinterpret_cast<const PakEntry*>(pak.data() + 12);
    for (uint32_t i = 0; i < count; ++i) {
        const auto& e = ents[i];
        const UINT64 bytes = UINT64(e.w) * e.h * 4;
        if (!e.w || !e.h || e.w > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION || e.h > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
            e.off > pak.size() || bytes > pak.size() - e.off) { error = "invalid sprite pixel range"; return false; }
    }
    // BC7 copies (abyss_ui_bc7.pak beside abyss_ui.pak). A bad or missing file only means RGBA for everything.
    std::wstring bc7Path = pakPath;
    if (bc7Path.size() > 4 && _wcsicmp(bc7Path.c_str() + bc7Path.size() - 4, L".pak") == 0) bc7Path.insert(bc7Path.size() - 4, L"_bc7");
    else bc7Path.clear();
    std::vector<uint8_t> bc7 = bc7Path.empty() ? std::vector<uint8_t>() : ReadFile(bc7Path);
    std::unordered_map<std::string, const Bc7Entry*> copies;
    if (bc7.size() >= 12 && memcmp(bc7.data(), "AWBC", 4) == 0) {
        uint32_t version = 0, n = 0;
        memcpy(&version, bc7.data() + 4, 4); memcpy(&n, bc7.data() + 8, 4);
        if (version == 1 && n <= (bc7.size() - 12) / sizeof(Bc7Entry)) {
            const Bc7Entry* b = reinterpret_cast<const Bc7Entry*>(bc7.data() + 12);
            for (uint32_t i = 0; i < n; ++i)
                if (b[i].format == DXGI_FORMAT_BC7_UNORM && b[i].w && b[i].h && b[i].w % 4 == 0 && b[i].h % 4 == 0 &&
                    uint64_t(b[i].w / 4) * (b[i].h / 4) * 16 == b[i].size && b[i].off <= bc7.size() && b[i].size <= bc7.size() - b[i].off)
                    copies[std::string(b[i].name, strnlen(b[i].name, 48))] = &b[i];
        }
    }
    LARGE_INTEGER hashStart{}; double hashing = 0;
    if (!BeginUpload(dev)) return false;
    for (uint32_t i = 0; i < count; ++i) {   // (the preview loads more paks after this one: only YY_ICONS_S sets the hashes)
        const auto& e = ents[i];
        std::string name(e.name, strnlen(e.name, 48));
        if (name == "YY_ICONS_S" && e.w % kIconCols == 0 && e.h % (e.w / kIconCols) == 0 && (e.w / kIconCols) % 2 == 0) {
            const UINT cells = e.h / (e.w / kIconCols) * kIconCols;
            iconCells_.assign(cells, 0);
            for (UINT c = 0; c < cells; ++c) iconCells_[c] = CellHash(pak.data() + e.off, e.w, c);
        }
        const auto copy = copies.find(name);
        bool useBc7 = false;
        if (copy != copies.end() && copy->second->w == e.w && copy->second->h == e.h) {
            QueryPerformanceCounter(&hashStart);
            useBc7 = ContentHash(pak.data() + e.off, size_t(e.w) * e.h * 4) == copy->second->hash;
            hashing += ElapsedMs(hashStart);
            staleBc7 += useBc7 ? 0 : 1;
        } else if (copy != copies.end()) ++staleBc7;
        const bool ok = useBc7 ? RecordTexture(name.c_str(), e.w, e.h, DXGI_FORMAT_BC7_UNORM, bc7.data() + copy->second->off, dev, heap)
                               : RecordRgba(name.c_str(), e.w, e.h, pak.data() + e.off, dev, heap);
        if (!ok) { ReleaseUpload(); return false; }
        if (useBc7) { ++bc7Sprites; spriteMB += copy->second->size / 1048576.0; }
        else { ++rgbaSprites; spriteMB += double(e.w) * e.h * 4 / 1048576.0; }
    }
    hashMs += hashing;
    if (!EndUpload(queue)) return false;
    return !map_.empty();
}

bool SpriteBank::AddRgba(const char* name, UINT width, UINT height, const unsigned char* pixels,
                        ID3D12Device* dev, ID3D12CommandQueue* queue, SrvHeap& heap) {
    if (!name || !pixels || !width || !height || width > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
        height > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION || map_.count(name)) { error = "invalid added texture"; return false; }
    heap_ = &heap;
    if (!BeginUpload(dev)) return false;
    if (!RecordRgba(name, width, height, pixels, dev, heap)) { ReleaseUpload(); return false; }
    return EndUpload(queue);
}

bool SpriteBank::AddAlpha8(const char* name, UINT width, UINT height, const unsigned char* pixels,
                          ID3D12Device* dev, ID3D12CommandQueue* queue, SrvHeap& heap) {
    if (!name || !pixels || !width || !height || width > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
        height > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION || map_.count(name)) { error = "invalid added texture"; return false; }
    heap_ = &heap;
    if (!BeginUpload(dev)) return false;
    if (!RecordRgba(name, width, height, pixels, dev, heap, true)) { ReleaseUpload(); return false; }
    return EndUpload(queue);
}

bool SpriteBank::AddRgbaAsync(const std::vector<RgbaItem>& items, ID3D12Device* dev, ID3D12CommandQueue* queue, SrvHeap& heap) {
    error.clear();
    if (!ReleaseUpload()) return false;   // the previous batch is still copying (error stays empty)
    heap_ = &heap;
    std::vector<std::string> recorded;
    for (const auto& it : items) {
        if (it.name.empty() || !it.pixels || !it.width || !it.height || it.width > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
            it.height > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION || map_.count(it.name)) continue;
        if (recorded.empty() && !BeginUpload(dev)) return false;
        if (!RecordRgba(it.name.c_str(), it.width, it.height, it.pixels, dev, heap)) break;   // keep what is recorded
        recorded.push_back(it.name);
        asyncOf_[it.name] = res_.size() - 1;
    }
    if (recorded.empty()) { ReleaseUpload(); return error.empty(); }
    // A texture whose copy never runs must not be drawn: on failure its name is taken back
    // (the resource stays in res_ and goes with Release()).
    auto takeBack = [&] { for (const auto& n : recorded) { map_.erase(n); asyncOf_.erase(n); } };
    if (FAILED(uploadList_->Close())) { error = "texture upload list close"; takeBack(); ReleaseUpload(); return false; }
    ID3D12CommandList* lists[] = {uploadList_};
    queue->ExecuteCommandLists(1, lists);
    uploadSubmitted_ = true;
    if (const HRESULT hr = queue->Signal(uploadFence_, 1); FAILED(hr)) {
        if (onGpuFailure) onGpuFailure("upload-signal", hr);
        error = "texture upload queue signal"; return false;   // retained until device loss
    }
    uploadSignaled_ = true;
    return true;
}

bool SpriteBank::AddAlpha8Empty(const char* name, UINT width, UINT height, ID3D12Device* dev, SrvHeap& heap) {
    error.clear();
    if (!name || !width || !height || width > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION || height > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
        map_.count(name)) { error = "invalid added texture"; return false; }
    heap_ = &heap;
    D3D12_RESOURCE_DESC td{};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = width;
    td.Height = height;
    td.DepthOrArraySize = 1;
    td.MipLevels = 1;
    td.Format = DXGI_FORMAT_R8_UNORM;
    td.SampleDesc.Count = 1;
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
    ID3D12Resource* tex = nullptr;   // committed resources come zeroed: no copy needed
    if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&tex)))) {
        error = "texture resource"; return false;
    }
    D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
    D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
    if (!heap.Alloc(&cpu, &gpu)) { tex->Release(); error = "texture descriptor capacity"; return false; }
    res_.push_back(tex);
    cpu_.push_back(cpu);
    resOf_[name] = res_.size() - 1;
    D3D12_SHADER_RESOURCE_VIEW_DESC sd{};
    sd.Format = DXGI_FORMAT_R8_UNORM;
    sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sd.Shader4ComponentMapping = D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(
        D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1, D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1,
        D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1, D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0);
    sd.Texture2D.MipLevels = 1;
    dev->CreateShaderResourceView(tex, &sd, cpu);
    Sprite sp;
    sp.tex = (ImTextureID)gpu.ptr;
    sp.w = (float)width;
    sp.h = (float)height;
    map_[name] = sp;
    return true;
}

bool SpriteBank::RowsIdle() const {
    if (!rowFence_) return true;
    const UINT64 done = rowFence_->GetCompletedValue();
    if (done == UINT64_MAX) {
        if (onGpuFailure) onGpuFailure("rows-fence", DXGI_ERROR_DEVICE_REMOVED);
        return true;   // device removal permits reuse / cleanup
    }
    return done >= rowValue_;
}

void SpriteBank::ReleaseRows() {
    if (!RowsIdle()) return;   // still copying: kept (a process ending takes it)
    if (rowBuf_) { rowBuf_->Unmap(0, nullptr); rowBuf_->Release(); }
    if (rowList_) rowList_->Release();
    if (rowAlloc_) rowAlloc_->Release();
    if (rowFence_) rowFence_->Release();
    rowBuf_ = nullptr; rowMap_ = nullptr; rowBufSize_ = 0; rowList_ = nullptr; rowAlloc_ = nullptr; rowFence_ = nullptr; rowValue_ = 0;
}

bool SpriteBank::UpdateAlpha8RowsAsync(const char* name, UINT y0, UINT rows, const unsigned char* pixels,
                                       ID3D12Device* dev, ID3D12CommandQueue* queue) {
    error.clear();
    if (!RowsIdle()) return false;   // the last copy is still running (error stays empty)
    const auto at = name ? resOf_.find(name) : resOf_.end();
    if (at == resOf_.end() || !pixels || !rows) { error = "no texture to update"; return false; }
    ID3D12Resource* tex = res_[at->second];
    const D3D12_RESOURCE_DESC td = tex->GetDesc();
    if (td.Format != DXGI_FORMAT_R8_UNORM || UINT64(y0) + rows > td.Height) { error = "texture update out of range"; return false; }
    const UINT width = UINT(td.Width), pitch = (width + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) & ~(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1);
    const UINT64 need = UINT64(pitch) * rows;
    if (!rowFence_) {   // first copy: the list, its allocator and the fence, kept from now on
        if (FAILED(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&rowFence_))) ||
            FAILED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&rowAlloc_))) ||
            FAILED(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, rowAlloc_, nullptr, IID_PPV_ARGS(&rowList_))) ||
            FAILED(rowList_->Close())) {
            error = "texture update command objects"; ReleaseRows(); return false;
        }
        rowValue_ = 0;
    }
    if (rowBufSize_ < need) {   // the staging buffer grows to the largest band so far (whole texture at most), mapped for good
        if (rowBuf_) { rowBuf_->Unmap(0, nullptr); rowBuf_->Release(); rowBuf_ = nullptr; rowMap_ = nullptr; rowBufSize_ = 0; }
        const UINT64 size = std::max<UINT64>(need, std::min<UINT64>(UINT64(pitch) * td.Height, UINT64(pitch) * 256));
        D3D12_RESOURCE_DESC bd{};
        bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        bd.Width = size;
        bd.Height = bd.DepthOrArraySize = bd.MipLevels = 1;
        bd.SampleDesc.Count = 1;
        bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        D3D12_HEAP_PROPERTIES up{D3D12_HEAP_TYPE_UPLOAD};
        if (FAILED(dev->CreateCommittedResource(&up, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&rowBuf_)))) {
            rowBuf_ = nullptr; error = "texture update buffer"; return false;
        }
        D3D12_RANGE empty{0, 0};
        if (FAILED(rowBuf_->Map(0, &empty, reinterpret_cast<void**>(&rowMap_)))) {
            rowBuf_->Release(); rowBuf_ = nullptr; rowMap_ = nullptr; error = "texture update map"; return false;
        }
        rowBufSize_ = size;
    }
    if (FAILED(rowAlloc_->Reset()) || FAILED(rowList_->Reset(rowAlloc_, nullptr))) { error = "texture update list reset"; return false; }
    for (UINT y = 0; y < rows; ++y) memcpy(rowMap_ + size_t(y) * pitch, pixels + size_t(y) * width, width);
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = tex;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;   // the frames before draw from it: the queue orders the copy after them
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
    rowList_->ResourceBarrier(1, &b);
    D3D12_TEXTURE_COPY_LOCATION s{rowBuf_, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    s.PlacedFootprint.Offset = 0;
    s.PlacedFootprint.Footprint = {DXGI_FORMAT_R8_UNORM, width, rows, 1, pitch};
    D3D12_TEXTURE_COPY_LOCATION d{tex, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    d.SubresourceIndex = 0;
    rowList_->CopyTextureRegion(&d, 0, y0, 0, &s, nullptr);
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    rowList_->ResourceBarrier(1, &b);
    if (FAILED(rowList_->Close())) { error = "texture update list close"; return false; }
    ID3D12CommandList* lists[] = {rowList_};
    queue->ExecuteCommandLists(1, lists);
    if (const HRESULT hr = queue->Signal(rowFence_, ++rowValue_); FAILED(hr)) {
        if (onGpuFailure) onGpuFailure("rows-signal", hr);
        error = "texture update queue signal"; return false;   // kept until device loss
    }
    return true;
}

bool SpriteBank::Retire(const std::string& name, UINT64 fence) {
    const auto at = asyncOf_.find(name);
    if (at == asyncOf_.end() || !ReleaseUpload()) return false;   // the copy into it may still be running
    retired_.push_back({at->second, fence});
    map_.erase(name);
    asyncOf_.erase(at);
    return true;
}

size_t SpriteBank::Reclaim(UINT64 completedFence) {
    size_t freed = 0;
    for (size_t k = 0; k < retired_.size();) {
        const auto [i, fence] = retired_[k];
        if (completedFence == UINT64_MAX) {
            if (onGpuFailure) onGpuFailure("reclaim-fence", DXGI_ERROR_DEVICE_REMOVED);
        } else if (completedFence < fence) { ++k; continue; }
        if (res_[i]) { res_[i]->Release(); res_[i] = nullptr; if (heap_) heap_->Free(cpu_[i]); ++freed; }
        retired_[k] = retired_.back(); retired_.pop_back();
    }
    return freed;
}

void SpriteBank::Release() {
    if (!ReleaseUpload()) { error = "texture upload still in flight; resources retained"; return; }
    if (!RowsIdle()) { error = "texture update still in flight; resources retained"; return; }
    ReleaseRows();
    for (size_t i = 0; i < res_.size(); ++i) {
        if (!res_[i]) continue;   // retired and freed
        res_[i]->Release();
        if (heap_) heap_->Free(cpu_[i]);
    }
    res_.clear();
    cpu_.clear();
    map_.clear();
    resOf_.clear();
    asyncOf_.clear();
    retired_.clear();
}

const Sprite& SpriteBank::Get(const char* name) const {
    static const Sprite none;
    auto it = map_.find(name);
    return it == map_.end() ? none : it->second;
}
