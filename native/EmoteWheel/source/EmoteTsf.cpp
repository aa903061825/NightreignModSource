#include "EmoteTsf.h"
#include "EmoteFocusTrace.h"
#include <msctf.h>
#include <olectl.h>
#include <algorithm>
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "uuid.lib")

namespace tsf {
namespace {
constexpr LONG kMaxText = 1024;     // the document is emptied as text commits; this only bounds a runaway IME
constexpr TsViewCookie kView = 1;

// A one-line transitory document. The IME owns its edits under locks; the
// owner only removes committed text, outside any lock, and says so.
class Store final : public ITextStoreACP, public ITfContextOwnerCompositionSink {
public:
    Store(HWND window, Changed changed, CaretRect caret) : window_(window), changed_(changed), caret_(caret) {}
    void Detach() noexcept { if (sink_ != nullptr) { sink_->Release(); sink_ = nullptr; } SetView(nullptr); changed_ = nullptr; }

    STDMETHODIMP QueryInterface(REFIID riid, void** out) override {
        if (out == nullptr) return E_INVALIDARG;
        if (riid == IID_IUnknown || riid == IID_ITextStoreACP) *out = static_cast<ITextStoreACP*>(this);
        else if (riid == IID_ITfContextOwnerCompositionSink) *out = static_cast<ITfContextOwnerCompositionSink*>(this);
        else { *out = nullptr; return E_NOINTERFACE; }
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++refs_; }
    STDMETHODIMP_(ULONG) Release() override { const ULONG n = --refs_; if (n == 0) delete this; return n; }

