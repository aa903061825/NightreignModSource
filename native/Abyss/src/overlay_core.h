// ImGui context + DX12 backend + fonts + sprite bank + the Abyss UI, independent of who owns the swapchain.
#pragma once
#include <windows.h>
#include <d3d12.h>
#include <string>
#include "abyss_ui.h"
#include "gfx_dx12.h"
#include "abyss_credits.h"
#include "shenyuan_ui.h"
#include "relic_ui.h"
#include "yongye_ui.h"
#include "odds_ui.h"
#include "training_ui.h"
#include "loading_tips.h"
#include "reroll_ui.h"
#include "forge_ui.h"
#include "toss_hint.h"

struct OverlayRenderTiming {
    double uiBuildMs = 0, recordMs = 0, fenceWaitMs = 0, uploadMs = 0;
    unsigned uploads = 0;
};

class OverlayCore {
public:
    bool Init(HWND hwnd, ID3D12Device* dev, ID3D12CommandQueue* queue, int framesInFlight, DXGI_FORMAT rtvFormat,
              const std::wstring& dataDir, const std::wstring& iniPath);
    void Shutdown();
    // Runs one ImGui frame for the UI. Returns false when there is nothing to draw (UI hidden).
    // `sortie` (optional) drives the 漫步深渊 row inside the game's expedition list.
    bool BuildFrame(const UiInput& in, bool drawMouseCursor, ImVec2 displaySize = ImVec2(0, 0),
                    const SortieState* sortie = nullptr, const HudState* hud = nullptr);
    // Preview only: drawn full-screen under the UI (a captured game frame).
    const char* backdrop = nullptr;
    // A caller that skips busy frames must supply its completed GPU slot. This
    // couples the backend's upload VB/IB lifetime to the caller's allocator fence.
    bool Render(ID3D12GraphicsCommandList* cl, UINT frameSlot = UINT_MAX);

    OverlayRenderTiming timing{};
    double initialUploadMs = 0, initialFenceWaitMs = 0, fontBuildMs = 0;
    UINT fontAtlasWidth = 0, fontAtlasHeight = 0;
    float fontScale = 1;        // the window scale the font sizes were baked for (min(w / 1920, h / 1080))
    float fontScaleOverride = 0;   // preview only (--font-scale): bake for this scale instead of the window's
    char fontSizes[160] = {};   // the baked pixel sizes, for the log
    bool FixedFontAtlas() const;

    AbyssUI ui;
    ShenyuanUI sy;   // 深渊's own sortie page; the hand-off after it confirms is AbyssUI's
    RelicUI rl;      // 遗物 (遗物大改): its own key, over everything but the departure
    // 记录: a teammate's 记录 for 遗物 查看 (by Steam id; null = none). Yours is the HUD's (HudState::record).
    std::function<const RecordBoard*(uint64_t steam)> recordPeer;
    // 夜咒 talent tree (opened from NPC's menu); while it is open it owns the frame instead of `ui`
    YongyeUI yy;
    // 特异地形 (opened from NPC's menu): full screen like the tree, takes every key while open
    OddsUI od;
    // 训练场 (the sparring ground's 训练用品 station): full screen like 出征设置, takes every key while open
    TrainingUI tr;
    // 加载提示 : bottom left over the game's black loading screen (loading_tips.h)
    loadtips::State tips;
    // 潜在能力 刷新 : under the native 三选一 cards (reroll_ui.h); dll_main feeds Core's view each frame
    rerollui::State reroll;
    ability_reroll_abi::View rerollView{};
    bool rerollFresh = false;
    // the forge menu's 重随已有词条 switch and 命运武器's pick panel (forge_ui.h); dll_main feeds both views each frame
    forgeui::Switch forge;
    forge_switch_abi::View forgeView{};
    bool forgeFresh = false;
    forgeui::Pick pick;
    fate_reroll_abi::View pickView{};
    bool pickFresh = false;
    weapon_art::Pack weaponArt;
    // 深渊投掷: the ally on the sword is told to press (toss_hint.h); dll_main feeds Core's view each frame
    tossui::State toss;
    ally_toss_abi::View tossView{};
    bool tossFresh = false;
    SrvHeap heap;
    SpriteBank sprites;
    // Destroy the credits backend before the SRV heap it frees descriptors into.
    abyss_credits::Roll credits;
    std::string error;
    bool ready = false;
private:
    bool creditsFrame_ = false;
    const RecordBoard* localRecord_ = nullptr;   // this frame's HudState::record
    bool idle_ = true;   //  the last call built no ImGui frame: the Win32 backend's clock is stale (its DeltaTime = the idle time)
    ImFont* body_ = nullptr; ImFont* bold_ = nullptr;   // the 字号 corner's (text_size_corner.h)
    float cornerA_ = 0;
    bool cornerPress_ = false, cornerDrag_ = false;   // the button went down on the corner / on its track
};
