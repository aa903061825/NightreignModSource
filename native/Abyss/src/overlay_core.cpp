#include "overlay_core.h"
#include "imgui.h"
#include "pack_fonts.h"
#include "imgui_impl_dx12.h"
#include "imgui_impl_win32.h"
#include "ui_text_scale.h"
#include "text_size_corner.h"
#include "NativeI18n.h"
#include "abyss_i18n.generated.h"
#include "abyss_i18n.h"
#include "imgui_internal.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

static double Since(LARGE_INTEGER start) {
    LARGE_INTEGER end{}, freq{}; QueryPerformanceCounter(&end); QueryPerformanceFrequency(&freq);
    return double(end.QuadPart - start.QuadPart) * 1000.0 / double(freq.QuadPart);
}

static std::string Narrow(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n - 1 : 0, '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, s.data(), n, nullptr, nullptr);
    return s;
}

bool OverlayCore::Init(HWND hwnd, ID3D12Device* dev, ID3D12CommandQueue* queue, int framesInFlight, DXGI_FORMAT rtvFormat,
                       const std::wstring& dataDir, const std::wstring& iniPath) {
    if (!heap.Create(dev, 256)) { error = "srv heap"; return false; }
    if (!sprites.Load(dataDir + L"\\abyss_ui.pak", dev, queue, heap)) { error = sprites.error; return false; }
    initialUploadMs = sprites.uploadMs; initialFenceWaitMs = sprites.fenceWaitMs;
    {   //  结算's own art (relic_settle.inc draws its old shapes without it)
        const std::wstring settle = dataDir + L"\\abyss_settle.pak";
        if (GetFileAttributesW(settle.c_str()) != INVALID_FILE_ATTRIBUTES) {
            if (sprites.Load(settle, dev, queue, heap)) { initialUploadMs += sprites.uploadMs; initialFenceWaitMs += sprites.fenceWaitMs; }
            else sprites.error.clear();
        }
        const std::wstring forgeArt = dataDir + L"\\abyss_forge.pak";   // forge_ui.h's (its panel and switch still work without it)
        if (GetFileAttributesW(forgeArt.c_str()) != INVALID_FILE_ATTRIBUTES) {
            if (sprites.Load(forgeArt, dev, queue, heap)) { initialUploadMs += sprites.uploadMs; initialFenceWaitMs += sprites.fenceWaitMs; }
            else sprites.error.clear();
        }
        weaponArt.Open(dataDir + L"\\abyss_weapons.pak");   // one picture is read when its panel opens (dll_main.cpp ForgeArt)
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange | ImGuiConfigFlags_NoKeyboard;

    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX12_InitInfo ii;
    ii.Device = dev;
    ii.CommandQueue = queue;
    ii.NumFramesInFlight = framesInFlight;
    ii.RTVFormat = rtvFormat;
    ii.DSVFormat = DXGI_FORMAT_UNKNOWN;
    ii.UserData = &heap;
    ii.SrvDescriptorHeap = heap.heap;
    ii.SrvDescriptorAllocFn = &SrvHeap::ImGuiAlloc;
    ii.SrvDescriptorFreeFn = &SrvHeap::ImGuiFree;
    if (!ImGui_ImplDX12_Init(&ii)) { error = "imgui dx12 init"; return false; }

    // 1.92 otherwise bakes every requested Text() size on demand and synchronously
    // uploads it on the game's queue from RenderDrawData. A complete fixed atlas
    // is built/uploaded while the renderer initializes, before the menu opens.
    // 48 px preserves large-label detail; the production UI keeps its exact sizes.
    io.BackendFlags &= ~ImGuiBackendFlags_RendererHasTextures;

    std::string fdir = Narrow(dataDir) + "\\fonts\\";
    //every size used to be drawn from the one 48 px bake, so 1080p body text
    // (20 px) was that bake shrunk 2.4x - thin strokes dropped out, the text looked grey and soft. The atlas now also holds
    // the sizes the UI asks for most, at this window's scale (ui_draw.h g.s = min(w / 1920, h / 1080)), each rasterised at
    // its own pixel size. ImGui rounds a size to whole pixels and, sizes locked, takes that bake or the closest smaller one.
    // Still one atlas built and uploaded here (no uploads while frames run); one byte per pixel keeps it near the old size.
    float s = 1;
    {   RECT rc{};
        if (GetClientRect(hwnd, &rc) && rc.right > 0 && rc.bottom > 0) s = std::min(float(rc.right) / 1920.f, float(rc.bottom) / 1080.f);
        if (fontScaleOverride > 0) s = fontScaleOverride;
        if (s < .5f) s = .5f; }
    fontScale = s;
    io.Fonts->TexDesiredFormat = ImTextureFormat_Alpha8;   // before any glyph is packed: Build() clears an atlas of another format
    io.Fonts->TexMaxWidth = io.Fonts->TexMaxHeight = 16384;
    io.Fonts->TexMinWidth = 4096; io.Fonts->TexMinHeight = 8192;   // what it grows to on every machine seen; the steps there cost 30 MB and 10 % of the build
    const float top = std::round(std::min(48.f * s * uitext::scale, 60.f)); // the largest size most pages use (capped: a 4K 96 px bake would
                                                            // take a third of the atlas for a few titles); the fonts' own size
    ImFontConfig fc;
    fc.OversampleH = 0;   // ImGui's choice: 2 up to 36 px, 1 above
    // Pack every glyph present in the shipped subset, including debug text and
    // later source literals. Missing BMP entries only use the existing fallback.
    static const ImWchar ranges[] = {0x20, 0xFFFD, 0};
    // 遗物 (遗物大改): the characters the shipped subset lacks come from a small *-relic.ttf merged into the same font
    ImFontConfig extra = fc;
    extra.MergeMode = true;
    //  i18n: 繁中／日文再合并 *-i18n.ttf（译表用到、上面两份都没有的字）；简中不加载，图集和以前一样
    const bool i18nFonts = nri::Language() == nri::Lang::ZhTw || nri::Language() == nri::Lang::Ja;
    int i18nSource = -1;   // its index in body->Sources (ImFontGlyph::SourceIdx)
    const pack_bridge::Fonts packFonts;
    auto add = [&](const char* name, const char* more, const char* i18n, bool semiBold) {
        ImFont* f = io.Fonts->AddFontFromFileTTF((fdir + name).c_str(), top, &fc, ranges);
        // fdir is UTF-8 for ImGui; an ANSI check fails on any non-ASCII install path (黑夜君临...) and the
        // missing glyphs then draw as '?' (player), so the check goes through the wide path.
        const std::wstring wmore(more, more + strlen(more));
        if (f && GetFileAttributesW((dataDir + L"\\fonts\\" + wmore).c_str()) != INVALID_FILE_ATTRIBUTES)
            io.Fonts->AddFontFromFileTTF((fdir + more).c_str(), top, &extra, ranges);
        const std::wstring wi(i18n, i18n + strlen(i18n));
        if (f && i18nFonts && GetFileAttributesW((dataDir + L"\\fonts\\" + wi).c_str()) != INVALID_FILE_ATTRIBUTES &&
            io.Fonts->AddFontFromFileTTF((fdir + i18n).c_str(), top, &extra, ranges) && i18nSource < 0)
            i18nSource = f->Sources.Size - 1;
        if(f&&packFonts.n)packFonts.Merge(io.Fonts,top,extra,ranges,semiBold,i18nFonts);
        return f;
    };
    ImFont* body = add("NotoSerifSC-Regular.ttf", "NotoSerifSC-Regular-relic.ttf", "NotoSerifSC-Regular-i18n.ttf",false);
    ImFont* bold = add("NotoSerifSC-SemiBold.ttf", "NotoSerifSC-SemiBold-relic.ttf", "NotoSerifSC-SemiBold-i18n.ttf",true);
    if (!body || !bold) { error = "fonts missing in " + fdir; return false; }
    body_ = body; bold_ = bold;

    LARGE_INTEGER begin{}; QueryPerformanceCounter(&begin);
    {   // the fonts' own size first (every glyph of the subset), then the asked-for sizes with the same glyphs
        ImFont* both[2] = {body, bold};
        ImVector<ImWchar> glyphs;
        int i18nGlyphs = 0;
        //  i18n: the supplement serves 繁中 and 日文 alike (1,118 glyphs once the catalogs were translated, ~700 per language);
        // baking all of it doubled the atlas to 8192 x 8192. Take from it only the glyphs this language's rows draw.
        std::vector<bool> langUses;
        if (i18nSource >= 0) {
            langUses.assign(0x10000, false);
            for (const nri::Entry& e : kAbyssI18n)
                for (const char* p = nri::Pick(e); p != nullptr && *p;) {
                    unsigned c = 0; const int n = ImTextCharFromUtf8(&c, p, nullptr);
                    if (n <= 0) break;
                    p += n; if (c < 0x10000) langUses[c] = true;
                }
        }
        auto wanted = [&](unsigned c) {
            if (i18nSource < 0 || c < 0x80 || langUses[c]) return true;
            for (int i = 0; i < body->Sources.Size; ++i) {
                ImFontConfig* src = body->Sources[i];
                const ImFontLoader* loader = src->FontLoader ? src->FontLoader : io.Fonts->FontLoader;
                if (i != i18nSource && loader->FontSrcContainsGlyph(io.Fonts, src, ImWchar(c))) return true;
            }
            return false;   // only the supplement has it, and this language never draws it
        };
        {   ImFontBaked* b = body->GetFontBaked(top);
            for (unsigned c = ranges[0]; c <= ranges[1]; ++c) if (wanted(c)) b->FindGlyph(ImWchar(c));
            for (const ImFontGlyph& g : b->Glyphs) { glyphs.push_back(ImWchar(g.Codepoint)); i18nGlyphs += int(g.SourceIdx) == i18nSource; } }
        {   ImFontBaked* b = bold->GetFontBaked(top); for (ImWchar c : glyphs) b->FindGlyph(c); }
        // virtual px, the most asked-for first (Text calls in the UI code, 32 covers 30-34); below 20 draws at 20
        // (kMinReadablePx). A size not baked takes a bake up to 12 % smaller, else one up to 1.6x larger (imgui_draw.cpp).
        static const int kAsked[] = {20, 21, 22, 24, 26, 28, 32, 36, 23, 40, 30, 25, 27, 34, 44, 38, 42};
        auto area = [&](float px) {   // packed px of one size, both fonts (CJK box ~ px / 1.437, 2x wide up to 36 px)
            const float em = px / 1.437f + 2.f; return double(glyphs.Size) * 2.0 * em * (em * (px <= 36.f ? 2.f : 1.f));
        };
        double used = area(top);
        double budget = 26e6;   // estimated px, one byte each: about one 4096 x 8192 atlas; past it the closest bake is used
        //  i18n: the supplement glyphs raise it in proportion (at most 1.6x), so 繁中／日文 keep the same sizes baked
        if (i18nGlyphs > 0 && i18nGlyphs < glyphs.Size) budget *= std::min(1.6, double(glyphs.Size) / double(glyphs.Size - i18nGlyphs));
        int n = std::snprintf(fontSizes, sizeof fontSizes, "%g", top);
        float done[24] = {top}; int doneN = 1;
        for (int v : kAsked) {
            const float px = std::round(float(v) * s * uitext::scale);   // 字号 (ui_text_scale.h)
            bool have = false; for (int i = 0; i < doneN; ++i) have |= done[i] == px;
            if (have || doneN >= 24 || used + area(px) > budget) continue;
            used += area(px); done[doneN++] = px;
            for (ImFont* f : both) { ImFontBaked* b = f->GetFontBaked(px); for (ImWchar c : glyphs) b->FindGlyph(c); }
            if (n > 0 && n < int(sizeof fontSizes)) n += std::snprintf(fontSizes + n, sizeof fontSizes - n, ",%g", px);
        }
        for (ImFont* f : both) f->Flags |= ImFontFlags_LockBakedSizes;
        // the skipped glyphs must stay out: Build's legacy preload (GetTexDataAsAlpha8 below) walks every range again,
        // and a load later would write into an atlas already uploaded. Unbaked characters draw the fallback.
        if (i18nSource >= 0) for (ImFont* f : both) f->Flags |= ImFontFlags_NoLoadGlyphs;
    }
    {   //  display sizes (uitext::Display): the 深渊 seal's level 60-72 px, 踏入深渊 88 px (glyph by glyph, translated
        // per glyph), the 结算 grade letters 96 px and MVP 150 px. Only these glyphs, baked at these sizes, in a font of its own.
        static std::vector<ImWchar> ranges;   // ImGui keeps the pointer
        std::vector<ImWchar> cs;
        auto take = [&](const std::string& t) {
            for (const char* p = t.c_str(); *p;) {
                unsigned c = 0; const int n = ImTextCharFromUtf8(&c, p, nullptr);
                if (n <= 0) break;
                p += n; if (c > 0x20 && c < 0x10000) cs.push_back(ImWchar(c));
            }
        };
        take("0123456789SABCDMVP\xE2\x80\x94");   // digits, the grade letters and MVP, the 结算 dash
        for (const char* t : {"踏入深渊", "踏", "入", "深", "渊"}) { take(t); take(abyss_i18n::Tr(t)); }
        std::sort(cs.begin(), cs.end()); cs.erase(std::unique(cs.begin(), cs.end()), cs.end());
        ranges.clear();
        for (ImWchar c : cs) { ranges.push_back(c); ranges.push_back(c); }
        ranges.push_back(0);
        static const float kDisplayPx[] = {60, 72, 88, 96, 150};
        const float legacy = std::round(kDisplayPx[0] * s * uitext::scale);
        ImFontConfig dc = fc, dm = extra;
        ImFont* d = io.Fonts->AddFontFromFileTTF((fdir + "NotoSerifSC-SemiBold.ttf").c_str(), legacy, &dc, ranges.data());
        if (d) {
            for (const char* more : {"NotoSerifSC-SemiBold-relic.ttf", i18nFonts ? "NotoSerifSC-SemiBold-i18n.ttf" : nullptr}) {
                if (!more) continue;
                const std::wstring w(more, more + strlen(more));
                if (GetFileAttributesW((dataDir + L"\\fonts\\" + w).c_str()) != INVALID_FILE_ATTRIBUTES)
                    io.Fonts->AddFontFromFileTTF((fdir + more).c_str(), legacy, &dm, ranges.data());
            }
            for (float px : kDisplayPx) {
                ImFontBaked* b = d->GetFontBaked(std::round(px * s * uitext::scale));
                for (ImWchar c : cs) b->FindGlyph(c);
            }
            d->Flags |= ImFontFlags_LockBakedSizes | ImFontFlags_NoLoadGlyphs;
        }
        uitext::display = d;
    }
    unsigned char* pixels = nullptr; int width = 0, height = 0;
    io.Fonts->GetTexDataAsAlpha8(&pixels, &width, &height);
    fontBuildMs = Since(begin);
    if (!pixels || width <= 0 || height <= 0 ||
        !sprites.AddAlpha8("__abyss_fixed_font_atlas", UINT(width), UINT(height), pixels, dev, queue, heap)) {
        error = "fixed font atlas: " + sprites.error; return false;
    }
    io.Fonts->SetTexID(sprites.Get("__abyss_fixed_font_atlas").tex);
    io.Fonts->TexData->SetStatus(ImTextureStatus_OK);
    fontAtlasWidth = UINT(width); fontAtlasHeight = UINT(height);
    initialUploadMs += sprites.uploadMs; initialFenceWaitMs += sprites.fenceWaitMs;
    // Compile shaders/create PSOs before the first visible UI frame too.
    if (!ImGui_ImplDX12_CreateDeviceObjects()) { error = "imgui device objects"; return false; }

    ui.Init(&sprites, body, bold, iniPath);
    {   //  test build: the 夜咒 tree keeps its own ini beside EldenNR-Abyss.ini (test points live there, not in the settings)
        // beside the DLL (dataDir), the same file dll_main.cpp nc_tree::TestIniwrites the test points into
        yy.Init(&sprites, body, bold, dataDir + L"\\EldenNR-NightCurse-Test.ini");
    }
    credits.Configure(dev, queue, framesInFlight, rtvFormat, &heap, dataDir, &sprites);
    sy.Init(&sprites, body, bold, iniPath);
    rl.Init(&sprites, body, bold);
    od.Init(&sprites, body, bold);
    tr.Init(&sprites, body, bold);
    rl.SetGuideIni(iniPath); yy.guideIni = iniPath;   //  新手引导: [Guide] relic / tree beside the settings
    rl.LinkTree(&yy);   //  查看's 天赋 page and 选角's 天赋预设
    // 记录: 查看's 记录 page — yours from the HUD, a teammate's from the host; the names through the 记录 atlas
    rl.recordOf = [this](uint64_t s) -> const RecordBoard* { return s == 0 ? localRecord_ : recordPeer ? recordPeer(s) : nullptr; };
    rl.recordName = [this](ImDrawList* d, ImVec2 o, float s, const char* n, float x, float cy, float px, ImU32 c, float w) {
        return ui.RecordNameOn(d, o, s, n, x, cy, px, c, w); };
    yy.drawName = [this](const std::string& n, float x, float cy, float px, ImU32 c, float w) { return rl.PlayerName(n, x, cy, px, c, w); };   //  导入
    yy.onPlanList = [this](int h) { return rl.TreePlans(h); };      //  导入: the 方案 library's plans with a 天赋
    yy.onSavePlan = [this](int h) { return rl.OpenSaveOver(h); };   //  保存为方案: relic_ui's dialog over the page
    ready = true;
    return true;
}

void OverlayCore::Shutdown() {
    if (!ready) return;
    credits.Shutdown();
    ImGui_ImplDX12_Shutdown();
    ImGui_ImplWin32_Shutdown();
    uitext::display = nullptr;   // the font dies with the context
    ImGui::DestroyContext();
    sprites.Release();
    heap.Destroy();
    ready = false;
}

bool OverlayCore::BuildFrame(const UiInput& inRaw, bool drawMouseCursor, ImVec2 displaySize, const SortieState* sortie,
                             const HudState* hud) {
    timing = {};
    LARGE_INTEGER begin{}; QueryPerformanceCounter(&begin);
    if (!ready) return false;
    creditsFrame_ = false;
    // 字号 slider corner (text_size_corner.h) over our full screens: a press, a drag or the wheel on it is its own, the
    // screens below never see them
    const bool cornerOn = !credits.Active() && (od.Visible() || tr.Visible() || yy.Visible() || ui.Visible() || sy.Visible() || rl.Visible());
    const ImVec2 cornerScreen = displaySize.x > 0 && displaySize.y > 0 ? displaySize : ImGui::GetIO().DisplaySize;
    const bool cornerOver = cornerOn && textcorner::Hit(cornerScreen, inRaw.mouse);
    if (!cornerOn || !inRaw.mouseHeld) cornerPress_ = cornerDrag_ = false;
    UiInput in = inRaw;
    const int pct0 = uitext::pct;
    if (cornerOver && in.click) {
        in.click = false;
        cornerPress_ = true;
        cornerDrag_ = textcorner::HitTrack(cornerScreen, inRaw.mouse);
    }
    if (cornerDrag_) uitext::Set(textcorner::PctAt(textcorner::Virt(cornerScreen, inRaw.mouse).x, textcorner::kTx0, textcorner::kTx1));
    else if (cornerOver && in.wheel) uitext::Step(in.wheel);
    if (cornerOver) in.wheel = 0;
    if (cornerPress_) in.mouseHeld = false;
    uitext::held = cornerDrag_;   // 遗物 设置's row adds its own drag
    if (uitext::pct != pct0 && (!cornerDrag_ || uitext::pct / uitext::kStep != pct0 / uitext::kStep) && rl.onCue)
        rl.onCue(AbyssUiCue::Navigate);
    const bool cornerHover = cornerOver || cornerDrag_;
    if (!cornerOn) cornerA_ = 0;
    // 命运武器's pick panel: while it is up nothing below sees the input; a screen of ours that is open first keeps it away
    const ImVec2 mouse = in.mouse;
    const bool pickOn = pick.Update(pickView, pickFresh, cornerOn || credits.Active() || ui.LotteryOwnsInput() || ui.LanPanelOpen() || sy.RunViewOwnsInput() ||
                                    ui.DepartActive() || ui.ResultActive() || rl.IntroOn(), in, cornerScreen);
    if (bool cued = false; true) { const AbyssUiCue c = pick.TakeCue(cued); if (cued && ui.onCue) ui.onCue(c); }
    if (pick.Owns()) in = UiInput{};
    if (credits.Active()) {
        if (displaySize.x <= 0 || displaySize.y <= 0) {
            ImGui_ImplWin32_NewFrame();
            displaySize = ImGui::GetIO().DisplaySize;
        }
        creditsFrame_ = credits.Build(in, displaySize);
        idle_ = true;   // credits keep their own clock
        timing.uiBuildMs = Since(begin);
        if (!creditsFrame_) error = credits.error;
        return creditsFrame_;
    }
    if (od.Visible() || tr.Visible()) {   // 出征设置 (特异地形 / 夜王), 训练场: full screen, takes every key
        ImGui_ImplDX12_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGuiIO& io = ImGui::GetIO();
        if (idle_) io.DeltaTime = 1.f / 60;
        idle_ = false;
        if (displaySize.x > 0) io.DisplaySize = displaySize;
        io.MouseDrawCursor = drawMouseCursor;
        if (in.mouse.x >= 0) io.AddMousePosEvent(in.mouse.x, in.mouse.y);
        ImGui::NewFrame();
        if (od.Visible()) od.Frame(in, io.DeltaTime, ImGui::GetBackgroundDrawList(), io.DisplaySize);
        else {
            if (backdrop) {   // preview: the scene under the 训练场 window
                const Sprite& bg = sprites.Get(backdrop);
                if (bg) ImGui::GetBackgroundDrawList()->AddImage(bg.tex, {0, 0}, io.DisplaySize);
            }
            tr.Frame(in, io.DeltaTime, ImGui::GetBackgroundDrawList(), io.DisplaySize);
        }
        if (od.Visible() || tr.Visible()) {
            cornerA_ = std::min(1.f, cornerA_ + io.DeltaTime * 5);
            textcorner::Draw(ImGui::GetBackgroundDrawList(), &sprites, io.DisplaySize, body_, bold_, cornerHover, cornerA_);
        }
        ImGui::Render();
        timing.uiBuildMs = Since(begin);
        return true;
    }
    if (yy.Visible()) {   // 夜咒 talent tree: full screen, takes every key (as in the preview)
        ImGui_ImplDX12_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGuiIO& io = ImGui::GetIO();
        if (idle_) io.DeltaTime = 1.f / 60;   //  the first frame after none: not the idle time (it skipped the open's fade)
        idle_ = false;
        if (displaySize.x > 0) io.DisplaySize = displaySize;
        io.MouseDrawCursor = drawMouseCursor;
        if (in.mouse.x >= 0) io.AddMousePosEvent(in.mouse.x, in.mouse.y);
        ImGui::NewFrame();
        //  保存为方案 (relic_ui's dialog) over the page: it takes the input; the page under it gets none, its foot says the dialog's keys
        const bool over = rl.SaveOver();
        UiInput yin = in;
        if (over) yin = UiInput{};
        yy.footOver = over ? rl.SaveOverKeys() : nullptr; yy.footOverPad = rl.OverPad();
        yy.Frame(yin, io.DeltaTime, ImGui::GetBackgroundDrawList(), io.DisplaySize);
        if (over) rl.FrameOver(in, io.DeltaTime, ImGui::GetBackgroundDrawList(), io.DisplaySize);
        { std::string note; bool warn = false; if (rl.TakeOverNote(note, warn)) yy.Note(note, warn); }
        if (!yy.Visible()) rl.CancelOver();
        if (yy.Visible()) {
            cornerA_ = std::min(1.f, cornerA_ + io.DeltaTime * 5);
            textcorner::Draw(ImGui::GetBackgroundDrawList(), &sprites, io.DisplaySize, body_, bold_, cornerHover, cornerA_);
        }
        ImGui::Render();
        timing.uiBuildMs = Since(begin);
        return true;
    }
    bool sortieOn = sortie && (sortie->visible || ui.HandoffActive() || ui.LeaveActive() || ui.SortieHintActive());
    bool hudOn = hud && (hud->show || hud->rankPage || ui.HudActive() || ui.RankPageActive());
    const bool inviteOn = hud && ((hud->invite.hostOpen && hud->invite.allowed) || ui.InviteActive() || hud->vote.stage || ui.VoteActive());
    const bool lanOn = hud && hud->lan && (ui.LanActive() || ui.LanPanelOpen() || hud->lan->card.stage != abyss_lan::CardStage::None);
    // 任务: follow the board every frame (a few compares, no drawing); build an overlay frame only while a
    // quest line or the list is on screen or about to be. The list key is taken here, once.
    bool questOn = false;
    // 深渊's 本局诅咒: its own key; while it (or its question) is up it takes every key, J included. A paused team
    // keeps a frame for the line under the pause banner.
    static const RunCurseView kNoRun{};
    const RunCurseView& run = hud ? hud->run : kNoRun;
    // 遗物: its key opens / closes it when no other screen of ours holds the keys; open, it takes every key
    // 记录: its key opens 遗物 查看 on the 记录 page (RelicKey / RecordKey switch between the two)
    localRecord_ = hud ? hud->record : nullptr;
    const bool otherOwns = ui.LotteryOwnsInput() || ui.Visible() || sy.Visible() || ui.DepartActive() || sy.RunViewOwnsInput() || ui.LanPanelOpen();
    const bool rlWas = rl.Visible();
    if (!otherOwns && !rl.WaitingKey()) { if (in.relicPanel) rl.RelicKey(); else if (in.recordPanel) rl.RecordKey(); }
    const bool rlOn = rl.Visible();
    const bool keyHint = rl.KeyHintOn();   //  选角 / the map in a run: the 查看 key on the native prompts' row
    UiInput runIn = ui.LotteryOwnsInput() || ui.Visible() || sy.Visible() || ui.DepartActive() || rlOn ? UiInput{} : in;
    sy.FrameRunView(run, runIn, 0, nullptr, {});
    runIn.runList = false;
    const bool runOn = sy.RunViewActive();
    UiInput questIn = ui.LotteryOwnsInput() || ui.Visible() || sy.RunViewOwnsInput() || rlOn ? UiInput{} : in;
    if (hud && hud->quests) {
        ui.FrameQuests(*hud->quests, questIn, 0, nullptr, {});
        questIn.questPanel = false;
        questOn = ui.QuestsActive() || ui.QuestsWanted();
    }
    // The open 命运轮盘 panel takes every key; the screens below get none. Then the LAN list and card.
    UiInput lotIn = in;
    UiInput lanIn = ui.LotteryOwnsInput() ? UiInput{} : in;
    // 加载提示: one read of the loading screen's state a frame (abyss_loading.h); while a tip shows a frame is built.
    // 设置 加载提示 off : no load is seen, so none starts and one on screen fades out
    const bool tipsOn = tips.Update(rl.LoadingTips() ? abyss_loading::Query() : abyss_loading::Info{}, in.padActive);
    // 潜在能力 刷新 : over the native dialog; under a screen of ours it fades away
    const bool rerollOn = reroll.Update(rerollView, rerollFresh, rlOn || ui.Visible() || sy.Visible() || ui.LotteryOwnsInput() ||
                                        ui.LanPanelOpen() || sy.RunViewOwnsInput() || ui.DepartActive(), in,
                                        displaySize.x > 0 && displaySize.y > 0 ? displaySize : ImGui::GetIO().DisplaySize);
    const bool tossOn = toss.Update(tossView, tossFresh, rlOn || ui.Visible() || sy.Visible() || ui.LotteryOwnsInput() || ui.LanPanelOpen() || sy.RunViewOwnsInput() || ui.DepartActive(), in);   // 深渊投掷
    const bool forgeOn = forge.Update(forgeView, forgeFresh, rlOn || ui.Visible() || sy.Visible() || ui.LotteryOwnsInput() || ui.LanPanelOpen() || sy.RunViewOwnsInput() || ui.DepartActive(), in,
                                      displaySize.x > 0 && displaySize.y > 0 ? displaySize : ImGui::GetIO().DisplaySize);
    if (!pickOn && !forgeOn && !tipsOn && !rerollOn && !tossOn && !rlOn && !keyHint && !ui.Visible() && !sy.Visible() && !sortieOn && !hudOn && !inviteOn && !lanOn && !questOn && !runOn && !ui.DepartActive() && !ui.ResultActive() && !ui.LotteryActive() && !rl.IntroOn()) {
        if (sortie) ui.FrameSortie(*sortie, in, 0, nullptr, {});  // resets the entry's focus; draws nothing
        if (hud && hud->lan) ui.FrameLan(*hud->lan, lanIn, 0, nullptr, {});   // the list key opens it for the next frame
        if (hud) ui.FrameInvite(hud->invite, lanIn, 0, nullptr, {}); // follows the owner's screen; draws nothing
        idle_ = true;
        return false;
    }
    ImGui_ImplDX12_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGuiIO& io = ImGui::GetIO();
    if (idle_) io.DeltaTime = 1.f / 60;   //  (as above)
    idle_ = false;
    if (displaySize.x > 0) io.DisplaySize = displaySize;  // render-target size (client rect may be DPI-virtualised)
    io.MouseDrawCursor = drawMouseCursor || pick.Owns();
    if (mouse.x >= 0) io.AddMousePosEvent(mouse.x, mouse.y);
    ImGui::NewFrame();
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (backdrop) {
        const Sprite& bg = sprites.Get(backdrop);
        if (bg) dl->AddImage(bg.tex, {0, 0}, io.DisplaySize);
    }
    if (tipsOn) tips.Draw(dl, &sprites, io.DisplaySize, body_, bold_);   // under all of ours
    if (rerollOn) reroll.Draw(dl, &sprites, io.DisplaySize, body_, bold_);
    if (forgeOn) forge.Draw(dl, &sprites, io.DisplaySize, body_, bold_);
    if (tossOn) toss.Draw(dl, &sprites, io.DisplaySize, body_);
    bool wasOpen = ui.Visible(), syWasOpen = sy.Visible();
    // The open LAN list owns the keys; the expedition list behind it gets none.
    if (sortie) ui.FrameSortie(*sortie, ui.LanPanelOpen() || ui.LotteryOwnsInput() ? UiInput{} : in, io.DeltaTime, dl, io.DisplaySize);
    if (hud && hud->lan) ui.FrameLan(*hud->lan, lanIn, io.DeltaTime, dl, io.DisplaySize);
    // Under the settings screen, whose opaque backdrop covers the invitation as it opens.
    if (hud) ui.PresentVote(hud->vote, lanIn, io.DeltaTime, dl, io.DisplaySize);   // takes the key before the invitation
    if (hud) ui.FrameInvite(hud->invite, lanIn, io.DeltaTime, dl, io.DisplaySize);
    ui.FrameSortieHint(io.DeltaTime, dl, io.DisplaySize);
    // the press that opened the oath screen must not also act inside it
    UiInput uiIn = lanIn;
    if (!wasOpen && ui.Visible()) {
        uiIn = UiInput{};
        uiIn.mouse = in.mouse;
    }
    ui.Frame(uiIn, io.DeltaTime, dl, io.DisplaySize);
    UiInput syIn = lanIn;
    if (!syWasOpen && sy.Visible()) { syIn = UiInput{}; syIn.mouse = in.mouse; }
    sy.Frame(syIn, io.DeltaTime, dl, io.DisplaySize);
    const bool intro = rl.IntroOn();   // the shot alone
    if (hud && !intro) ui.FrameHud(*hud, io.DeltaTime, dl, io.DisplaySize);
    if (questOn && !intro) ui.FrameQuests(*hud->quests, questIn, io.DeltaTime, dl, io.DisplaySize);
    if (runOn && !intro) sy.FrameRunView(run, runIn, io.DeltaTime, dl, io.DisplaySize);
    ui.FrameRankPage(hud && hud->rankPage && !intro, io.DeltaTime, dl, io.DisplaySize);
    if (keyHint && !rlOn && !intro) rl.FrameKeyHint(in, io.DeltaTime, dl, io.DisplaySize);
    if (rlOn) {   // the press that opened it must not also act inside it
        UiInput rlIn = in;
        if (!rlWas) { rlIn = UiInput{}; rlIn.mouse = in.mouse; }
        rlIn.relicPanel = rlIn.recordPanel = false;
        rl.Frame(rlIn, io.DeltaTime, dl, io.DisplaySize);
    }
    if (ui.Visible() || sy.Visible() || rl.Visible()) {   // the 字号 corner, over the screen
        cornerA_ = std::min(1.f, cornerA_ + io.DeltaTime * 5);
        textcorner::Draw(dl, &sprites, io.DisplaySize, body_, bold_, cornerHover, cornerA_);
    }
    if (pickOn) pick.Draw(dl, &sprites, io.DisplaySize, body_, bold_);
    ui.FrameDepart(sortie ? *sortie : SortieState{}, io.DeltaTime, dl, io.DisplaySize);  // above everything
    rl.FrameMvpIntro(io.DeltaTime, dl, io.DisplaySize);                                  //  镜头叠字
    if (const int sp = rl.SettlePage(); sp == 0) ui.HoldResult(); else if (sp == 1) ui.EndResult();   //  远征结算
    ui.FrameResult(io.DeltaTime, dl, io.DisplaySize);                                    // points banner
    ui.FrameLottery(lotIn, io.DeltaTime, dl, io.DisplaySize);                            // 命运轮盘 panel
    ImGui::Render();
    timing.uiBuildMs = Since(begin);
    return true;
}

bool OverlayCore::FixedFontAtlas() const {
    if (!ready || !ImGui::GetCurrentContext()) return false;
    const auto& io = ImGui::GetIO();
    return !(io.BackendFlags & ImGuiBackendFlags_RendererHasTextures) &&
           io.Fonts->TexData && io.Fonts->TexData->Status == ImTextureStatus_OK &&
           io.Fonts->TexData->Width == int(fontAtlasWidth) && io.Fonts->TexData->Height == int(fontAtlasHeight);
}

bool OverlayCore::Render(ID3D12GraphicsCommandList* cl, UINT frameSlot) {
    if (creditsFrame_) {
        LARGE_INTEGER begin{}; QueryPerformanceCounter(&begin);
        bool ok = credits.Render(cl, frameSlot);
        timing.recordMs += Since(begin);
        if (!ok) error = credits.error;
        return ok;
    }
    if (!FixedFontAtlas()) { error = "unexpected fixed font atlas mutation"; return false; }
    LARGE_INTEGER begin{}; QueryPerformanceCounter(&begin);
    ID3D12DescriptorHeap* heaps[] = {heap.heap};
    cl->SetDescriptorHeaps(1, heaps);
    if (frameSlot != UINT_MAX) ImGui_ImplDX12_SetFrameSlot(frameSlot);
    auto* draw = ImGui::GetDrawData();
    auto* textures = draw->Textures;
    draw->Textures = nullptr; // The immutable atlas is owned/uploaded by SpriteBank.
    ImGui_ImplDX12_RenderDrawData(draw, cl);
    draw->Textures = textures;
    timing.recordMs += Since(begin);
    const HRESULT hr = ImGui_ImplDX12_GetLastRenderResult();
    if (FAILED(hr)) { error = "imgui draw buffer creation/map failed: " + std::to_string(hr); return false; }
    return true;
}