    // ---- ITextStoreACP
    STDMETHODIMP AdviseSink(REFIID riid, IUnknown* unknown, DWORD mask) override {
        if (unknown == nullptr || riid != IID_ITextStoreACPSink) return E_INVALIDARG;
        ITextStoreACPSink* sink = nullptr;
        if (FAILED(unknown->QueryInterface(IID_ITextStoreACPSink, reinterpret_cast<void**>(&sink)))) return E_NOINTERFACE;
        if (sink_ != nullptr && sink_ != sink) { sink->Release(); return CONNECT_E_ADVISELIMIT; }
        if (sink_ != nullptr) sink->Release(); else sink_ = sink;
        mask_ = mask;
        return S_OK;
    }
    STDMETHODIMP UnadviseSink(IUnknown*) override { if (sink_ != nullptr) { sink_->Release(); sink_ = nullptr; } return S_OK; }
    STDMETHODIMP RequestLock(DWORD flags, HRESULT* session) override {
        if (session == nullptr) return E_INVALIDARG;
        if (sink_ == nullptr) return E_UNEXPECTED;
        if (lock_ != 0) {
            if (flags & TS_LF_SYNC) { *session = TS_E_SYNCHRONOUS; return S_OK; }
            queued_ |= flags & TS_LF_READWRITE; // granted when the current lock ends
            *session = TS_S_ASYNC;
            return S_OK;
        }
        lock_ = flags & TS_LF_READWRITE;
        *session = sink_->OnLockGranted(lock_);
        lock_ = 0;
        while (queued_ != 0 && sink_ != nullptr) {
            const DWORD next = queued_; queued_ = 0;
            lock_ = next; (void)sink_->OnLockGranted(next); lock_ = 0;
        }
        if (edited_) { edited_ = false; if (changed_ != nullptr) changed_(); }
        return S_OK;
    }
    STDMETHODIMP GetStatus(TS_STATUS* status) override {
        if (status == nullptr) return E_INVALIDARG;
        status->dwDynamicFlags = 0;
        status->dwStaticFlags = TS_SS_NOHIDDENTEXT | TS_SS_TRANSITORY;
        return S_OK;
    }
    STDMETHODIMP QueryInsert(LONG start, LONG end, ULONG, LONG* resultStart, LONG* resultEnd) override {
        if (resultStart == nullptr || resultEnd == nullptr) return E_INVALIDARG;
        if (start < 0 || start > end || end > Length()) return E_INVALIDARG;
        *resultStart = start; *resultEnd = end;
        return S_OK;
    }
    STDMETHODIMP GetSelection(ULONG index, ULONG count, TS_SELECTION_ACP* selection, ULONG* fetched) override {
        if (selection == nullptr || fetched == nullptr) return E_INVALIDARG;
        *fetched = 0;
        if (lock_ == 0) return TS_E_NOLOCK;
        if (count == 0) return S_OK;
        if (index != TS_DEFAULT_SELECTION && index != 0) return TS_E_NOSELECTION;
        selection[0].acpStart = selStart_; selection[0].acpEnd = selEnd_;
        selection[0].style.ase = TS_AE_END; selection[0].style.fInterimChar = FALSE;
        *fetched = 1;
        return S_OK;
    }
    STDMETHODIMP SetSelection(ULONG count, const TS_SELECTION_ACP* selection) override {
        if (selection == nullptr) return E_INVALIDARG;
        if ((lock_ & TS_LF_READWRITE) != TS_LF_READWRITE) return TS_E_NOLOCK;
        if (count == 0) return S_OK;
        if (selection[0].acpStart < 0 || selection[0].acpStart > selection[0].acpEnd || selection[0].acpEnd > Length()) return TS_E_INVALIDPOS;
        selStart_ = selection[0].acpStart; selEnd_ = selection[0].acpEnd;
        return S_OK;
    }
    STDMETHODIMP GetText(LONG start, LONG end, WCHAR* plain, ULONG plainSize, ULONG* plainCopied, TS_RUNINFO* runs, ULONG runSize, ULONG* runsCopied, LONG* next) override {
        if (plainCopied == nullptr || runsCopied == nullptr || next == nullptr) return E_INVALIDARG;
        *plainCopied = 0; *runsCopied = 0; *next = start;
        if (lock_ == 0) return TS_E_NOLOCK;
        const LONG length = Length();
        if (end == -1) end = length;
        if (start < 0 || start > end || end > length) return TS_E_INVALIDPOS;
        const LONG copy = plain != nullptr ? std::min<LONG>(end - start, static_cast<LONG>(std::min<ULONG>(plainSize, kMaxText))) : 0;
        if (copy > 0) text_.copy(plain, static_cast<std::size_t>(copy), static_cast<std::size_t>(start));
        *plainCopied = static_cast<ULONG>(copy);
        if (runs != nullptr && runSize > 0 && copy > 0) { runs[0].uCount = static_cast<ULONG>(copy); runs[0].type = TS_RT_PLAIN; *runsCopied = 1; }
        *next = start + copy;
        return S_OK;
    }
    STDMETHODIMP SetText(DWORD, LONG start, LONG end, const WCHAR* text, ULONG count, TS_TEXTCHANGE* change) override {
        if ((lock_ & TS_LF_READWRITE) != TS_LF_READWRITE) return TS_E_NOLOCK;
        if (start < 0 || start > end || end > Length()) return TS_E_INVALIDPOS;
        if (count > 0 && text == nullptr) return E_INVALIDARG;
        if (Length() - (end - start) + static_cast<LONG>(count) > kMaxText) return E_OUTOFMEMORY;
        text_.replace(static_cast<std::size_t>(start), static_cast<std::size_t>(end - start), text != nullptr ? text : L"", count);
        if (change != nullptr) { change->acpStart = start; change->acpOldEnd = end; change->acpNewEnd = start + static_cast<LONG>(count); }
        selStart_ = selEnd_ = start + static_cast<LONG>(count);
        edited_ = true;
        return S_OK;
    }
    STDMETHODIMP GetFormattedText(LONG, LONG, IDataObject**) override { return E_NOTIMPL; }
    STDMETHODIMP GetEmbedded(LONG, REFGUID, REFIID, IUnknown**) override { return E_NOTIMPL; }
    STDMETHODIMP QueryInsertEmbedded(const GUID*, const FORMATETC*, BOOL* insertable) override {
        if (insertable == nullptr) return E_INVALIDARG;
        *insertable = FALSE;
        return S_OK;
    }
    STDMETHODIMP InsertEmbedded(DWORD, LONG, LONG, IDataObject*, TS_TEXTCHANGE*) override { return E_NOTIMPL; }
    STDMETHODIMP InsertTextAtSelection(DWORD flags, const WCHAR* text, ULONG count, LONG* outStart, LONG* outEnd, TS_TEXTCHANGE* change) override {
        if ((lock_ & TS_LF_READWRITE) != TS_LF_READWRITE) return TS_E_NOLOCK;
        const LONG start = selStart_, end = selEnd_;
        if (flags & TS_IAS_QUERYONLY) {
            if (outStart != nullptr) *outStart = start;
            if (outEnd != nullptr) *outEnd = end;
            return S_OK;
        }
        if (count > 0 && text == nullptr) return E_INVALIDARG;
        if (Length() - (end - start) + static_cast<LONG>(count) > kMaxText) return E_OUTOFMEMORY;
        text_.replace(static_cast<std::size_t>(start), static_cast<std::size_t>(end - start), text != nullptr ? text : L"", count);
        const LONG newEnd = start + static_cast<LONG>(count);
        if (outStart != nullptr) *outStart = start;
        if (outEnd != nullptr) *outEnd = newEnd;
        if (change != nullptr) { change->acpStart = start; change->acpOldEnd = end; change->acpNewEnd = newEnd; }
        selStart_ = selEnd_ = newEnd;
        edited_ = true;
        return S_OK;
    }
    STDMETHODIMP InsertEmbeddedAtSelection(DWORD, IDataObject*, LONG*, LONG*, TS_TEXTCHANGE*) override { return E_NOTIMPL; }
    STDMETHODIMP RequestSupportedAttrs(DWORD, ULONG, const TS_ATTRID*) override { return S_OK; }
    STDMETHODIMP RequestAttrsAtPosition(LONG, ULONG, const TS_ATTRID*, DWORD) override { return S_OK; }
    STDMETHODIMP RequestAttrsTransitioningAtPosition(LONG, ULONG, const TS_ATTRID*, DWORD) override { return S_OK; }
    STDMETHODIMP FindNextAttrTransition(LONG, LONG halt, ULONG, const TS_ATTRID*, DWORD, LONG* next, BOOL* found, LONG* offset) override {
        if (next == nullptr || found == nullptr || offset == nullptr) return E_INVALIDARG;
        *next = halt; *found = FALSE; *offset = 0;
        return S_OK;
    }
    STDMETHODIMP RetrieveRequestedAttrs(ULONG, TS_ATTRVAL*, ULONG* fetched) override {
        if (fetched == nullptr) return E_INVALIDARG;
        *fetched = 0;
        return S_OK;
    }
    STDMETHODIMP GetEndACP(LONG* end) override {
        if (end == nullptr) return E_INVALIDARG;
        if (lock_ == 0) return TS_E_NOLOCK;
        *end = Length();
        return S_OK;
    }
    STDMETHODIMP GetActiveView(TsViewCookie* view) override {
        if (view == nullptr) return E_INVALIDARG;
        *view = kView;
        return S_OK;
    }
    STDMETHODIMP GetACPFromPoint(TsViewCookie, const POINT*, DWORD, LONG*) override { return E_NOTIMPL; }
    STDMETHODIMP GetTextExt(TsViewCookie view, LONG, LONG, RECT* rect, BOOL* clipped) override {
        if (rect == nullptr || clipped == nullptr) return E_INVALIDARG;
        if (view != kView) return E_INVALIDARG;
        if (lock_ == 0) return TS_E_NOLOCK;
        // Every character sits at the caret: the box draws the composition there.
        *rect = caret_ != nullptr ? caret_() : RECT{};
        (void)MapWindowPoints(window_, nullptr, reinterpret_cast<POINT*>(rect), 2);
        *clipped = FALSE;
        return S_OK;
    }
    STDMETHODIMP GetScreenExt(TsViewCookie view, RECT* rect) override {
        if (rect == nullptr) return E_INVALIDARG;
        if (view != kView) return E_INVALIDARG;
        if (!GetClientRect(window_, rect)) *rect = RECT{};
        (void)MapWindowPoints(window_, nullptr, reinterpret_cast<POINT*>(rect), 2);
        return S_OK;
    }
    STDMETHODIMP GetWnd(TsViewCookie view, HWND* window) override {
        if (window == nullptr) return E_INVALIDARG;
        if (view != kView) return E_INVALIDARG;
        *window = window_;
        return S_OK;
    }

