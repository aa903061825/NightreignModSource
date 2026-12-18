// 记录: the game's item names for the 记录 panel (abyss_record_ui.inc). They are in no font subset of ours, so
// Windows draws them (the damage meter's Noto Serif SC semibold; Microsoft YaHei UI for a name it lacks a glyph of) into
// one Alpha8 atlas: the SRV heap has 256 slots, so not a texture a name. Nothing exists until the panel first asks.
// GDI takes 1–3 ms for each character it has not drawn at that size yet (measured, YaHei alike), so the drawing
// is a worker thread's: the render thread only hands it the names the panel wants, copies what comes back into the
// atlas and sends the rows that changed up as one in-place copy (SpriteBank::UpdateAlpha8RowsAsync). A name is drawn
// once, at the pixel size it shows at; a full atlas or a new size (字号, resolution) starts over (a new generation: what
// the worker still returns for the old one is dropped) and the panel asks again for the names it shows. Shared by the
// game and the preview; Frame on the render thread only.
#pragma once
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <utility>
#include <vector>
#include "abyss_ui.h"
#include "gfx_dx12.h"
#include "party_name_raster.h"
#include "ui_text_scale.h"

namespace record_names {
constexpr int kW = 2048, kH = 1024, kPad = 2, kPx = 21;   // kPx: the row's name size (abyss_record_ui.inc)
constexpr const char* kTex = "RECORD_NAME_ATLAS";

// The worker's side. Allocated once and never freed: the thread may still be inside GDI when the process ends.
struct Shared {
    struct Job { std::string name; int em = 0; unsigned gen = 0; };
    struct Out { std::string name; int em = 0; unsigned gen = 0, w = 0, h = 0; std::vector<unsigned char> a; };
    SRWLOCK lock = SRWLOCK_INIT;
    CONDITION_VARIABLE wake = CONDITION_VARIABLE_INIT;
    std::vector<Job> in;
    std::vector<Out> out;
    std::vector<std::wstring> fonts;   // folders tried for the serif face (set before the thread starts)
    volatile LONG gen = 0;             // the render thread's generation: older jobs are skipped
    volatile LONG serif = -1;          // -1 not tried, 0 none, 1 loaded
    double ms = 0;                     // drawing time so far (under lock)
    bool working = false;              // a job is being drawn (under lock)
};

// Worker: its own DC, fonts and DIB. Coverage = the brightest channel of white text on black.
inline DWORD WINAPI Worker(void* p) {
    Shared& s = *static_cast<Shared*>(p);
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return 1;
    HFONT serif = nullptr, sys = nullptr;
    HBITMAP bmp = nullptr; void* bits = nullptr; int bw = 0, bh = 0, fontEm = 0;
    std::vector<WORD> glyphs;
    {   int loaded = 0;
        for (const auto& d : s.fonts) if (party_raster::LoadPrivate(d + L"NotoSerifSC-Semibold.ttf")) { loaded = 1; break; }
        InterlockedExchange(&s.serif, loaded);
    }
    LARGE_INTEGER f{}; QueryPerformanceFrequency(&f);
    for (;;) {
        Shared::Job job;
        AcquireSRWLockExclusive(&s.lock);
        while (s.in.empty()) SleepConditionVariableSRW(&s.wake, &s.lock, INFINITE, 0);
        job = std::move(s.in.front());
        s.in.erase(s.in.begin());
        s.working = true;
        ReleaseSRWLockExclusive(&s.lock);
        if (LONG(job.gen) != s.gen) continue;   // the atlas started over since
        LARGE_INTEGER t0{}, t1{}; QueryPerformanceCounter(&t0);
        if (job.em != fontEm) {
            SelectObject(dc, GetStockObject(SYSTEM_FONT));
            if (serif) DeleteObject(serif);
            if (sys) DeleteObject(sys);
            auto make = [&](const wchar_t* face) {
                return CreateFontW(-job.em, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                                   ANTIALIASED_QUALITY, DEFAULT_PITCH, face);
            };
            serif = s.serif > 0 ? make(L"Noto Serif SC") : nullptr;
            sys = make(L"Microsoft YaHei UI");
            fontEm = job.em;
        }
        Shared::Out o; o.name = std::move(job.name); o.em = job.em; o.gen = job.gen;
        const std::wstring text = party_raster::Wide(o.name);
        HFONT font = sys;
        if (serif && !text.empty()) {   // the serif face when it has every glyph, else the system face for the whole name
            SelectObject(dc, serif);
            glyphs.resize(text.size());
            if (GetGlyphIndicesW(dc, text.c_str(), int(text.size()), glyphs.data(), GGI_MARK_NONEXISTING_GLYPHS) != GDI_ERROR &&
                std::find(glyphs.begin(), glyphs.end(), WORD(0xFFFF)) == glyphs.end())
                font = serif;
        }
        SIZE size{}; TEXTMETRICW tm{};
        bool ok = font && !text.empty() && SelectObject(dc, font) &&
                  GetTextExtentPoint32W(dc, text.c_str(), int(text.size()), &size) && GetTextMetricsW(dc, &tm);
        const int w = std::clamp(int(size.cx) + 2 * kPad, 1, kW), h = std::clamp(int(tm.tmHeight), 1, 256);
        if (ok && (w > bw || h > bh)) {   // the DIB grows to the largest name so far
            const int nw = std::max({w, bw, 512}), nh = std::max({h, bh, 64});
            BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), nw, -nh, 1, 32, BI_RGB};
            void* nb = nullptr;
            HBITMAP nbmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &nb, nullptr, 0);
            if (nbmp && nb) {
                SelectObject(dc, nbmp);
                if (bmp) DeleteObject(bmp);
                bmp = nbmp; bits = nb; bw = nw; bh = nh;
                SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(255, 255, 255));
            } else { if (nbmp) DeleteObject(nbmp); ok = false; }
        }
        if (ok) {
            GdiFlush();
            for (int y = 0; y < h; ++y) memset(static_cast<unsigned char*>(bits) + size_t(y) * bw * 4, 0, size_t(w) * 4);
            TextOutW(dc, kPad, 0, text.c_str(), int(text.size()));
            GdiFlush();
            o.w = unsigned(w); o.h = unsigned(h); o.a.resize(size_t(w) * h);
            for (int y = 0; y < h; ++y) {
                const unsigned char* src = static_cast<const unsigned char*>(bits) + size_t(y) * bw * 4;
                unsigned char* d = o.a.data() + size_t(y) * w;
                for (int x = 0; x < w; ++x, src += 4) d[x] = std::max({src[0], src[1], src[2]});
            }
        }   // else w = 0: nothing to draw, the row keeps its room blank
        QueryPerformanceCounter(&t1);
        AcquireSRWLockExclusive(&s.lock);
        s.ms += double(t1.QuadPart - t0.QuadPart) * 1000.0 / double(f.QuadPart);
        s.out.push_back(std::move(o));
        s.working = false;
        ReleaseSRWLockExclusive(&s.lock);
    }
}

