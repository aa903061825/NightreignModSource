#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "EmotePicker.h"
#include "EmoteLibrary.h"
#include "EmoteI18n.h"
#include <Windows.h>
#include <shobjidl.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <vector>
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")

namespace ew { void Trace(const char* stage, const char* format, ...) noexcept; }

namespace ew::picker {
namespace {
std::atomic<bool> busy{false};
std::mutex noticeLock;
std::string notice; bool hasNotice = false;
template<class T> void Release(T*& p) noexcept { if (p) p->Release(); p = nullptr; }

void Notify(std::string text) {
    std::lock_guard<std::mutex> guard(noticeLock);
    notice = std::move(text); hasNotice = true;
}
std::string Describe(const library::ImportReport& r) {
    char buffer[128]{};
    std::snprintf(buffer, sizeof(buffer), T("已添加 %u 个表情"), static_cast<unsigned>(r.added));
    std::string s = r.added ? std::string(buffer) : std::string(T("没有添加"));
    auto part = [&](unsigned n, const char* format) { if (n) { std::snprintf(buffer, sizeof(buffer), format, n); s += T("，"); s += buffer; } };
    part(r.duplicate, T("%u 个已经有了")); part(r.tooLarge, T("%u 个超过 4 MB")); part(r.unsupported, T("%u 个不是能用的图片"));
    part(r.full, T("%u 个放不下（最多 48 个）")); part(r.failed, T("%u 个读写失败"));
    return s;
}
// Shows the dialog; returns false if it could not be shown at all.
bool Pick(HWND owner, std::vector<std::wstring>& files) {
    IFileOpenDialog* dialog = nullptr; IShellItemArray* items = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) return false;
    DWORD options = 0; dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_ALLOWMULTISELECT | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM);
    const std::wstring filterName = TW(L"图片（GIF / PNG / JPG / WebP）");
    const COMDLG_FILTERSPEC types[] = {{filterName.c_str(), L"*.gif;*.png;*.jpg;*.jpeg;*.webp"}};
    dialog->SetFileTypes(1, types);
    dialog->SetTitle(TW(L"选择要添加的表情（可以多选）").c_str());
    dialog->SetOkButtonLabel(TW(L"添加").c_str());
    const HRESULT shown = dialog->Show(owner);
    bool ok = SUCCEEDED(shown) || shown == HRESULT_FROM_WIN32(ERROR_CANCELLED);
    if (SUCCEEDED(shown) && SUCCEEDED(dialog->GetResults(&items))) {
        DWORD count = 0; items->GetCount(&count);
        for (DWORD i = 0; i < count; ++i) {
            IShellItem* item = nullptr; PWSTR path = nullptr;
            if (SUCCEEDED(items->GetItemAt(i, &item)) && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) { files.push_back(path); CoTaskMemFree(path); }
            Release(item);
        }
    }
    Release(items); Release(dialog);
    return ok;
}
DWORD WINAPI Worker(void* param) {
    const HWND game = static_cast<HWND>(param);
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    // A hidden topmost owner keeps the dialog above a borderless game window.
    RECT area{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    if (game) { MONITORINFO mi{sizeof(mi)}; if (GetMonitorInfoW(MonitorFromWindow(game, MONITOR_DEFAULTTONEAREST), &mi)) area = mi.rcWork; }
    const HWND owner = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP,
        (area.left + area.right) / 2, (area.top + area.bottom) / 3, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (owner) { ShowWindow(owner, SW_SHOWNA); SetForegroundWindow(owner); }
    std::vector<std::wstring> files;
    const bool shown = Pick(owner, files);
    if (owner) DestroyWindow(owner);
    if (game) SetForegroundWindow(game);
    if (!shown) { Notify(T("打不开选择窗口，请用「打开自定义表情文件夹」")); Trace("STICKER_PICKER", "result=show_failed"); }
    else if (files.empty()) { Notify(""); Trace("STICKER_PICKER", "result=cancelled"); }
    else Notify(Describe(library::Import(files)));
    if (SUCCEEDED(com)) CoUninitialize();
    busy = false;
    return 0;
}
}

void Open(void* game) {
    bool expected = false;
    if (!busy.compare_exchange_strong(expected, true)) return;
    const HANDLE thread = CreateThread(nullptr, 0, Worker, game, 0, nullptr);
    if (thread) CloseHandle(thread);
    else { busy = false; Notify(T("打不开选择窗口，请用「打开自定义表情文件夹」")); }
}
bool Busy() { return busy.load(); }
void Recycle(const std::wstring& file) {
    auto* copy = new std::wstring(file);
    const HANDLE thread = CreateThread(nullptr, 0, [](void* p) -> DWORD {
        std::unique_ptr<std::wstring> name(static_cast<std::wstring*>(p));
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE); // shell recycle
        Notify(library::RecycleCustom(*name) ? T("已删除（可以在回收站找回）") : T("删除失败：文件可能正在使用"));
        if (SUCCEEDED(com)) CoUninitialize();
        return 0;
    }, copy, 0, nullptr);
    if (thread) CloseHandle(thread);
    else { delete copy; Notify(T("删除失败")); }
}
bool TakeNotice(std::string& out) {
    std::lock_guard<std::mutex> guard(noticeLock);
    if (!hasNotice) return false;
    out = notice; hasNotice = false;
    return true;
}
}