    // ---- ITfContextOwnerCompositionSink
    STDMETHODIMP OnStartComposition(ITfCompositionView* view, BOOL* ok) override {
        ew::focus_trace::timing.Begin();
        if (ok != nullptr) *ok = TRUE;
        SetView(view); Touch();
        return S_OK;
    }
    STDMETHODIMP OnUpdateComposition(ITfCompositionView* view, ITfRange*) override { SetView(view); Touch(); return S_OK; }
    STDMETHODIMP OnEndComposition(ITfCompositionView*) override {
        ew::focus_trace::timing.End();
        SetView(nullptr); Touch(); return S_OK;
    }

    void Take(std::wstring& committed, std::wstring& composition) {
        committed.clear(); composition.clear();
        if (lock_ != 0) return; // never edit under the IME's lock; the next change posts again
        const LONG length = Length();
        LONG compStart = length, compEnd = length;
        if (view_ != nullptr) {
            ITfRange* range = nullptr;
            if (SUCCEEDED(view_->GetRange(&range)) && range != nullptr) {
                ITfRangeACP* acp = nullptr;
                if (SUCCEEDED(range->QueryInterface(IID_ITfRangeACP, reinterpret_cast<void**>(&acp))) && acp != nullptr) {
                    LONG anchor = 0, count = 0;
                    if (SUCCEEDED(acp->GetExtent(&anchor, &count))) {
                        compStart = std::clamp<LONG>(anchor, 0, length);
                        compEnd = std::clamp<LONG>(anchor + count, compStart, length);
                    }
                    acp->Release();
                }
                range->Release();
            }
        }
        composition = text_.substr(static_cast<std::size_t>(compStart), static_cast<std::size_t>(compEnd - compStart));
        // While composing only the text before it goes; the rest waits for the end.
        const LONG cut = view_ != nullptr ? compStart : length;
        if (cut <= 0) return;
        committed = text_.substr(0, static_cast<std::size_t>(cut));
        text_.erase(0, static_cast<std::size_t>(cut));
        selStart_ = std::max<LONG>(selStart_ - cut, 0); selEnd_ = std::max<LONG>(selEnd_ - cut, 0);
        if (sink_ != nullptr) {
            if (mask_ & TS_AS_TEXT_CHANGE) { TS_TEXTCHANGE change{0, cut, 0}; (void)sink_->OnTextChange(0, &change); }
            if (mask_ & TS_AS_SEL_CHANGE) (void)sink_->OnSelectionChange();
        }
    }

private:
    ~Store() { Detach(); }
    LONG Length() const noexcept { return static_cast<LONG>(text_.size()); }
    void SetView(ITfCompositionView* view) noexcept {
        if (view != nullptr) view->AddRef();
        if (view_ != nullptr) view_->Release();
        view_ = view;
    }
    void Touch() noexcept { if (lock_ != 0) edited_ = true; else if (changed_ != nullptr) changed_(); }