class Atlas {
public:
    // Once a frame before the UI builds. `fonts`: folders that may hold NotoSerifSC-Semibold.ttf, tried in order.
    // `log` gets a line when something worth a log happened (a start-over, a failure), else stays empty.
    void Frame(AbyssUI& ui, SpriteBank& bank, ID3D12Device* dev, ID3D12CommandQueue* queue, SrvHeap& heap, ImVec2 screen,
               const std::vector<std::wstring>& fonts, std::string& log) {
        log.clear();
        if (failed_) { ui.TakeRecordNameWants(); return; }
        const float sc = std::min(screen.x / 1920.f, screen.y / 1080.f);
        const int em = std::clamp(int(std::lround(kPx * sc * uitext::scale * 1000.0 / 1437.0)), 10, 96);
        if (made_ && bank.Get(kTex).tex != tex_) { Restart(ui); made_ = false; tex_ = {}; log = "bank_reset"; }   // the device went
        if (em != em_) { if (em_) { Restart(ui); log = "size"; } em_ = em; }
        std::vector<std::string> wants = ui.TakeRecordNameWants();
        if (!wants.empty()) {
            if (!s_) {   // first ask: the worker
                s_ = new Shared;
                s_->fonts = fonts;
                if (HANDLE t = CreateThread(nullptr, 0, Worker, s_, 0, nullptr)) {
                    SetThreadPriority(t, THREAD_PRIORITY_BELOW_NORMAL);
                    CloseHandle(t);
                } else { failed_ = true; log = "thread_failed"; return; }
            }
            AcquireSRWLockExclusive(&s_->lock);
            for (auto& n : wants) s_->in.push_back({std::move(n), em_, gen_});
            ReleaseSRWLockExclusive(&s_->lock);
            WakeConditionVariable(&s_->wake);
        }
        bool idle = true;
        if (s_) {
            AcquireSRWLockExclusive(&s_->lock);
            if (!s_->out.empty()) done_.swap(s_->out);
            ms_ = s_->ms;
            idle = s_->in.empty() && !s_->working;
            ReleaseSRWLockExclusive(&s_->lock);
            if (!done_.empty() && !Place(ui)) { log = "full"; return; }
        }
        // one copy for a batch: when the worker has drawn all it was asked, or 120 ms after the first name waiting
        if (dirty1_ > dirty0_) {
            const ULONGLONG now = GetTickCount64();
            if (!waitSince_) waitSince_ = now;
            if (idle || now - waitSince_ >= 120) Upload(ui, bank, dev, queue, heap, log);
        }
    }
    int Em() const { return em_; }
    int Serif() const { return s_ ? int(s_->serif) : -1; }
    size_t Drawn() const { return drawn_; }
    double MsPerName() const { return drawn_ ? ms_ / double(drawn_) : 0; }   // the worker's drawing time (the log's)

private:
    // the atlas starts over: the UI forgets every strip (it asks again for the names it shows)
    void Restart(AbyssUI& ui) {
        ui.ClearRecordNames();
        ready_.clear(); done_.clear();
        if (s_) { AcquireSRWLockExclusive(&s_->lock); s_->in.clear(); ReleaseSRWLockExclusive(&s_->lock); }
        ++gen_;
        if (s_) InterlockedExchange(&s_->gen, LONG(gen_));
        x_ = y_ = shelf_ = 0;
        if (!px_.empty()) std::fill(px_.begin(), px_.end(), static_cast<unsigned char>(0));
        dirty0_ = kH; dirty1_ = 0; waitSince_ = 0;
    }
    // what the worker drew, copied into px_; false = the atlas was full and started over
    bool Place(AbyssUI& ui) {
        if (px_.empty()) px_.assign(size_t(kW) * kH, 0);
        bool full = false;
        for (auto& o : done_) {
            if (o.gen != gen_ || o.em != em_ || !o.w) continue;
            const int w = int(o.w), h = int(o.h);
            if (x_ + w > kW) { y_ += shelf_ + 1; x_ = 0; shelf_ = 0; }
            if (y_ + h > kH) { full = true; break; }
            for (int y = 0; y < h; ++y) memcpy(px_.data() + size_t(y_ + y) * kW + x_, o.a.data() + size_t(y) * w, size_t(w));
            AbyssUI::NameStrip st;
            st.u0 = float(x_) / kW; st.v0 = float(y_) / kH; st.u1 = float(x_ + w) / kW; st.v1 = float(y_ + h) / kH;
            st.w = float(w); st.h = float(h); st.em = float(em_);
            ready_.emplace_back(std::move(o.name), st);
            dirty0_ = std::min(dirty0_, y_); dirty1_ = std::max(dirty1_, y_ + h);
            x_ += w + 1; shelf_ = std::max(shelf_, h);
            ++drawn_;
        }
        done_.clear();
        if (full) Restart(ui);
        return !full;
    }
    void Upload(AbyssUI& ui, SpriteBank& bank, ID3D12Device* dev, ID3D12CommandQueue* queue, SrvHeap& heap, std::string& log) {
        if (!made_) {   // the first names: the texture, empty (zeroed), then their rows like any others
            if (!bank.AddAlpha8Empty(kTex, UINT(kW), UINT(kH), dev, heap) || !(tex_ = bank.Get(kTex).tex)) {
                failed_ = true; log = "create_failed|" + bank.error; return;
            }
            made_ = true;
        }
        if (!bank.UpdateAlpha8RowsAsync(kTex, UINT(dirty0_), UINT(dirty1_ - dirty0_), px_.data() + size_t(dirty0_) * kW, dev, queue)) {
            if (bank.error.empty()) return;
            failed_ = true; log = "update_failed|" + bank.error; return;
        }
        for (auto& [n, st] : ready_) { st.tex = tex_; ui.SetRecordNameStrip(n, st); }   // drawn after the copy: same queue
        ready_.clear();
        dirty0_ = kH; dirty1_ = 0; waitSince_ = 0;
    }

    Shared* s_ = nullptr;
    std::vector<unsigned char> px_;   // the atlas as the CPU has it
    std::vector<Shared::Out> done_;   // back from the worker, not placed yet
    std::vector<std::pair<std::string, AbyssUI::NameStrip>> ready_;   // placed, their rows not up yet
    int em_ = 0, x_ = 0, y_ = 0, shelf_ = 0, dirty0_ = kH, dirty1_ = 0;
    unsigned gen_ = 0;
    bool made_ = false, failed_ = false;
    ImTextureID tex_{};
    size_t drawn_ = 0;
    double ms_ = 0;
    ULONGLONG waitSince_ = 0;
};
}  // namespace record_names
