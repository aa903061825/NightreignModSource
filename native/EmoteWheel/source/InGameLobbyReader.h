#pragma once
// Game side of InGameLobbyShared.h: opens the launcher's shared textures in D3D12 and picks the one to draw.
// Render thread only. Never waits on the GPU: a frame whose copy hasn't finished is simply drawn a frame later.
#include <Windows.h>
#include <d3d12.h>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include "InGameLobbyShared.h"

namespace igl {
struct Descriptors {
    std::function<bool(D3D12_CPU_DESCRIPTOR_HANDLE*, D3D12_GPU_DESCRIPTOR_HANDLE*)> allocate;
    std::function<void(D3D12_CPU_DESCRIPTOR_HANDLE)> release;
};

class FrameReader {
public:
    struct Frame { ID3D12Resource* texture = nullptr; D3D12_GPU_DESCRIPTOR_HANDLE srv{}; unsigned width = 0, height = 0; long long frames = 0; };

    void Attach(ID3D12Device* device, Descriptors descriptors, DWORD pid) {
        device_ = device; descriptors_ = std::move(descriptors); pid_ = pid;
        prefix_ = std::wstring(kNamePrefix) + std::to_wstring(pid);
    }
    // Everything released. The caller guarantees the GPU no longer uses the textures (or calls it at shutdown).
    void Detach() noexcept {
        CloseSession(); Collect(true);
        if (header_) { UnmapViewOfFile(const_cast<Header*>(header_)); header_ = nullptr; }
        if (mapping_) { CloseHandle(mapping_); mapping_ = nullptr; }
        device_ = nullptr;
    }

    // The texture to draw this frame. False: nothing yet (launcher not rendering, or first frame still coming).
    bool Acquire(Frame* out) noexcept {
        Collect(false);
        if (!device_ || !Map()) return false;
        const long session = InterlockedCompareExchange(&header_->session, 0, 0);
        if (session == 0) { if (session_) CloseSession(); return false; }
        if (session != session_ && !OpenSession(session)) return false;
        const long generation = InterlockedCompareExchange(&header_->generation, 0, 0);
        if (generation == 0) return false;
        if (generation != generation_ && !OpenGeneration(generation)) return false;
        const long index = InterlockedCompareExchange(&header_->index, 0, 0);
        if (index >= 0 && index < kTextures && index != current_ && written_ &&
            written_->GetCompletedValue() >= header_->slots[index].written && header_->slots[index].written != 0) {
            InterlockedExchange(&header_->claim, index);
            if (InterlockedCompareExchange(&header_->index, 0, 0) == index &&
                InterlockedCompareExchange(&header_->generation, 0, 0) == generation_ &&
                InterlockedCompareExchange(&header_->session, 0, 0) == session_) current_ = index;
            else InterlockedExchange(&header_->claim, current_);
        }
        if (current_ < 0 || !textures_[current_].resource) return false;
        out->texture = textures_[current_].resource; out->srv = textures_[current_].gpu;
        out->width = width_; out->height = height_; out->frames = header_->frames;
        used_ = current_;
        return true;
    }
    // After the command list that sampled the texture went to the queue.
    void Submitted(ID3D12CommandQueue* queue) noexcept {
        if (used_ < 0 || !read_ || !header_) return;
        const UINT64 done = read_->GetCompletedValue();
        if (ticket_ < done) ticket_ = done;
        const UINT64 ticket = ++ticket_;
        if (SUCCEEDED(queue->Signal(read_.Get(), ticket)) && InterlockedCompareExchange(&header_->session, 0, 0) == session_)
            header_->slots[used_].readTicket = ticket;
        lastTicket_ = ticket;
        used_ = -1;
    }
    // The overlay is closed: give the texture on screen back (after the last frame using it was Submitted).
    void Release() noexcept { if (header_ && session_ && InterlockedCompareExchange(&header_->session, 0, 0) == session_) InterlockedExchange(&header_->claim, -1); current_ = -1; }
    const std::wstring& LastError() const noexcept { return error_; }

private:
    template<class T> struct Ref {
        T* p = nullptr;
        ~Ref() { Reset(); }
        void Reset() noexcept { if (p) { p->Release(); p = nullptr; } }
        T* Get() const noexcept { return p; }
        T** Put() noexcept { Reset(); return &p; }
        T* operator->() const noexcept { return p; }
        explicit operator bool() const noexcept { return p != nullptr; }
    };
    struct Texture { ID3D12Resource* resource = nullptr; D3D12_CPU_DESCRIPTOR_HANDLE cpu{}; D3D12_GPU_DESCRIPTOR_HANDLE gpu{}; };
    struct Garbage { Texture texture; ID3D12Fence* fence = nullptr; UINT64 ticket = 0; };