    ULONG refs_ = 1;
    HWND window_;
    Changed changed_;
    CaretRect caret_;
    ITextStoreACPSink* sink_ = nullptr;
    DWORD mask_ = 0, lock_ = 0, queued_ = 0;
    bool edited_ = false;
    std::wstring text_;
    LONG selStart_ = 0, selEnd_ = 0;
    ITfCompositionView* view_ = nullptr;
};

struct Session {
    HWND window = nullptr;
    bool comInit = false;
    ITfThreadMgr* threads = nullptr;
    ITfKeystrokeMgr* keys = nullptr;      // only when feeding keys
    TfClientId client = TF_CLIENTID_NULL;
    ITfDocumentMgr* document = nullptr;
    ITfDocumentMgr* previousFocus = nullptr;
    ITfDocumentMgr* previousAssociated = nullptr;
    ITfContext* context = nullptr;
    Store* store = nullptr;
    ITfCompartment* openClose = nullptr;
    VARIANT openCloseBefore{};
    bool openCloseSet = false;
} g;

template<class T> void Drop(T*& object) noexcept { if (object != nullptr) object->Release(); object = nullptr; }
} // namespace

HRESULT Open(HWND window, Changed changed, CaretRect caret, bool feedKeys, const char*& stage) noexcept {
    stage = nullptr;
    if (g.threads != nullptr) return S_OK;
    g.window = window;
    const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    g.comInit = SUCCEEDED(co); // RPC_E_CHANGED_MODE: the game chose its own apartment; TSF is still tried
    HRESULT hr = CoCreateInstance(CLSID_TF_ThreadMgr, nullptr, CLSCTX_INPROC_SERVER, IID_ITfThreadMgr, reinterpret_cast<void**>(&g.threads));
    if (FAILED(hr)) { stage = "thread_mgr"; Close(); return hr; }
    if (FAILED(hr = g.threads->Activate(&g.client))) { stage = "activate"; g.client = TF_CLIENTID_NULL; Close(); return hr; }
    if (FAILED(hr = g.threads->CreateDocumentMgr(&g.document))) { stage = "document"; Close(); return hr; }
    g.store = new (std::nothrow) Store(window, changed, caret);
    if (g.store == nullptr) { stage = "store"; Close(); return E_OUTOFMEMORY; }
    TfEditCookie cookie = 0;
    if (FAILED(hr = g.document->CreateContext(g.client, 0, static_cast<ITextStoreACP*>(g.store), &g.context, &cookie))) { stage = "context"; Close(); return hr; }
    if (FAILED(hr = g.document->Push(g.context))) { stage = "push"; Close(); return hr; }
    (void)g.threads->GetFocus(&g.previousFocus);
    if (FAILED(hr = g.threads->AssociateFocus(window, g.document, &g.previousAssociated))) { stage = "associate"; Close(); return hr; }
    if (FAILED(hr = g.threads->SetFocus(g.document))) { stage = "focus"; Close(); return hr; }
    if (feedKeys && FAILED(hr = g.threads->QueryInterface(IID_ITfKeystrokeMgr, reinterpret_cast<void**>(&g.keys)))) { stage = "keystrokes"; g.keys = nullptr; Close(); return hr; }
    // Turn the IME on for the box (the game left it off); its own mode
    // (Chinese/English, Shift) stays the player's.
    ITfCompartmentMgr* compartments = nullptr;
    if (SUCCEEDED(g.threads->QueryInterface(IID_ITfCompartmentMgr, reinterpret_cast<void**>(&compartments))) && compartments != nullptr) {
        if (SUCCEEDED(compartments->GetCompartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, &g.openClose)) && g.openClose != nullptr) {
            VariantInit(&g.openCloseBefore);
            (void)g.openClose->GetValue(&g.openCloseBefore);
            VARIANT on{}; on.vt = VT_I4; on.lVal = 1;
            g.openCloseSet = SUCCEEDED(g.openClose->SetValue(g.client, &on));
        }
        compartments->Release();
    }
    return S_OK;
}

