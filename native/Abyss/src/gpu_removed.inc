// Included by dll_main.cpp. Only existing failure paths call into this file.
// Never enable DRED, install a listener, poll a healthy device or change its state.
#pragma once
#include <psapi.h>

namespace abyss_removed {
struct Bytes {
    char text[24] = "na";
    void Set(UINT64 n) { sprintf_s(text, "%llu", n); }
};

struct Segment {
    Bytes usage, budget;
    HRESULT Read(IDXGIAdapter3* adapter, DXGI_MEMORY_SEGMENT_GROUP group) {
        DXGI_QUERY_VIDEO_MEMORY_INFO info{};
        const HRESULT hr = adapter->QueryVideoMemoryInfo(0, group, &info);
        if (SUCCEEDED(hr)) { usage.Set(info.CurrentUsage); budget.Set(info.Budget); }
        return hr;
    }
};

struct Dred {
    HRESULT crumbsHr = E_NOINTERFACE, faultHr = E_NOINTERFACE;
    char nodes[1280] = "unavailable", va[24] = "unavailable";
    char live[24] = "na", freed[24] = "na";

    // Keep the previous 16-node limit. Only copy counters and pointer values,
    // never dereference command lists, queues or potentially stale object names.
    template<class Crumbs, class Fault>
    void Format(const Crumbs& crumbs, const Fault& fault) {
        if (SUCCEEDED(crumbsHr)) {
            auto n = crumbs.pHeadAutoBreadcrumbNode;
            if (!n) strcpy_s(nodes, "empty");
            size_t used = 0;
            for (unsigned i = 0; n && i < 16; ++i, n = n->pNext) {
                const int len = sprintf_s(nodes + used, sizeof(nodes) - used, "%s%lld/%u/%p/%p",
                    i ? "," : "", n->pLastBreadcrumbValue ? static_cast<long long>(*n->pLastBreadcrumbValue) : -1LL,
                    n->BreadcrumbCount, static_cast<void*>(n->pCommandList), static_cast<void*>(n->pCommandQueue));
                if (len < 0) break;
                used += size_t(len);
            }
            if (n) strcat_s(nodes, ",more");
        }
        if (SUCCEEDED(faultHr)) {
            sprintf_s(va, "0x%llX", fault.PageFaultVA);
            const auto a = fault.pHeadExistingAllocationNode, b = fault.pHeadRecentFreedAllocationNode;
            if (a) sprintf_s(live, "%u", unsigned(a->AllocationType));
            if (b) sprintf_s(freed, "%u", unsigned(b->AllocationType));
        }
    }

    void Read(ID3D12Device* device) {
        ID3D12DeviceRemovedExtendedData1* d1 = nullptr;
        if (SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&d1)))) {
            D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT1 c{};
            D3D12_DRED_PAGE_FAULT_OUTPUT1 f{};
            crumbsHr = d1->GetAutoBreadcrumbsOutput1(&c);
            faultHr = d1->GetPageFaultAllocationOutput1(&f);
            Format(c, f);
            d1->Release();
            return;
        }
        ID3D12DeviceRemovedExtendedData* d = nullptr;
        crumbsHr = faultHr = device->QueryInterface(IID_PPV_ARGS(&d));
        if (SUCCEEDED(crumbsHr)) {
            D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT c{};
            D3D12_DRED_PAGE_FAULT_OUTPUT f{};
            crumbsHr = d->GetAutoBreadcrumbsOutput(&c);
            faultHr = d->GetPageFaultAllocationOutput(&f);
            Format(c, f);
            d->Release();
        }
    }
};

// hr describes the failing operation. Only a failed removal reason qualifies:
// a failed upload, timeout or ordinary E_FAIL must not consume the one shot.
__declspec(noinline) static void Report(ID3D12Device* device, const char* step, HRESULT hr,
                                        IDXGISwapChain3* sc = nullptr, HRESULT reason = S_OK) {
    static std::atomic_flag logged = ATOMIC_FLAG_INIT;
    if (!device || !gLog || logged.test(std::memory_order_relaxed)) return;
    if (SUCCEEDED(reason)) reason = device->GetDeviceRemovedReason();
    if (SUCCEEDED(reason) || logged.test_and_set(std::memory_order_relaxed)) return;

    HWND window = gHwnd;
    if (!window && sc) sc->GetHwnd(&window); // InitRenderer can reject before gHwnd is bound.
    const HWND front = GetForegroundWindow();
    const char* foreground = !window ? "na" : (front == window ? "1" : "0");
    Bytes physical, commit;
    PERFORMANCE_INFORMATION mem{};
    if (GetPerformanceInfo(&mem, sizeof(mem))) {
        physical.Set(mem.PhysicalAvailable * mem.PageSize);
        commit.Set(mem.CommitLimit > mem.CommitTotal ? (mem.CommitLimit - mem.CommitTotal) * mem.PageSize : 0);
    }

    Segment local, shared;
    IDXGIFactory4* factory = nullptr;
    HRESULT lookup = sc ? sc->GetParent(IID_PPV_ARGS(&factory)) : E_NOINTERFACE;
    if (FAILED(lookup)) lookup = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
    IDXGIAdapter3* adapter = nullptr;
    if (SUCCEEDED(lookup)) {
        lookup = factory->EnumAdapterByLuid(device->GetAdapterLuid(), IID_PPV_ARGS(&adapter));
        factory->Release();
    }
    const HRESULT localHr = adapter ? local.Read(adapter, DXGI_MEMORY_SEGMENT_GROUP_LOCAL) : lookup;
    const HRESULT sharedHr = adapter ? shared.Read(adapter, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL) : lookup;
    if (adapter) adapter->Release();

    Dred dred;
    dred.Read(device);
    _lock_file(gLog); // Keep the timestamp, payload and flush together, even with background logging.
    Log("ABYSS_GPU_REMOVED|step=%s|hr=0x%08X|device_reason=0x%08X|foreground=%s"
        "|local_used_b=%s|local_budget_b=%s|shared_used_b=%s|shared_budget_b=%s|local_hr=0x%08X|shared_hr=0x%08X"
        "|phys_avail_b=%s|commit_left_b=%s|dred_crumbs_hr=0x%08X|dred_crumbs=%s|dred_fault_hr=0x%08X"
        "|dred_fault_va=%s|dred_live_type=%s|dred_freed_type=%s",
        step, unsigned(hr), unsigned(reason), foreground, local.usage.text, local.budget.text,
        shared.usage.text, shared.budget.text, unsigned(localHr), unsigned(sharedHr),
        physical.text, commit.text, unsigned(dred.crumbsHr), dred.nodes, unsigned(dred.faultHr),
        dred.va, dred.live, dred.freed);
    _unlock_file(gLog);
}
} // namespace abyss_removed