    bool Map() noexcept {
        if (header_) return true;
        const ULONGLONG now = GetTickCount64();
        if (now < nextMapTry_) return false;
        // Only called while the lobby is open, and the launcher maps it ~0.2 s after the first open: retrying once a
        // second cost the player up to a whole second on every cold open.
        nextMapTry_ = now + 50;
        mapping_ = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, (prefix_ + L".map").c_str());
        if (!mapping_) return false;
        header_ = static_cast<Header*>(MapViewOfFile(mapping_, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Header)));
        if (!header_ || header_->magic != kMagic || header_->version != kVersion) {
            if (header_) { UnmapViewOfFile(const_cast<Header*>(header_)); header_ = nullptr; }
            CloseHandle(mapping_); mapping_ = nullptr; error_ = L"map"; return false;
        }
        return true;
    }
    template<class T> bool OpenByName(const std::wstring& name, T** out) noexcept {
        HANDLE handle = nullptr;
        HRESULT hr = device_->OpenSharedHandleByName(name.c_str(), GENERIC_ALL, &handle);
        if (FAILED(hr)) { error_ = L"open " + name; return false; }
        hr = device_->OpenSharedHandle(handle, __uuidof(T), reinterpret_cast<void**>(out));
        CloseHandle(handle);
        if (FAILED(hr)) { error_ = L"open shared " + name; return false; }
        return true;
    }
    bool OpenSession(long session) noexcept {
        CloseSession();
        objects_ = prefix_ + L"." + std::to_wstring(session);
        if (!OpenByName(objects_ + L".written", written_.Put()) || !OpenByName(objects_ + L".read", read_.Put())) { written_.Reset(); read_.Reset(); return false; }
        session_ = session; ticket_ = read_->GetCompletedValue();
        return true;
    }
    bool OpenGeneration(long generation) noexcept {
        DropTextures();
        const unsigned width = header_->width, height = header_->height;
        for (int i = 0; i < kTextures; ++i) {
            Texture t{};
            if (!OpenByName(objects_ + L".g" + std::to_wstring(generation) + L".t" + std::to_wstring(i), &t.resource)) { DropTextures(); return false; }
            if (!descriptors_.allocate || !descriptors_.allocate(&t.cpu, &t.gpu)) { t.resource->Release(); DropTextures(); error_ = L"descriptor"; return false; }
            D3D12_SHADER_RESOURCE_VIEW_DESC view{};
            view.Format = DXGI_FORMAT_B8G8R8A8_UNORM; view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; view.Texture2D.MipLevels = 1;
            device_->CreateShaderResourceView(t.resource, &view, t.cpu);
            textures_[i] = t;
        }
        generation_ = generation; width_ = width; height_ = height; current_ = -1;
        InterlockedExchange(&header_->claim, -1);
        return true;
    }
    // Textures go to the garbage list until the read fence passes the last frame that used them.
    void DropTextures() noexcept {
        for (auto& t : textures_) {
            if (!t.resource) continue;
            if (read_) read_->AddRef();
            garbage_.push_back({t, read_.Get(), lastTicket_});
            t = {};
        }
        generation_ = 0; current_ = -1; used_ = -1;
    }
    void CloseSession() noexcept {
        DropTextures();
        written_.Reset(); read_.Reset();
        session_ = 0; ticket_ = 0; lastTicket_ = 0;
    }
    void Collect(bool all) noexcept {
        for (std::size_t i = 0; i < garbage_.size();) {
            auto& g = garbage_[i];
            if (all || !g.fence || g.fence->GetCompletedValue() >= g.ticket) {
                if (g.texture.resource) g.texture.resource->Release();
                if (descriptors_.release && g.texture.cpu.ptr) descriptors_.release(g.texture.cpu);
                if (g.fence) g.fence->Release();
                garbage_[i] = garbage_.back(); garbage_.pop_back();
            } else ++i;
        }
    }

    ID3D12Device* device_ = nullptr;
    Descriptors descriptors_{};
    DWORD pid_ = 0;
    std::wstring prefix_, objects_, error_;
    HANDLE mapping_ = nullptr;
    Header* header_ = nullptr;
    ULONGLONG nextMapTry_ = 0;
    long session_ = 0, generation_ = 0;
    unsigned width_ = 0, height_ = 0;
    Ref<ID3D12Fence> written_, read_;
    Texture textures_[kTextures]{};
    int current_ = -1, used_ = -1;
    UINT64 ticket_ = 0, lastTicket_ = 0;
    std::vector<Garbage> garbage_;
};
}