void Close() noexcept {
    if (g.openClose != nullptr) {
        if (g.openCloseSet) {
            VARIANT restore = g.openCloseBefore;
            if (restore.vt == VT_EMPTY) { restore.vt = VT_I4; restore.lVal = 0; }
            (void)g.openClose->SetValue(g.client, &restore);
        }
        (void)VariantClear(&g.openCloseBefore);
        g.openCloseSet = false;
        Drop(g.openClose);
    }
    if (g.context != nullptr) {
        // Whatever is still being composed is dropped with the document.
        ITfContextOwnerCompositionServices* services = nullptr;
        if (SUCCEEDED(g.context->QueryInterface(IID_ITfContextOwnerCompositionServices, reinterpret_cast<void**>(&services))) && services != nullptr) {
            (void)services->TerminateComposition(nullptr);
            services->Release();
        }
    }
    if (g.threads != nullptr && g.document != nullptr) {
        ITfDocumentMgr* ours = nullptr;
        if (SUCCEEDED(g.threads->AssociateFocus(g.window, g.previousAssociated, &ours))) Drop(ours);
        if (g.previousFocus != nullptr) (void)g.threads->SetFocus(g.previousFocus);
    }
    Drop(g.keys);
    Drop(g.previousAssociated); Drop(g.previousFocus);
    if (g.store != nullptr) g.store->Detach();
    if (g.document != nullptr) (void)g.document->Pop(TF_POPF_ALL);
    Drop(g.context); Drop(g.document);
    Drop(g.store);
    if (g.threads != nullptr && g.client != TF_CLIENTID_NULL) (void)g.threads->Deactivate();
    g.client = TF_CLIENTID_NULL;
    Drop(g.threads);
    if (g.comInit) CoUninitialize();
    g.comInit = false;
    g.window = nullptr;
}

bool IsOpen() noexcept { return g.threads != nullptr; }

bool Key(UINT message, WPARAM w, LPARAM l) noexcept {
    if (g.keys == nullptr) return false;
    BOOL eaten = FALSE;
    if (message == WM_KEYDOWN) {
        if (FAILED(g.keys->TestKeyDown(w, l, &eaten)) || !eaten) return false;
        if (FAILED(g.keys->KeyDown(w, l, &eaten))) return false;
    } else if (message == WM_KEYUP) {
        if (FAILED(g.keys->TestKeyUp(w, l, &eaten)) || !eaten) return false;
        if (FAILED(g.keys->KeyUp(w, l, &eaten))) return false;
    } else return false;
    return eaten != FALSE;
}

void Take(std::wstring& committed, std::wstring& composition) {
    committed.clear(); composition.clear();
    if (g.store != nullptr) g.store->Take(committed, composition);
}

namespace {
constexpr UINT kMaxCandidates = 10;   // one page; IMEs page 5-9

class UiSink final : public ITfUIElementSink {
public:
    UiSink(ITfUIElementMgr* elements, HideUi hide, PublishCandidates publish) : elements_(elements), hide_(hide), publish_(publish) {}
    STDMETHODIMP QueryInterface(REFIID riid, void** out) override {
        if (out == nullptr) return E_INVALIDARG;
        if (riid == IID_IUnknown || riid == IID_ITfUIElementSink) { *out = static_cast<ITfUIElementSink*>(this); AddRef(); return S_OK; }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++refs_; }
    STDMETHODIMP_(ULONG) Release() override { const ULONG n = --refs_; if (n == 0) delete this; return n; }

    STDMETHODIMP BeginUIElement(DWORD id, BOOL* show) override {
        if (show == nullptr) return E_INVALIDARG;
        ++stats_.begun;
        const bool hide = hide_ != nullptr && hide_();
        *show = hide ? FALSE : TRUE;
        if (!hide) return S_OK;
        ++stats_.hidden;
        if (ITfCandidateListUIElement* list = List(id)) {
            ew::focus_trace::timing.Candidates();
            ++stats_.lists; current_ = id; Read(list); list->Release();
        }
        return S_OK;
    }
    STDMETHODIMP UpdateUIElement(DWORD id) override {
        if (id != current_) return S_OK;
        ew::focus_trace::timing.Candidates();
        ++stats_.updates;
        if (ITfCandidateListUIElement* list = List(id)) { Read(list); list->Release(); }
        return S_OK;
    }
    STDMETHODIMP EndUIElement(DWORD id) override {
        if (id != current_) return S_OK;
        current_ = TF_INVALID_UIELEMENTID;
        try { publish_({}, -1); } catch (...) {}
        return S_OK;
    }
    UiStats Take() noexcept { const UiStats s = stats_; stats_ = {}; return s; }

private:
    ITfCandidateListUIElement* List(DWORD id) noexcept {
        ITfUIElement* element = nullptr;
        if (elements_ == nullptr || FAILED(elements_->GetUIElement(id, &element)) || element == nullptr) return nullptr;
        ITfCandidateListUIElement* list = nullptr;
        if (FAILED(element->QueryInterface(IID_ITfCandidateListUIElement, reinterpret_cast<void**>(&list)))) list = nullptr;
        element->Release();
        return list;
    }
    // The page the IME is on, as it would have shown it.
    void Read(ITfCandidateListUIElement* list) noexcept {
        try {
            UINT count = 0, selection = 0, page = 0, pages = 0;
            if (FAILED(list->GetCount(&count))) count = 0;
            if (FAILED(list->GetSelection(&selection))) selection = UINT(-1);
            if (FAILED(list->GetCurrentPage(&page))) page = 0;
            UINT start = 0, end = count;
            if (SUCCEEDED(list->GetPageIndex(nullptr, 0, &pages)) && pages > 0) {
                std::vector<UINT> starts(pages);
                if (SUCCEEDED(list->GetPageIndex(starts.data(), pages, &pages)) && page < pages) {
                    start = starts[page];
                    end = page + 1 < pages ? starts[page + 1] : count;
                }
            } else if (selection != UINT(-1)) start = selection / 9 * 9;
            end = std::min({end, count, start + kMaxCandidates});
            std::vector<std::wstring> items;
            for (UINT i = start; i < end; ++i) {
                BSTR text = nullptr;
                if (SUCCEEDED(list->GetString(i, &text)) && text != nullptr) { items.emplace_back(text, SysStringLen(text)); SysFreeString(text); }
                else items.emplace_back();
            }
            const int selected = selection >= start && selection < end ? static_cast<int>(selection - start) : -1;
            publish_(items, selected);
        } catch (...) {}
    }
    ULONG refs_ = 1;
    ITfUIElementMgr* elements_;
    HideUi hide_;
    PublishCandidates publish_;
    DWORD current_ = TF_INVALID_UIELEMENTID;
    UiStats stats_{};
};
UiSink* g_ui = nullptr;
} // namespace

HRESULT WatchUi(HideUi hide, PublishCandidates publish, const char*& stage) noexcept {
    stage = nullptr;
    if (g_ui != nullptr) return S_OK;
    (void)CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);   // never undone: the sink lives as long as the process
    ITfThreadMgr* threads = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_TF_ThreadMgr, nullptr, CLSCTX_INPROC_SERVER, IID_ITfThreadMgr, reinterpret_cast<void**>(&threads));
    if (FAILED(hr) || threads == nullptr) { stage = "thread_mgr"; return FAILED(hr) ? hr : E_FAIL; }
    TfClientId client = TF_CLIENTID_NULL;
    if (FAILED(hr = threads->Activate(&client))) { stage = "activate"; threads->Release(); return hr; }
    ITfUIElementMgr* elements = nullptr;
    ITfSource* source = nullptr;
    if (FAILED(hr = threads->QueryInterface(IID_ITfUIElementMgr, reinterpret_cast<void**>(&elements)))) { stage = "element_mgr"; elements = nullptr; }
    else if (FAILED(hr = threads->QueryInterface(IID_ITfSource, reinterpret_cast<void**>(&source)))) { stage = "source"; source = nullptr; }
    UiSink* sink = nullptr;
    if (stage == nullptr) {
        sink = new (std::nothrow) UiSink(elements, hide, publish);
        DWORD cookie = TF_INVALID_COOKIE;
        if (sink == nullptr) { stage = "sink"; hr = E_OUTOFMEMORY; }
        else if (FAILED(hr = source->AdviseSink(IID_ITfUIElementSink, static_cast<ITfUIElementSink*>(sink), &cookie))) { stage = "advise"; sink->Release(); sink = nullptr; }
    }
    if (source != nullptr) source->Release();
    if (sink == nullptr) {
        if (elements != nullptr) elements->Release();
        (void)threads->Deactivate();
        threads->Release();
        return hr;
    }
    g_ui = sink;   // keeps elements and the activated thread manager
    return S_OK;
}

UiStats TakeUiStats() noexcept { return g_ui != nullptr ? g_ui->Take() : UiStats{}; }
} // namespace tsf
