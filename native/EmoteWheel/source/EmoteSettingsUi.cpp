#include "EmoteSettingsUi.h"
#include "EmoteWheelInput.h"
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace ew::settings {
namespace {
namespace pad = config::pad;
const ImU32 kGold = IM_COL32(222, 184, 112, 255), kText = IM_COL32(238, 230, 214, 255), kMuted = IM_COL32(168, 160, 146, 255);
const ImVec4 kGoldV(0.87f, 0.72f, 0.44f, 1.0f), kMutedV(0.66f, 0.63f, 0.57f, 1.0f), kWarnV(0.95f, 0.55f, 0.42f, 1.0f);
constexpr ImGuiWindowFlags kFixed = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing;
float Clamp01(float v) noexcept { return std::clamp(v, 0.0f, 1.0f); }
float EaseOutCubic(float t) noexcept { t = 1 - Clamp01(t); return 1 - t * t * t; }
std::string PadBitsName(std::uint32_t bits) {
    std::string s;
    for (const pad::Name* n = pad::Names(); n->bit; ++n) if (bits & n->bit) { if (!s.empty()) s += " + "; s += T(n->label); }
    return s.empty() ? T("无") : s;
}
// Gold-on-ink style matching the wheel; applied only while the panel draws.
void ApplyStyle(ImGuiStyle& st, float ui, float alpha) {
    st = ImGuiStyle();
    st.WindowRounding = 10; st.FrameRounding = 6; st.GrabRounding = 6; st.ChildRounding = 6; st.PopupRounding = 6;
    st.FramePadding = ImVec2(12, 6); st.ItemSpacing = ImVec2(10, 9); st.WindowBorderSize = 0; st.ScrollbarSize = 14;
    st.ScaleAllSizes(ui);
    st.FontSizeBase = 17.0f * ui;
    st.Alpha = alpha;
    ImVec4* c = st.Colors;
    c[ImGuiCol_WindowBg] = ImVec4(0.085f, 0.08f, 0.074f, 0.0f);
    c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = ImVec4(0.12f, 0.11f, 0.10f, 0.98f);
    c[ImGuiCol_Text] = ImVec4(0.93f, 0.90f, 0.84f, 1);
    c[ImGuiCol_TextDisabled] = ImVec4(0.5f, 0.48f, 0.44f, 1);
    c[ImGuiCol_Button] = ImVec4(0.24f, 0.20f, 0.15f, 1);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.45f, 0.35f, 0.20f, 1);
    c[ImGuiCol_ButtonActive] = ImVec4(0.60f, 0.46f, 0.24f, 1);
    c[ImGuiCol_FrameBg] = ImVec4(0.17f, 0.16f, 0.14f, 1);
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.25f, 0.22f, 0.17f, 1);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.30f, 0.26f, 0.19f, 1);
    c[ImGuiCol_CheckMark] = kGoldV; c[ImGuiCol_SliderGrab] = kGoldV; c[ImGuiCol_SliderGrabActive] = ImVec4(1, 0.85f, 0.55f, 1);
    c[ImGuiCol_Separator] = ImVec4(0.87f, 0.72f, 0.44f, 0.25f);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0); c[ImGuiCol_ScrollbarGrab] = ImVec4(0.35f, 0.30f, 0.22f, 1);
    c[ImGuiCol_Header] = ImVec4(0.35f, 0.28f, 0.18f, 1); c[ImGuiCol_HeaderHovered] = ImVec4(0.45f, 0.35f, 0.20f, 1);
    c[ImGuiCol_NavCursor] = ImVec4(1.0f, 0.85f, 0.55f, 1);
}
}

void Panel::Open(const Host& host, U64 now) {
    iniPath_ = host.root + L"\\EmoteWheel.ini";
    layoutPath_ = host.root + L"\\" + ui::LayoutFileName;
    settings = config::Load(iniPath_);
    mutes = mute::Snapshot();
    stickers = library::Wheel(); received = library::Received(); libraryVersion_ = library::Version();
    if (!ui::LoadLayout(layoutPath_, layout)) layout = ui::DefaultLayout(stickers);
    page = std::clamp(page, 0, std::max(0, static_cast<int>(layout.pages.size()) - 1));
    RebuildPages();
    open_ = true; openedAt_ = now; closedAt_ = 0;
    recording = Recording::None; drag_ = {}; selected = -1; status_.clear();
    escPrev_ = true; padBlocked_ = 0xFFFFFFFFu; padPrev_ = 0; titleBufferPage_ = -1;
    slotPhraseKey_ = -2; slotPhraseActive_ = focusSlotPhrase_ = false; libraryPage_ = -1; CancelAsk();
}
void Panel::Close(U64 now) noexcept {
    if (!open_) return;
    open_ = false; closedAt_ = now; drag_ = {}; recording = Recording::None;
}
void Panel::RebuildPages() {
    if (!layout.present) layout = ui::DefaultLayout(stickers); // follows new files until edited
    editPages = ui::BuildPages(stickers, layout, true);
    page = std::clamp(page, 0, std::max(0, static_cast<int>(layout.pages.size()) - 1));
}
void Panel::LayoutChanged(const Host& host, U64 now) {
    layout.present = true; RebuildPages();
    if (!host.canSave) return;
    if (ui::SaveLayout(layoutPath_, layout)) { result_.layoutSaved = true; Status(TK("已保存"), now); }
    else Status(TK("保存失败：文件夹没有写入权限"), now);
}
void Panel::SettingsChanged(const Host& host, U64 now) {
    if (!host.canSave) return;
    if (config::SaveBindings(iniPath_, settings)) { result_.settingsSaved = true; Status(TK("已保存"), now); }
    else Status(TK("保存失败：文件夹没有写入权限"), now);
}
ImVec2 Panel::SlotPoint(int slot) const {
    const float a = -3.14159265f * 0.5f + slot * 3.14159265f / 4;
    return ImVec2(probeCenter.x + std::cos(a) * 166 * probeScale, probeCenter.y + std::sin(a) * 166 * probeScale);
}

Result Panel::Draw(const Host& host, U64 now, ImVec2 display, const PadInput& pad) {
    result_ = {};
    const float pOpen = open_ ? EaseOutCubic((now - openedAt_) / 180.0f) : 1 - EaseOutCubic((now - closedAt_) / 160.0f);
    if (pOpen <= 0.001f) return result_;
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    bg->AddRectFilled(ImVec2(0, 0), display, IM_COL32(6, 6, 8, static_cast<int>(150 * pOpen)));
    if (!open_) return result_; // closing: only the backdrop fades out
    if (library::Version() != libraryVersion_) RefreshLibrary();
    if (std::string notice; host.takeNotice && host.takeNotice(notice)) Status(notice.c_str(), now);

    // Panel frame, centred, sliding up slightly as it opens.
    const float H = std::floor(display.y * 0.88f), W = std::floor(std::min(display.x * 0.94f, H * 1.78f));
    ui_ = std::clamp(H / 860.0f, 0.62f, 1.5f);
    const ImVec2 p0(std::floor((display.x - W) * 0.5f), std::floor((display.y - H) * 0.5f + 14 * ui_ * (1 - pOpen)));
    panel_ = {p0, ImVec2(p0.x + W, p0.y + H)};
    header_ = {p0, ImVec2(p0.x + W, p0.y + 62 * ui_)};
    for (int k = 4; k >= 1; --k) bg->AddRectFilled(ImVec2(p0.x - k * 3 * ui_, p0.y - k * 3 * ui_ + 6 * ui_), ImVec2(panel_.max.x + k * 3 * ui_, panel_.max.y + k * 3 * ui_ + 6 * ui_), IM_COL32(0, 0, 0, static_cast<int>(28 * pOpen)), 16 * ui_);
    bg->AddRectFilled(panel_.min, panel_.max, IM_COL32(22, 20, 18, static_cast<int>(246 * pOpen)), 14 * ui_);
    bg->AddRectFilledMultiColor(ImVec2(p0.x + 2, p0.y + 2), ImVec2(panel_.max.x - 2, header_.max.y), IM_COL32(44, 38, 30, static_cast<int>(200 * pOpen)), IM_COL32(44, 38, 30, static_cast<int>(200 * pOpen)), IM_COL32(22, 20, 18, 0), IM_COL32(22, 20, 18, 0));
    bg->AddLine(ImVec2(p0.x + 18 * ui_, header_.max.y), ImVec2(panel_.max.x - 18 * ui_, header_.max.y), IM_COL32(222, 184, 112, static_cast<int>(70 * pOpen)), 1.0f);
    bg->AddRect(panel_.min, panel_.max, IM_COL32(222, 184, 112, static_cast<int>(120 * pOpen)), 14 * ui_, 0, 1.4f * ui_);

    ImGuiStyle saved = ImGui::GetStyle();
    ApplyStyle(ImGui::GetStyle(), ui_, pOpen);
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad; io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    ImGui::PushFont(fonts_.regular, 17 * ui_);
    HandlePad(host, now, pad);
    const bool esc = host.keyDown && host.keyDown(VK_ESCAPE);
    // Esc in a text box only leaves the box (ImGui reverts the edit).
    if (esc && !escPrev_ && recording == Recording::None && !io.WantTextInput) { if (Asking()) CancelAsk(); else result_.closed = true; }
    escPrev_ = esc;
    Header(now);
    if (tab == Tab::Layout) { LayoutTab(host, now, bg); Library(host, now); }
    else if (tab == Tab::Mutes) MutesTab(host, now);
    else BindingsTab(host, now, pad);
    ImGui::PopFont();
    ImGui::GetStyle() = saved;
    if (result_.closed) Close(now);
    return result_;
}

void Panel::HandlePad(const Host& host, U64 now, const PadInput& pad) {
    // Buttons held when the panel opened (A from the wheel) count only after release.
    padBlocked_ &= pad.buttons;
    padEff_ = pad.buttons & ~padBlocked_;
    const std::uint32_t pressed = padEff_ & ~padPrev_;
    padPrev_ = padEff_; padPressed_ = 0;
    ImGuiIO& io = ImGui::GetIO();
    const bool live = recording != Recording::Pad;
    auto key = [&](ImGuiKey k, std::uint32_t bit) { io.AddKeyEvent(k, live && (padEff_ & bit) != 0); };
    key(ImGuiKey_GamepadFaceDown, pad::A); key(ImGuiKey_GamepadDpadUp, pad::Up); key(ImGuiKey_GamepadDpadDown, pad::Down);
    key(ImGuiKey_GamepadDpadLeft, pad::Left); key(ImGuiKey_GamepadDpadRight, pad::Right);
    auto stick = [&](ImGuiKey k, float v) { const float a = live && v > 0.25f ? std::min(1.0f, (v - 0.25f) / 0.6f) : 0.0f; io.AddKeyAnalogEvent(k, a > 0.1f, a); };
    stick(ImGuiKey_GamepadLStickLeft, -pad.lx); stick(ImGuiKey_GamepadLStickRight, pad.lx);
    stick(ImGuiKey_GamepadLStickUp, pad.ly); stick(ImGuiKey_GamepadLStickDown, -pad.ly);
    if (!live) return;
    padPressed_ = pressed;
    if (pressed & pad::B) { if (Asking()) CancelAsk(); else result_.closed = true; }
    if (Asking()) return; // the delete question owns the pad
    // LT / RT step through the tabs.
    if (pressed & pad::LT) { tab = tab == Tab::Mutes ? Tab::Bindings : Tab::Layout; recording = Recording::None; }
    if (pressed & pad::RT) { tab = tab == Tab::Layout ? Tab::Bindings : Tab::Mutes; recording = Recording::None; }
    if (tab != Tab::Layout || layout.pages.empty()) return;
    const int count = static_cast<int>(layout.pages.size());
    if (pressed & pad::LB) { page = (page + count - 1) % count; selected = -1; }
    if (pressed & pad::RB) { page = (page + 1) % count; selected = -1; }
    // Right stick points at a slot; A on a tile then fills it, X clears it.
    if (pad.rx * pad.rx + pad.ry * pad.ry > 0.36f) selected = input::SlotForVector(pad.rx, -pad.ry);
    if ((pressed & pad::X) && selected >= 0) { layout.pages[static_cast<std::size_t>(page)].slots[static_cast<std::size_t>(selected)] = {}; LayoutChanged(host, now); }
}

void Panel::Header(U64 now) {
    const float ui = ui_;
    ImGui::SetNextWindowPos(header_.min); ImGui::SetNextWindowSize(ImVec2(header_.max.x - header_.min.x, header_.max.y - header_.min.y));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22 * ui, 13 * ui));
    ImGui::Begin("##ew_settings_header", nullptr, kFixed | ImGuiWindowFlags_NoBackground);
    ImGui::PushFont(fonts_.bold, 23 * ui); ImGui::TextColored(kGoldV, T("表情轮盘设置")); ImGui::PopFont();
    ImGui::SameLine(0, 30 * ui);
    auto tabButton = [&](const char* label, Tab t, const char* padHint) {
        const bool active = tab == t;
        ImGui::PushStyleColor(ImGuiCol_Button, active ? ImVec4(0.55f, 0.42f, 0.22f, 1) : ImVec4(0.2f, 0.18f, 0.15f, 1));
        ImGui::PushFont(fonts_.bold, 17 * ui);
        if (ImGui::Button(label, ImVec2(128 * ui, 34 * ui)) && !active) { tab = t; recording = Recording::None; }
        const ImVec2 mid((ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f, (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f);
        if (t == Tab::Bindings) probeTabBindings = mid;
        if (t == Tab::Mutes) probeTabMutes = mid;
        ImGui::PopFont(); ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(T("手柄 %s"), padHint);
        ImGui::SameLine(0, 8 * ui);
    };
    tabButton(T("轮盘布局"), Tab::Layout, "LT"); tabButton(T("按键与手柄"), Tab::Bindings, "LT / RT"); tabButton(T("屏蔽队友"), Tab::Mutes, "RT");
    const float closeW = 108 * ui, right = header_.max.x - header_.min.x - 22 * ui;
    if (!status_.empty() && now - statusAt_ < 3000) {
        const ImVec2 size = ImGui::CalcTextSize(status_.c_str());
        ImGui::SameLine(right - closeW - size.x - 18 * ui);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(statusWarn_ ? kWarnV : kGoldV, "%s", status_.c_str());
    }
    ImGui::SameLine(right - closeW);
    if (ImGui::Button(T("关闭  Esc"), ImVec2(closeW, 34 * ui))) result_.closed = true;
    probeClose = ImVec2((ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f, (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f);
    ImGui::End(); ImGui::PopStyleVar();
}

// ---- 轮盘布局 ----------------------------------------------------------------------
ImVec2 Panel::WheelCenter(float& scale) const {
    const float ui = ui_, left = panel_.min.x, right = panel_.min.x + (panel_.max.x - panel_.min.x) * 0.58f;
    const float top = strip_.max.y + 10 * ui, bottom = panel_.max.y - 44 * ui;
    const float radius = std::min((right - left) * 0.5f - 24 * ui, (bottom - top) * 0.5f);
    scale = std::clamp(radius / (ui::WheelOuterRadius + 30.0f), 0.4f, 1.6f);
    return ImVec2((left + right) * 0.5f, (top + bottom) * 0.5f);
}
int Panel::SlotAt(ImVec2 c, float scale, ImVec2 m) const {
    const float dx = m.x - c.x, dy = m.y - c.y, r = std::sqrt(dx * dx + dy * dy);
    if (r < ui::WheelInnerRadius * scale * 0.7f || r > (ui::WheelOuterRadius + 26) * scale) return -1;
    return input::SlotForVector(dx, dy);
}
void Panel::DrawSlotItem(const Host& host, ImDrawList* d, const ui::LayoutSlot& slot, ImVec2 c, float size, U64 now, float alpha) const {
    if (slot.kind == ui::LayoutSlot::Kind::Gesture) {
        d->AddCircleFilled(c, size * 0.55f, IM_COL32(24, 22, 20, static_cast<int>(220 * alpha)));
        ui::DrawGestureIcon(d, slot.gesture, c, size * 0.8f, IM_COL32(240, 220, 170, static_cast<int>(255 * alpha)), now / 1000.0f, 1);
    } else if (slot.kind == ui::LayoutSlot::Kind::Sticker) {
        if (const auto* s = ui::FindSticker(stickers, slot.file)) ui::DrawSticker(d, Lookup(host, s->hash), c, size, alpha, now, size * 0.08f);
    } else if (slot.kind == ui::LayoutSlot::Kind::Phrase) {
        d->AddCircleFilled(c, size * 0.55f, IM_COL32(24, 22, 20, static_cast<int>(220 * alpha)));
        ui::DrawPhraseIcon(d, c, size * 0.5f, IM_COL32(240, 220, 170, static_cast<int>(255 * alpha)));
    }
}
void Panel::PlaceDrop(const Host& host, int target, U64 now) {
    auto& slots = layout.pages[static_cast<std::size_t>(page)].slots;
    if (drag_.fromSlot >= 0 && drag_.fromPage >= 0 && drag_.fromPage < static_cast<int>(layout.pages.size())) {
        auto& from = layout.pages[static_cast<std::size_t>(drag_.fromPage)].slots[static_cast<std::size_t>(drag_.fromSlot)];
        std::swap(from, slots[static_cast<std::size_t>(target)]);
    } else slots[static_cast<std::size_t>(target)] = drag_.item;
    selected = target; LayoutChanged(host, now);
}
void Panel::RefreshLibrary() {
    stickers = library::Wheel(); received = library::Received(); libraryVersion_ = library::Version();
    // Files on their way to the Recycle Bin stay out of the list until the scan drops them.
    auto removing = [&](const library::Info& s) {
        if (s.origin != library::Origin::Custom) return false;
        for (const auto& f : removing_) if (_wcsicmp(f.c_str(), s.file.c_str()) == 0) return true;
        return false;
    };
    removing_.erase(std::remove_if(removing_.begin(), removing_.end(), [&](const std::wstring& f) {
        const auto* s = ui::FindSticker(stickers, f); return !s || s->origin != library::Origin::Custom; }), removing_.end());
    stickers.erase(std::remove_if(stickers.begin(), stickers.end(), removing), stickers.end());
    RebuildPages();
}
void Panel::DeletePopup(const Host& host, U64 now) {
    const float ui = ui_;
    if (openDelete_) { ImGui::OpenPopup("##ew_delete"); openDelete_ = false; }
    ImGui::SetNextWindowPos(ImVec2((panel_.min.x + panel_.max.x) * 0.5f, (panel_.min.y + panel_.max.y) * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(26 * ui, 20 * ui));
    if (ImGui::BeginPopupModal("##ew_delete", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove)) {
        if (!Asking()) ImGui::CloseCurrentPopup();
        else if (!deletePhrase_.empty()) {
            ImGui::PushFont(fonts_.bold, 20 * ui); ImGui::TextColored(kGoldV, T("删除快捷语「%s」？"), ui::ShowPhrase(deletePhrase_).c_str()); ImGui::PopFont();
            ImGui::TextColored(kMutedV, T("轮盘上用到这句的格子会一起清空。"));
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.22f, 0.16f, 1)); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.72f, 0.30f, 0.20f, 1));
            const bool yes = ImGui::Button(T("删除"), ImVec2(120 * ui, 36 * ui));
            probeDeleteYes = ImVec2((ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f, (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f);
            ImGui::PopStyleColor(2);
            ImGui::SameLine();
            if (ImGui::Button(T("取消"), ImVec2(120 * ui, 36 * ui))) deletePhrase_.clear();
            if (yes) {
                const std::string text = deletePhrase_; deletePhrase_.clear();
                if (!layout.present) layout = ui::DefaultLayout(stickers);
                ui::RemoveOwnPhrase(layout, text); selected = -1; LayoutChanged(host, now); Status(TK("已删除"), now);
                ImGui::CloseCurrentPopup();
            }
        } else {
            const std::string name = ui::Narrow(deleteFile_);
            ImGui::PushFont(fonts_.bold, 20 * ui);
            ImGui::TextColored(kGoldV, deleteBuiltin_ ? T("隐藏内置表情「%s」？") : T("删除「%s」？"), name.c_str());
            ImGui::PopFont();
            const float size = 96 * ui;
            ImGui::Dummy(ImVec2(size, size));
            if (const auto* s = ui::FindSticker(stickers, deleteFile_)) {
                const ImVec2 a = ImGui::GetItemRectMin();
                ui::DrawSticker(ImGui::GetWindowDrawList(), Lookup(host, s->hash), ImVec2(a.x + size * 0.5f, a.y + size * 0.5f), size, 1, now, size * 0.08f);
            }
            ImGui::TextColored(kMutedV, "%s", deleteBuiltin_ ? T("内置表情只是不再显示，可以用下面的「显示隐藏的内置表情」找回。") : T("图片会移到回收站，需要时可以从回收站找回。"));
            ImGui::TextColored(kMutedV, T("轮盘上用到它的格子会一起清空。"));
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.22f, 0.16f, 1)); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.72f, 0.30f, 0.20f, 1));
            const bool yes = ImGui::Button(deleteBuiltin_ ? T("隐藏") : T("删除"), ImVec2(120 * ui, 36 * ui));
            probeDeleteYes = ImVec2((ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f, (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f);
            ImGui::PopStyleColor(2);
            ImGui::SameLine();
            if (ImGui::Button(T("取消"), ImVec2(120 * ui, 36 * ui))) deleteFile_.clear();
            if (yes) {
                const std::wstring file = deleteFile_; deleteFile_.clear();
                if (!layout.present) layout = ui::DefaultLayout(stickers);
                ui::ClearSticker(layout, file); selected = -1;
                if (deleteBuiltin_) { layout.hidden.push_back(file); LayoutChanged(host, now); Status(TK("已隐藏"), now); }
                else {
                    removing_.push_back(file);
                    if (host.recycleCustom) host.recycleCustom(file);
                    RefreshLibrary(); LayoutChanged(host, now); Status(TK("正在删除…"), now);
                }
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}
// Click (or A) on a library tile: fill the selected slot (or the first empty one) and move on.
void Panel::PlaceItem(const Host& host, const ui::LayoutSlot& item, U64 now) {
    const int target = selected >= 0 ? selected : NextEmpty(-1);
    if (target >= 0) {
        layout.pages[static_cast<std::size_t>(page)].slots[static_cast<std::size_t>(target)] = item; LayoutChanged(host, now);
        selected = NextEmpty(target);
    } else Status(TK("这一页已经放满了，先选一个格子再替换"), now);
}
int Panel::NextEmpty(int after) const {
    const auto& slots = layout.pages[static_cast<std::size_t>(page)].slots;
    for (int k = 1; k <= input::Slots; ++k) { const int i = (after + k) % input::Slots; if (slots[static_cast<std::size_t>(i)].kind == ui::LayoutSlot::Kind::Empty) return i; }
    return -1;
}
void Panel::LayoutTab(const Host& host, U64 now, ImDrawList* d) {
    const float ui = ui_;
    if (layout.pages.empty()) { layout.pages.push_back(ui::LayoutPage{"表情", {}}); RebuildPages(); } // i18n-ignore: saved, shown via PageTitle
    page = std::clamp(page, 0, static_cast<int>(layout.pages.size()) - 1);
    ImGuiIO& io = ImGui::GetIO();
    const float leftW = (panel_.max.x - panel_.min.x) * 0.58f;
    strip_ = {ImVec2(panel_.min.x + 14 * ui, header_.max.y + 8 * ui), ImVec2(panel_.min.x + leftW - 8 * ui, header_.max.y + 146 * ui)};
    // Tabs that do not fit start another row, and the strip grows by it.
    const ImGuiStyle& style = ImGui::GetStyle();
    const float tabSize = 16 * ui, stripWidth = strip_.max.x - strip_.min.x - style.WindowPadding.x * 2;
    float tabX = 0; int tabRows = 1;
    const auto newRow = [&](const char* text) {
        const float w = fonts_.bold->CalcTextSizeA(tabSize, FLT_MAX, 0, text).x + style.FramePadding.x * 2;
        const bool wrap = tabX > 0 && tabX + w > stripWidth;
        if (wrap) { tabX = 0; ++tabRows; }
        tabX += w + style.ItemSpacing.x;
        return wrap;
    };
    std::vector<bool> tabWraps;
    for (const auto& p : layout.pages) tabWraps.push_back(newRow(ui::PageTitle(p.title).c_str()));
    const bool roomForPage = layout.pages.size() < ui::MaximumPages;
    tabWraps.push_back(roomForPage && newRow(T("+ 新页面")));
    strip_.max.y += (tabRows - 1) * (tabSize + style.FramePadding.y * 2 + style.ItemSpacing.y);
    library_ = {ImVec2(panel_.min.x + leftW, header_.max.y + 1), ImVec2(panel_.max.x - 1, panel_.max.y - 1)};
    // Page strip.
    ImGui::SetNextWindowPos(strip_.min); ImGui::SetNextWindowSize(ImVec2(strip_.max.x - strip_.min.x, strip_.max.y - strip_.min.y));
    ImGui::Begin("##ew_settings_pages", nullptr, kFixed | ImGuiWindowFlags_NoBackground);
    ImGui::PushFont(fonts_.bold, 16 * ui);
    for (int i = 0; i < static_cast<int>(layout.pages.size()); ++i) {
        const bool active = i == page;
        if (i && !tabWraps[static_cast<std::size_t>(i)]) ImGui::SameLine();
        ImGui::PushID(i);
        ImGui::PushStyleColor(ImGuiCol_Button, active ? ImVec4(0.55f, 0.42f, 0.22f, 1) : ImVec4(0.2f, 0.18f, 0.15f, 1));
        if (ImGui::Button(ui::PageTitle(layout.pages[static_cast<std::size_t>(i)].title).c_str())) { page = i; selected = -1; }
        // While dragging, hovering a page tab switches to it.
        if (drag_.active && drag_.moved && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) page = i;
        ImGui::PopStyleColor(); ImGui::PopID();
    }
    if (roomForPage && !tabWraps.back()) ImGui::SameLine();
    if (roomForPage && ImGui::Button(T("+ 新页面"))) {
        layout.pages.push_back(ui::LayoutPage{T("新页面"), {}}); page = static_cast<int>(layout.pages.size()) - 1; selected = 0; LayoutChanged(host, now);
    }
    ImGui::PopFont();
    auto& current = layout.pages[static_cast<std::size_t>(page)];
    if (titleBufferPage_ != page || !ImGui::IsAnyItemActive()) { strncpy_s(titleBuffer_, ui::PageTitle(current.title).c_str(), _TRUNCATE); titleBufferPage_ = page; }
    ImGui::AlignTextToFramePadding(); ImGui::TextColored(kMutedV, T("页面名称")); ImGui::SameLine();
    ImGui::SetNextItemWidth(160 * ui);
    if (ImGui::InputText("##title", titleBuffer_, sizeof(titleBuffer_))) {
        std::string t = config::Trim(titleBuffer_); for (char& ch : t) if (ch == '[' || ch == ']') ch = ' ';
        if (!t.empty() && t != current.title && t != ui::PageTitle(current.title)) { current.title = t; LayoutChanged(host, now); }
    }
    ImGui::SameLine();
    if (ImGui::Button(T("左移")) && page > 0) { std::swap(layout.pages[static_cast<std::size_t>(page)], layout.pages[static_cast<std::size_t>(page - 1)]); --page; LayoutChanged(host, now); }
    ImGui::SameLine();
    if (ImGui::Button(T("右移")) && page + 1 < static_cast<int>(layout.pages.size())) { std::swap(layout.pages[static_cast<std::size_t>(page)], layout.pages[static_cast<std::size_t>(page + 1)]); ++page; LayoutChanged(host, now); }
    ImGui::SameLine();
    if (ImGui::Button(T("清空本页"))) { layout.pages[static_cast<std::size_t>(page)].slots = {}; LayoutChanged(host, now); }
    ImGui::SameLine();
    ImGui::BeginDisabled(layout.pages.size() <= 1);
    if (ImGui::Button(T("删除本页"))) { layout.pages.erase(layout.pages.begin() + page); page = std::max(0, page - 1); selected = -1; LayoutChanged(host, now); }
    ImGui::EndDisabled();
    PhraseRow(host, now);
    ImGui::End();

    // Wheel (drawn behind the windows, on top of the panel frame).
    float scale = 1; const ImVec2 c = WheelCenter(scale);
    probeCenter = c; probeScale = scale;
    const bool overUi = strip_.Contains(io.MousePos) || library_.Contains(io.MousePos) || header_.Contains(io.MousePos) || !panel_.Contains(io.MousePos);
    const int hover = overUi ? -1 : SlotAt(c, scale, io.MousePos);
    if (!overUi && hover >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        selected = hover;
        const auto& slot = layout.pages[static_cast<std::size_t>(page)].slots[static_cast<std::size_t>(hover)];
        if (slot.kind != ui::LayoutSlot::Kind::Empty) { drag_ = {}; drag_.active = true; drag_.item = slot; drag_.fromPage = page; drag_.fromSlot = hover; drag_.start = io.MousePos; }
    }
    if (!overUi && hover >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        layout.pages[static_cast<std::size_t>(page)].slots[static_cast<std::size_t>(hover)] = {}; LayoutChanged(host, now);
    }
    if (!overUi && hover >= 0 && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) &&
        layout.pages[static_cast<std::size_t>(page)].slots[static_cast<std::size_t>(hover)].kind == ui::LayoutSlot::Kind::Phrase) focusSlotPhrase_ = true;
    if (!overUi && hover < 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) selected = -1;
    editView_.open = true; editView_.page = std::clamp(page, 0, static_cast<int>(editPages.size()) - 1);
    editView_.hover = hover >= 0 ? hover : selected; editView_.px = editView_.py = 0;
    static const std::vector<ui::Member> noMembers; static const std::vector<ui::Popup> noPopups;
    ui::Frame f; f.nowMs = now; f.display = ImGui::GetIO().DisplaySize; f.scale = scale; f.wheel = &editView_; f.pages = &editPages;
    f.members = &noMembers; f.popups = &noPopups; f.editor = true; f.wheelCenter = c;
    f.selectHint = T("拖入表情、动作或快捷语");
    f.lookup = [this, &host](const ui::Hash& h) { return Lookup(host, h); };
    editRenderer_.Draw(d, f);
    // Slot markers for empty or missing items.
    for (int i = 0; i < input::Slots; ++i) {
        const auto& slot = layout.pages[static_cast<std::size_t>(page)].slots[static_cast<std::size_t>(i)];
        const ImVec2 p = SlotPoint(i);
        if (slot.kind == ui::LayoutSlot::Kind::Empty) {
            d->AddCircle(p, 22 * scale, IM_COL32(222, 184, 112, i == selected ? 200 : 70), 0, 1.5f * scale);
            d->AddText(fonts_.regular, 22 * scale, ImVec2(p.x - 6 * scale, p.y - 14 * scale), IM_COL32(222, 184, 112, i == selected ? 220 : 90), "+");
        } else if (slot.kind == ui::LayoutSlot::Kind::Sticker && !ui::FindSticker(stickers, slot.file)) {
            d->AddText(fonts_.regular, 15 * scale, ImVec2(p.x - 30 * scale, p.y - 9 * scale), IM_COL32(240, 140, 110, 230), T("文件缺失"));
        }
    }
    const char* help = T("拖动右侧的表情、动作或快捷语到格子上 · 格子之间拖动交换 · 拖出轮盘或右键清空 · 双击快捷语改字");
    const char* padHelp = T("手柄：右摇杆选格子，A 放入，X 清空，Y 删除表情，LB/RB 换页");
    const float fs = 14.5f * ui;
    const ImVec2 hs = ImGui::CalcTextSize(help), ps = ImGui::CalcTextSize(padHelp);
    const float k = fs / ImGui::GetFontSize();
    d->AddText(fonts_.regular, fs, ImVec2(c.x - hs.x * 0.5f * k, panel_.max.y - 46 * ui), kMuted, help);
    d->AddText(fonts_.regular, fs, ImVec2(c.x - ps.x * 0.5f * k, panel_.max.y - 26 * ui), kMuted, padHelp);

    // Drag ghost and drop.
    if (drag_.active) {
        const float dx = io.MousePos.x - drag_.start.x, dy = io.MousePos.y - drag_.start.y;
        if (dx * dx + dy * dy > 36) drag_.moved = true;
        if (drag_.moved) DrawSlotItem(host, ImGui::GetForegroundDrawList(), drag_.item, io.MousePos, 70 * ui, now, 0.85f);
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            const int target = SlotAt(c, scale, io.MousePos);
            if (drag_.moved) {
                const bool overStrip = strip_.Contains(io.MousePos), overLibrary = library_.Contains(io.MousePos);
                const bool fromWheel = drag_.fromSlot >= 0 && drag_.fromPage < static_cast<int>(layout.pages.size());
                if (target >= 0 && !overStrip && !overLibrary) PlaceDrop(host, target, now);
                else if (overStrip) {
                    // Dropped on the page tabs: first empty slot of that page.
                    const int empty = NextEmpty(-1);
                    if (empty >= 0 && (!fromWheel || drag_.fromPage != page)) {
                        layout.pages[static_cast<std::size_t>(page)].slots[static_cast<std::size_t>(empty)] = drag_.item;
                        if (fromWheel) layout.pages[static_cast<std::size_t>(drag_.fromPage)].slots[static_cast<std::size_t>(drag_.fromSlot)] = {};
                        selected = empty; LayoutChanged(host, now);
                    }
                } else if (fromWheel) { // dragged off the wheel or back to the library: remove
                    layout.pages[static_cast<std::size_t>(drag_.fromPage)].slots[static_cast<std::size_t>(drag_.fromSlot)] = {}; LayoutChanged(host, now);
                }
            }
            drag_ = {};
        }
    }
}
// Third strip row: write the words of the selected slot (or the next empty one).
// Changes apply as they are typed, like the page name; Enter on a new phrase
// moves on to the next empty slot.
void Panel::PhraseRow(const Host& host, U64 now) {
    const float ui = ui_;
    auto& slots = layout.pages[static_cast<std::size_t>(page)].slots;
    const int target = selected >= 0 ? selected : NextEmpty(-1);
    const ui::LayoutSlot::Kind kind = target >= 0 ? slots[static_cast<std::size_t>(target)].kind : ui::LayoutSlot::Kind::Empty;
    const std::string source = kind == ui::LayoutSlot::Kind::Phrase ? slots[static_cast<std::size_t>(target)].phrase : std::string();
    const int key = target < 0 ? -1 : page * input::Slots + target;
    if (!slotPhraseActive_ && (key != slotPhraseKey_ || source != slotPhraseSource_)) {
        strncpy_s(slotPhrase_, ui::ShowPhrase(source).c_str(), _TRUNCATE); slotPhraseKey_ = key; slotPhraseSource_ = source;
    }
    // Shown for phrase slots and empty ones; a selected sticker or gesture hides it.
    bool pagePhrases = false;
    for (const auto& slot : slots) if (slot.kind == ui::LayoutSlot::Kind::Phrase) pagePhrases = true;
    const bool show = slotPhraseActive_ || kind == ui::LayoutSlot::Kind::Phrase || (target >= 0 ? kind == ui::LayoutSlot::Kind::Empty : pagePhrases);
    if (!show) { probeSlotPhrase = ImVec2(-1, -1); focusSlotPhrase_ = false; return; }
    const bool editing = target < 0 || (kind == ui::LayoutSlot::Kind::Phrase && !(slotPhraseActive_ && slotPhraseNew_));
    ImGui::AlignTextToFramePadding(); ImGui::TextColored(kMutedV, editing ? T("改快捷语") : T("写快捷语")); ImGui::SameLine();
    const char* hint = target < 0 ? T("点轮盘上的快捷语格子就能改字")
        : kind == ui::LayoutSlot::Kind::Phrase ? T("写一句话") : selected >= 0 ? T("写一句话放进这一格") : T("写一句话放进轮盘的空格");
    ImGui::BeginDisabled(target < 0);
    if (focusSlotPhrase_ && target >= 0) ImGui::SetKeyboardFocusHere();
    focusSlotPhrase_ = false;
    ImGui::SetNextItemWidth(330 * ui);
    const bool changed = ImGui::InputTextWithHint("##slot_phrase", hint, slotPhrase_, chat::MaximumTextBytes + 1);
    if (ImGui::IsItemActivated()) { slotPhraseNew_ = kind != ui::LayoutSlot::Kind::Phrase; if (selected < 0) selected = target; }
    slotPhraseActive_ = ImGui::IsItemActive();
    const bool entered = ImGui::IsItemDeactivated() && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter));
    probeSlotPhrase = ImVec2((ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f, (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f);
    ImGui::EndDisabled();
    if (changed && target >= 0) {
        const std::string text = chat::Clean(slotPhrase_, std::strlen(slotPhrase_));
        if (!text.empty() && ui::EditPhraseSlot(layout, static_cast<std::size_t>(page), target, text)) { selected = target; slotPhraseSource_ = text; LayoutChanged(host, now); }
    }
    if (entered && slotPhraseNew_ && target >= 0 && slots[static_cast<std::size_t>(target)].kind == ui::LayoutSlot::Kind::Phrase) {
        const int next = NextEmpty(target);
        if (next >= 0) { selected = next; focusSlotPhrase_ = true; }
    }
    if (target >= 0 && (editing || slotPhraseActive_)) { ImGui::SameLine(); ImGui::TextColored(kMutedV, "%s", editing ? T("改完自动保存") : T("回车接着写下一格")); }
}
void Panel::Library(const Host& host, U64 now) {
    const float ui = ui_;
    ImGui::SetNextWindowPos(library_.min); ImGui::SetNextWindowSize(ImVec2(library_.max.x - library_.min.x, library_.max.y - library_.min.y));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20 * ui, 16 * ui));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.11f, 0.10f, 0.09f, 0.6f));
    ImGui::Begin("##ew_settings_library", nullptr, kFixed);
    std::vector<std::size_t> visible;
    for (std::size_t k = 0; k < stickers.size(); ++k) if (!ui::Hidden(layout, stickers[k])) visible.push_back(k);
    ImGui::PushFont(fonts_.bold, 18 * ui); ImGui::TextColored(kGoldV, T("表情（%zu）"), visible.size()); ImGui::PopFont();
    ImGui::PushTextWrapPos(0.0f); // English runs longer than the column
    ImGui::TextColored(kMutedV, T("点最后的「+」添加自己的图片，队友没有的会自动传过去。右键或左上角 × 删除。"));
    ImGui::TextColored(kMutedV, T("先点轮盘上的格子再点这里，也可以直接放入。"));
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    std::vector<int> uses(stickers.size());
    for (const auto& pg : layout.pages) for (const auto& slot : pg.slots)
        if (slot.kind == ui::LayoutSlot::Kind::Sticker) if (const auto* s = ui::FindSticker(stickers, slot.file)) ++uses[static_cast<std::size_t>(s - stickers.data())];
    const float tile = 80 * ui, gap = 10 * ui;
    const int columns = std::max(1, static_cast<int>((ImGui::GetContentRegionAvail().x + gap) / (tile + gap)));
    ImGui::BeginChild("##grid", ImVec2(0, -96 * ui));
    ImDrawList* d = ImGui::GetWindowDrawList();
    probeOwnPhrase = probeOwnPhraseClose = ImVec2(-1, -1);
    const int firstOwnPhrase = 30000 + static_cast<int>(std::size(ui::PhraseList));
    // info: the sticker behind a sticker tile (deletable); nullptr for gestures and phrases.
    // ownPhrase: a phrase the player wrote (deletable).
    auto tileItem = [&](int id, const ui::LayoutSlot& item, bool used, const char* tip, int index, const library::Info* info, bool ownPhrase) {
        if (index % columns) ImGui::SameLine(0, gap);
        ImGui::PushID(id);
        ImGui::InvisibleButton("tile", ImVec2(tile, tile));
        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax(), mid((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
        const Rect closeR{ImVec2(a.x + 3 * ui, a.y + 3 * ui), ImVec2(a.x + 27 * ui, a.y + 27 * ui)};
        const ImVec2 closeC((closeR.min.x + closeR.max.x) * 0.5f, (closeR.min.y + closeR.max.y) * 0.5f);
        const bool deletable = info || ownPhrase;
        const bool overClose = deletable && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && closeR.Contains(ImGui::GetIO().MousePos);
        auto askDelete = [&] { if (info) AskDelete(*info); else AskDeletePhrase(item.phrase); };
        if (index == 0 && info) { probeTile = mid; probeTileClose = closeC; }
        if (id == 10000) probeGesture = mid;
        if (id == 30008) probePhrase = mid;
        if (id == firstOwnPhrase) { probeOwnPhrase = mid; probeOwnPhraseClose = closeC; }
        const bool hovered = ImGui::IsItemHovered() || ImGui::IsItemFocused();
        d->AddRectFilled(a, b, hovered ? IM_COL32(70, 58, 38, 255) : IM_COL32(38, 35, 31, 255), 10 * ui);
        d->AddRect(a, b, used ? IM_COL32(222, 184, 112, 150) : IM_COL32(222, 184, 112, 40), 10 * ui, 0, 1.3f * ui);
        if (item.kind == ui::LayoutSlot::Kind::Phrase) {
            // Phrase tiles: a small bubble on top, the words below (two lines at most).
            ui::DrawPhraseIcon(d, ImVec2(mid.x, a.y + tile * 0.24f), tile * 0.3f, kGold);
            const float fs = ImGui::GetFontSize() * 0.9f;
            const auto lines = ui::BalancedWrap(ImGui::GetFont(), fs, ui::ShowPhrase(item.phrase), tile - 10 * ui, 2);
            float y = a.y + tile * 0.48f + (lines.size() == 1 ? fs * 0.5f : 0);
            for (const auto& line : lines) {
                const ImVec2 ts = ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0, line.c_str());
                d->AddText(ImGui::GetFont(), fs, ImVec2(mid.x - ts.x * 0.5f, y), kText, line.c_str()); y += fs * 1.15f;
            }
        } else DrawSlotItem(host, d, item, ImVec2(mid.x, mid.y - (item.kind == ui::LayoutSlot::Kind::Gesture ? 8 * ui : 0)), tile * 0.78f, now, 1);
        if (item.kind == ui::LayoutSlot::Kind::Gesture) {
            // Long gesture names (English) shrink to the tile width.
            const char* name = ui::GestureLabel(item.gesture); ImVec2 ts = ImGui::CalcTextSize(name);
            const float fs = ImGui::GetFontSize() * std::min(1.0f, (tile - 6 * ui) / std::max(1.0f, ts.x));
            ts = ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0, name);
            d->AddText(ImGui::GetFont(), fs, ImVec2(mid.x - ts.x * 0.5f, b.y - ts.y - 4 * ui), kText, name);
        }
        if (used) d->AddCircleFilled(ImVec2(b.x - 9 * ui, a.y + 9 * ui), 5 * ui, kGold);
        if (deletable && hovered && !drag_.moved) {
            d->AddCircleFilled(closeC, 10 * ui, overClose ? IM_COL32(196, 72, 52, 255) : IM_COL32(20, 18, 16, 235));
            d->AddCircle(closeC, 10 * ui, IM_COL32(222, 184, 112, overClose ? 220 : 150), 0, 1.2f * ui);
            const float k = 4 * ui;
            d->AddLine(ImVec2(closeC.x - k, closeC.y - k), ImVec2(closeC.x + k, closeC.y + k), kText, 1.8f * ui);
            d->AddLine(ImVec2(closeC.x - k, closeC.y + k), ImVec2(closeC.x + k, closeC.y - k), kText, 1.8f * ui);
        }
        if (ImGui::IsItemActivated()) {
            drag_ = {}; deleteArmed_ = overClose;
            if (!overClose) { drag_.active = ImGui::IsMouseDown(ImGuiMouseButton_Left); drag_.item = item; drag_.start = ImGui::GetIO().MousePos; }
        }
        if (ImGui::IsItemDeactivated()) {
            if (deleteArmed_) { deleteArmed_ = false; if (overClose) askDelete(); }
            else if (!drag_.moved) PlaceItem(host, item, now);
        }
        if (deletable && ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) askDelete();
        if (deletable && ImGui::IsItemFocused() && (padPressed_ & config::pad::Y)) askDelete();
        if (ImGui::IsItemHovered() && tip && *tip)
            ImGui::SetTooltip("%s", !overClose ? tip : !info ? T("删除这句快捷语") : info->origin == library::Origin::Builtin ? T("隐藏这个内置表情") : T("删除这个表情"));
        ImGui::PopID();
    };
    for (std::size_t v = 0; v < visible.size(); ++v) {
        const std::size_t k = visible[v];
        ui::LayoutSlot item; item.kind = ui::LayoutSlot::Kind::Sticker; item.file = stickers[k].file;
        const std::string tip = ui::Narrow(stickers[k].file) + (stickers[k].origin == library::Origin::Custom ? T("（自定义）") : T("（内置）")) + (uses[k] ? T(" · 已在轮盘上") : "");
        tileItem(static_cast<int>(k), item, uses[k] > 0, tip.c_str(), static_cast<int>(v), &stickers[k], false);
    }
    // "+" at the end: pick image files or open the custom folder.
    {
        if (visible.size() % static_cast<std::size_t>(columns)) ImGui::SameLine(0, gap);
        const bool clicked = ImGui::InvisibleButton("##add", ImVec2(tile, tile));
        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax(), mid((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
        probeAdd = mid;
        const bool hovered = ImGui::IsItemHovered() || ImGui::IsItemFocused();
        d->AddRectFilled(a, b, hovered ? IM_COL32(70, 58, 38, 255) : IM_COL32(30, 28, 25, 255), 10 * ui);
        d->AddRect(a, b, IM_COL32(222, 184, 112, hovered ? 200 : 110), 10 * ui, 0, 1.3f * ui);
        const float arm = tile * 0.17f, y = mid.y - 8 * ui;
        d->AddLine(ImVec2(mid.x - arm, y), ImVec2(mid.x + arm, y), kGold, 3 * ui);
        d->AddLine(ImVec2(mid.x, y - arm), ImVec2(mid.x, y + arm), kGold, 3 * ui);
        const char* label = T("添加"); const ImVec2 ts = ImGui::CalcTextSize(label);
        d->AddText(ImVec2(mid.x - ts.x * 0.5f, b.y - ts.y - 4 * ui), kText, label);
        if (clicked) ImGui::OpenPopup("##add_menu");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(T("添加自己的表情（GIF/PNG/JPG/WebP，单个不超过 4 MB）"));
        if (ImGui::BeginPopup("##add_menu")) {
            if (ImGui::Selectable(T("选择图片…")) && host.pickImages) { host.pickImages(); Status(TK("正在打开选择窗口…"), now); }
            if (ImGui::Selectable(T("打开自定义表情文件夹")) && host.openCustomFolder) host.openCustomFolder();
            ImGui::EndPopup();
        }
    }
    ImGui::Spacing(); ImGui::Spacing();
    const float gestureY = ImGui::GetCursorPosY();
    ImGui::PushFont(fonts_.bold, 18 * ui); ImGui::TextColored(kGoldV, T("人物动作")); ImGui::PopFont();
    for (int g = 0; g < static_cast<int>(std::size(ui::GestureList)); ++g) {
        ui::LayoutSlot item; item.kind = ui::LayoutSlot::Kind::Gesture; item.gesture = ui::GestureList[g];
        bool used = false;
        for (const auto& pg : layout.pages) for (const auto& slot : pg.slots) if (slot.kind == item.kind && slot.gesture == item.gesture) used = true;
        tileItem(10000 + g, item, used, nullptr, g, nullptr, false);
    }
    // Quick phrases: chat lines sent to the party from the wheel.
    ImGui::Spacing(); ImGui::Spacing();
    const float phraseY = ImGui::GetCursorPosY();
    ImGui::PushFont(fonts_.bold, 18 * ui); ImGui::TextColored(kGoldV, T("快捷语")); ImGui::PopFont();
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(kMutedV, T("选中就发给队伍：队友头顶冒出这句话，左侧聊天栏也会留下。"));
    ImGui::TextColored(kMutedV, T("「自己写」加自己的话；改字就在轮盘上点那一格，在轮盘上方的框里改。"));
    ImGui::PopTextWrapPos();
    {
        // Presets, then the player's own (deletable), then any other words on the wheel.
        std::vector<std::string> phrases(std::begin(ui::PhraseList), std::end(ui::PhraseList));
        for (const auto& p : layout.phrases) if (std::find(phrases.begin(), phrases.end(), p) == phrases.end()) phrases.push_back(p);
        for (const auto& pg : layout.pages) for (const auto& slot : pg.slots)
            if (slot.kind == ui::LayoutSlot::Kind::Phrase && std::find(phrases.begin(), phrases.end(), slot.phrase) == phrases.end()) phrases.push_back(slot.phrase);
        for (std::size_t k = 0; k < phrases.size(); ++k) {
            const ui::LayoutSlot item = ui::PhraseSlot(phrases[k].c_str());
            const bool used = ui::PhraseUsed(layout, item.phrase), own = k >= std::size(ui::PhraseList);
            const std::string tip = own ? std::string(used ? T("自己写的 · 已在轮盘上") : T("自己写的")) : std::string();
            tileItem(30000 + static_cast<int>(k), item, used, tip.c_str(), static_cast<int>(k), nullptr, own);
        }
        // "+": the player's own phrase.
        if (phrases.size() % static_cast<std::size_t>(columns)) ImGui::SameLine(0, gap);
        const bool clicked = ImGui::InvisibleButton("##add_phrase", ImVec2(tile, tile));
        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax(), mid((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
        probePhraseAdd = mid;
        const bool hovered = ImGui::IsItemHovered() || ImGui::IsItemFocused();
        d->AddRectFilled(a, b, hovered ? IM_COL32(70, 58, 38, 255) : IM_COL32(30, 28, 25, 255), 10 * ui);
        d->AddRect(a, b, IM_COL32(222, 184, 112, hovered ? 200 : 110), 10 * ui, 0, 1.3f * ui);
        const float arm = tile * 0.17f, y = mid.y - 8 * ui;
        d->AddLine(ImVec2(mid.x - arm, y), ImVec2(mid.x + arm, y), kGold, 3 * ui);
        d->AddLine(ImVec2(mid.x, y - arm), ImVec2(mid.x, y + arm), kGold, 3 * ui);
        const char* label = T("自己写"); ImVec2 ts = ImGui::CalcTextSize(label);
        const float fs = ImGui::GetFontSize() * std::min(1.0f, (tile - 6 * ui) / std::max(1.0f, ts.x));
        ts = ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0, label);
        d->AddText(ImGui::GetFont(), fs, ImVec2(mid.x - ts.x * 0.5f, b.y - ts.y - 4 * ui), kText, label);
        if (clicked) { phraseBuffer_[0] = 0; ImGui::OpenPopup("##phrase_menu"); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(T("写一句自己的快捷语（最多 50 个字）"));
        if (ImGui::BeginPopup("##phrase_menu")) {
            ImGui::TextColored(kGoldV, T("自己的快捷语（最多 50 个字）"));
            ImGui::TextColored(kMutedV, T("游戏里打不了中文时，可以在别处打好复制，再按 Ctrl+V 粘贴。"));
            if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
            ImGui::SetNextItemWidth(300 * ui);
            const bool enter = ImGui::InputText("##phrase", phraseBuffer_, chat::MaximumTextBytes + 1, ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::SameLine();
            if (ImGui::Button(T("放进轮盘")) || enter) {
                const std::string text = chat::Clean(phraseBuffer_, std::strlen(phraseBuffer_));
                if (text.empty()) {}
                else if (!ui::KeepOwnPhrase(layout, text)) Status(TK("自己写的快捷语最多 48 句，先删掉几句"), now);
                else {
                    // Kept in the list either way; a full page only skips the placing.
                    if (selected >= 0 || NextEmpty(-1) >= 0) PlaceItem(host, ui::PhraseSlot(text.c_str()), now);
                    else { LayoutChanged(host, now); Status(TK("已存进快捷语列表；这一页满了，先在轮盘上点一个格子再点它"), now); }
                    phraseBuffer_[0] = 0; ImGui::CloseCurrentPopup();
                }
            }
            ImGui::EndPopup();
        }
    }
    // Stickers teammates sent: a click keeps a copy in the custom folder and places it.
    if (!received.empty()) {
        ImGui::Spacing(); ImGui::Spacing();
        ImGui::PushFont(fonts_.bold, 18 * ui); ImGui::TextColored(kGoldV, T("队友发来的（%zu）"), received.size()); ImGui::PopFont();
        ImGui::TextColored(kMutedV, T("点一下就存进自己的表情并放进轮盘。"));
        const std::vector<library::Info> list = received; // keeping one refreshes the member
        for (std::size_t k = 0; k < list.size(); ++k) {
            if (k % static_cast<std::size_t>(columns)) ImGui::SameLine(0, gap);
            ImGui::PushID(20000 + static_cast<int>(k));
            const bool clicked = ImGui::InvisibleButton("received", ImVec2(tile, tile));
            const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax(), mid((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
            if (k == 0) probeReceived = mid;
            const bool hovered = ImGui::IsItemHovered() || ImGui::IsItemFocused();
            d->AddRectFilled(a, b, hovered ? IM_COL32(70, 58, 38, 255) : IM_COL32(38, 35, 31, 255), 10 * ui);
            d->AddRect(a, b, IM_COL32(150, 190, 222, hovered ? 170 : 60), 10 * ui, 0, 1.3f * ui);
            ui::DrawSticker(d, Lookup(host, list[k].hash), mid, tile * 0.78f, 1, now, tile * 0.06f);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(T("存进自己的表情并放进轮盘"));
            if (clicked) {
                std::string failure;
                const std::wstring name = library::KeepReceived(list[k].hash, failure);
                if (!name.empty()) {
                    RefreshLibrary();
                    ui::LayoutSlot item; item.kind = ui::LayoutSlot::Kind::Sticker; item.file = name;
                    PlaceItem(host, item, now);
                    if (failure.empty()) Status(TK("已存进自己的表情"), now);
                } else Status((T("保存失败：") + failure).c_str(), now, true);
            }
            ImGui::PopID();
        }
    }
    // The library follows the page: a phrase page shows the phrase section, a gesture page the gestures.
    if (libraryPage_ != page && !drag_.active) {
        libraryPage_ = page;
        int stickersOn = 0, gesturesOn = 0, phrasesOn = 0;
        for (const auto& slot : layout.pages[static_cast<std::size_t>(page)].slots) {
            if (slot.kind == ui::LayoutSlot::Kind::Sticker) ++stickersOn;
            else if (slot.kind == ui::LayoutSlot::Kind::Gesture) ++gesturesOn;
            else if (slot.kind == ui::LayoutSlot::Kind::Phrase) ++phrasesOn;
        }
        if (stickersOn) ImGui::SetScrollY(0);
        else if (phrasesOn) ImGui::SetScrollY(phraseY - 4 * ui);
        else if (gesturesOn) ImGui::SetScrollY(gestureY - 4 * ui);
    }
    ImGui::EndChild();
    ImGui::Separator();
    bool append = layout.appendUnplaced;
    if (ImGui::Checkbox(T("没放进轮盘的表情（包括以后新加的）自动排到最后"), &append)) { layout.appendUnplaced = append; LayoutChanged(host, now); }
    if (ImGui::Button(T("恢复默认布局"))) {
        std::vector<std::string> own = std::move(layout.phrases);
        layout = ui::DefaultLayout(stickers); page = 0; selected = -1;
        if (!own.empty()) { layout.phrases = std::move(own); LayoutChanged(host, now); Status(TK("已恢复默认布局（自己写的快捷语还在）"), now); } // the list lives in the file
        else {
            if (host.canSave) { DeleteFileW(layoutPath_.c_str()); result_.layoutSaved = true; Status(TK("已恢复默认布局"), now); }
            RebuildPages();
        }
    }
    if (!layout.hidden.empty()) {
        ImGui::SameLine();
        const std::string label = T("显示隐藏的内置表情（") + std::to_string(layout.hidden.size()) + "）";
        if (ImGui::Button(label.c_str())) { layout.hidden.clear(); LayoutChanged(host, now); Status(TK("隐藏的内置表情已恢复"), now); }
    }
    ImGui::SameLine();
    ImGui::TextColored(kMutedV, T("金色圆点 = 已经在轮盘上"));
    DeletePopup(host, now);
    ImGui::End(); ImGui::PopStyleColor(); ImGui::PopStyleVar();
}

// ---- 按键与手柄 --------------------------------------------------------------------
void Panel::StartRecording(const Host& host, Recording r) {
    recording = r; recModifierAlone_ = 0; padUnion_ = 0; padOrder_.clear();
    for (int vk = 0; vk < 256; ++vk) keyPrev_[vk] = host.keyDown && host.keyDown(vk);
}
void Panel::PollRecording(const Host& host, U64 now, const PadInput&) {
    if (recording == Recording::None) return;
    if (recording == Recording::Pad) {
        const std::uint32_t all = padEff_;
        for (const pad::Name* n = pad::Names(); n->bit; ++n)
            if ((all & n->bit) && !(padUnion_ & n->bit) && padOrder_.size() < 2) padOrder_.push_back(n->bit);
        padUnion_ |= all;
        if (!all && !padOrder_.empty()) {
            config::PadCombo c = settings.padWheel;
            if (padOrder_.size() == 1) { c.modifier = 0; c.trigger = padOrder_[0]; } else { c.modifier = padOrder_[0]; c.trigger = padOrder_[1]; }
            settings.padWheel = c; recording = Recording::None; SettingsChanged(host, now);
        }
        if (host.keyDown && host.keyDown(VK_ESCAPE)) recording = Recording::None;
        return;
    }
    if (!host.keyDown) { recording = Recording::None; return; }
    bool down[256]{};
    for (int vk = 3; vk < 256; ++vk) {
        if (vk >= VK_LSHIFT && vk <= VK_RMENU) continue; // generic Shift/Ctrl/Alt are used instead
        down[vk] = host.keyDown(vk);
    }
    auto finish = [&](int modifier, int key) {
        if (recording == Recording::WheelKey) settings.wheel = {modifier, key};
        else if (recording == Recording::PrevKey) settings.prevPageKey = key;
        else if (recording == Recording::NextKey) settings.nextPageKey = key;
        recording = Recording::None; SettingsChanged(host, now);
    };
    for (int vk = 3; vk < 256 && recording != Recording::None; ++vk) {
        const bool pressed = down[vk] && !keyPrev_[vk], released = !down[vk] && keyPrev_[vk];
        if (pressed && vk == VK_ESCAPE) { recording = Recording::None; escPrev_ = true; break; }
        if (pressed && config::IsModifierKey(vk)) { if (!recModifierAlone_) recModifierAlone_ = vk; continue; }
        if (pressed) {
            int modifier = 0;
            if (recording == Recording::WheelKey) for (int m : {VK_CONTROL, VK_SHIFT, VK_MENU}) if (down[m]) { modifier = m; break; }
            finish(modifier, vk);
        } else if (released && vk == recModifierAlone_) finish(0, vk); // a modifier pressed alone
    }
    for (int vk = 0; vk < 256; ++vk) keyPrev_[vk] = down[vk];
}
void Panel::BindingRow(const char* label, const std::string& value, Recording r, const char* hint, const Host& host) {
    const float ui = ui_;
    ImGui::PushID(label);
    ImGui::AlignTextToFramePadding(); ImGui::Text("%s", label); ImGui::SameLine(190 * ui);
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.15f, 0.13f, 1));
    ImGui::PushFont(fonts_.bold, 17 * ui);
    ImGui::Button(recording == r ? T("请按键…") : value.c_str(), ImVec2(220 * ui, 0));
    ImGui::PopFont(); ImGui::PopStyleColor(); ImGui::SameLine();
    if (recording == r) { if (ImGui::Button(T("取消"))) recording = Recording::None; }
    else if (ImGui::Button(T("修改"))) StartRecording(host, r);
    if (hint && *hint) { ImGui::SameLine(); ImGui::TextColored(kMutedV, "%s", hint); }
    ImGui::PopID();
}
void Panel::BindingsTab(const Host& host, U64 now, const PadInput& pad) {
    PollRecording(host, now, pad);
    const float ui = ui_, width = std::min(panel_.max.x - panel_.min.x - 60 * ui, 980 * ui);
    const float x = (panel_.min.x + panel_.max.x - width) * 0.5f;
    strip_ = library_ = {};
    ImGui::SetNextWindowPos(ImVec2(x, header_.max.y + 10 * ui)); ImGui::SetNextWindowSize(ImVec2(width, panel_.max.y - header_.max.y - 20 * ui));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(26 * ui, 18 * ui)); ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10 * ui, 10 * ui));
    ImGui::Begin("##ew_settings_bindings", nullptr, kFixed & ~ImGuiWindowFlags_NoScrollbar & ~ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PushFont(fonts_.bold, 19 * ui); ImGui::TextColored(kGoldV, T("键盘与鼠标")); ImGui::PopFont();
    BindingRow(T("打开轮盘（按住）"), config::ComboName(settings.wheel), Recording::WheelKey, recording == Recording::WheelKey ? T("可以按组合键，例如 Ctrl + T；也可以用鼠标侧键。Esc 取消") : "", host);
    BindingRow(T("上一页"), config::KeyName(settings.prevPageKey), Recording::PrevKey, recording == Recording::PrevKey ? T("Esc 取消") : "", host);
    BindingRow(T("下一页"), config::KeyName(settings.nextPageKey), Recording::NextKey, recording == Recording::NextKey ? T("Esc 取消") : "", host);
    const int k = settings.wheel.key;
    if (k == 'W' || k == 'A' || k == 'S' || k == 'D' || k == VK_SPACE || k == 'E' || k == 'Q' || k == 'R' || k == 'F' || k == VK_SHIFT || k == VK_CONTROL)
        ImGui::TextColored(kWarnV, T("注意：%s 在游戏里也有用。设为轮盘键后，游戏里按它只会打开轮盘。"), config::KeyName(k).c_str());
    if (settings.prevPageKey == settings.wheel.key || settings.nextPageKey == settings.wheel.key)
        ImGui::TextColored(kWarnV, T("翻页键不能和打开轮盘的键相同。"));
    ImGui::TextColored(kMutedV, T("轮盘打开时：移动鼠标选择，松开按键发送；左键立即发送，右键或 Esc 取消；滚轮也能翻页。"));
    float sensitivity = settings.sensitivity;
    ImGui::SetNextItemWidth(300 * ui);
    if (ImGui::SliderFloat(T("鼠标选择灵敏度"), &sensitivity, 0.3f, 3.0f, "%.1f")) settings.sensitivity = sensitivity;
    if (ImGui::IsItemDeactivatedAfterEdit()) SettingsChanged(host, now);

    ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();
    ImGui::PushFont(fonts_.bold, 19 * ui); ImGui::TextColored(kGoldV, T("手柄")); ImGui::PopFont();
    if (ImGui::Checkbox(T("启用手柄"), &settings.gamepad)) SettingsChanged(host, now);
    ImGui::BeginDisabled(!settings.gamepad);
    {
        ImGui::PushID("pad");
        ImGui::AlignTextToFramePadding(); ImGui::Text(T("打开轮盘（按住）")); ImGui::SameLine(190 * ui);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.15f, 0.13f, 1)); ImGui::PushFont(fonts_.bold, 17 * ui);
        const std::string current = recording == Recording::Pad ? (padOrder_.empty() ? std::string(T("请按手柄…")) : PadBitsName(padUnion_)) : config::PadComboName(settings.padWheel);
        ImGui::Button(current.c_str(), ImVec2(220 * ui, 0));
        ImGui::PopFont(); ImGui::PopStyleColor(); ImGui::SameLine();
        if (recording == Recording::Pad) { if (ImGui::Button(T("取消"))) recording = Recording::None; ImGui::SameLine(); ImGui::TextColored(kMutedV, T("按下 1～2 个键再松开（先按的是组合键的第一个键）")); }
        else if (ImGui::Button(T("录制"))) StartRecording(host, Recording::Pad);
        ImGui::PopID();
    }
    if (!settings.padWheel.modifier) {
        float hold = settings.padWheel.holdMs / 1000.0f;
        ImGui::SetNextItemWidth(300 * ui);
        if (ImGui::SliderFloat(T("按住多久打开"), &hold, 0.15f, 0.8f, T("%.2f 秒"))) settings.padWheel.holdMs = static_cast<std::uint32_t>(hold * 1000.0f + 0.5f);
        if (ImGui::IsItemDeactivatedAfterEdit()) SettingsChanged(host, now);
        ImGui::TextColored(kMutedV, T("短按 %s 仍是游戏原本的功能，按住才打开轮盘。"), config::PadComboName(settings.padWheel).c_str());
    } else {
        ImGui::TextColored(kMutedV, T("先按住 %s，再按 %s 打开轮盘；%s 单独按住太久会交还给游戏。"), pad::Label(settings.padWheel.modifier), pad::Label(settings.padWheel.trigger), pad::Label(settings.padWheel.modifier));
    }
    ImGui::TextColored(kMutedV, T("轮盘打开时：右摇杆选择，LB/RB 或十字键左右翻页，A 立即发送，B 取消，松开按键发送。"));
    ImGui::TextColored(kMutedV, T("支持 Xbox 手柄；PS 手柄需在 Steam 里开启手柄映射。"));
    ImGui::EndDisabled();
    if (pad.connected) ImGui::TextColored(kGoldV, T("已检测到手柄 %d 个 · 正在按：%s"), pad.connected, PadBitsName(pad.buttons).c_str());
    else ImGui::TextColored(kMutedV, T("未检测到手柄（插上后这里会显示）"));

    ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();
    ImGui::PushFont(fonts_.bold, 19 * ui); ImGui::TextColored(kGoldV, T("显示")); ImGui::PopFont();
    float seconds = settings.durationMs / 1000.0f;
    ImGui::SetNextItemWidth(300 * ui);
    if (ImGui::SliderFloat(T("表情显示时间"), &seconds, 1.0f, 8.0f, T("%.1f 秒"))) settings.durationMs = static_cast<std::uint32_t>(seconds * 10.0f + 0.5f) * 100;
    if (ImGui::IsItemDeactivatedAfterEdit()) SettingsChanged(host, now);
    if (host.modEmotes && ImGui::Checkbox(T("MOD 自动表情"), &settings.modEmotes)) SettingsChanged(host, now);
    ImGui::Spacing();
    ImGui::TextColored(kMutedV, T("改动立即保存并生效。"));
    ImGui::End(); ImGui::PopStyleVar(2);
}

// ---- 屏蔽队友 --------------------------------------------------------------------
// One person: name, then two switches. Returns true when something changed (saved at once).
bool Panel::MuteRow(const Host& host, U64 id, const std::string& name, bool here, U64 now, bool first) {
    const float ui = ui_;
    std::uint8_t flags = 0; std::string known;
    for (const auto& e : mutes) if (e.id == id) { flags = e.flags; known = e.name; }
    const std::string shown = !name.empty() ? name : !known.empty() ? known : std::string(T("没有名字"));
    ImGui::PushID(static_cast<int>(id ^ (id >> 32)));
    ImGui::AlignTextToFramePadding();
    ImGui::PushFont(fonts_.bold, 18 * ui); ImGui::TextColored(flags ? kWarnV : ImVec4(0.93f, 0.90f, 0.84f, 1), "%s", shown.c_str()); ImGui::PopFont();
    if (!here && mute::SteamPerson(id)) { ImGui::SameLine(); ImGui::TextColored(kMutedV, "Steam %llu", static_cast<unsigned long long>(id)); }
    bool chat = (flags & mute::Chat) != 0, emote = (flags & mute::Emote) != 0;
    ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 16 * ui, 420 * ui));
    const bool c1 = ImGui::Checkbox(T("屏蔽发言"), &chat);
    if (first) probeMuteChat = ImVec2(ImGui::GetItemRectMin().x + 10 * ui, (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f);
    ImGui::SameLine(0, 28 * ui);
    const bool c2 = ImGui::Checkbox(T("屏蔽表情"), &emote);
    if (first) probeMuteEmote = ImVec2(ImGui::GetItemRectMin().x + 10 * ui, (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f);
    ImGui::PopID();
    if (!c1 && !c2) return false;
    const std::uint8_t next = static_cast<std::uint8_t>((chat ? mute::Chat : 0) | (emote ? mute::Emote : 0));
    mutes = mute::With(mutes, id, next, !name.empty() ? name : known);
    mute::Replace(mutes);
    result_.mutesChanged = true;
    if (!host.canSave) return true;
    const bool real = mute::SteamPerson(id);
    if (!real) Status(next ? TK("已屏蔽（预览里的模拟队友不写进文件）") : TK("已解除"), now);
    else if (mute::Save(host.root + L"\\" + mute::FileName, mutes)) Status(next ? TK("已屏蔽") : TK("已解除"), now);
    else Status(TK("保存失败：文件夹没有写入权限"), now);
    return true;
}
void Panel::MutesTab(const Host& host, U64 now) {
    const float ui = ui_, width = std::min(panel_.max.x - panel_.min.x - 60 * ui, 980 * ui);
    const float x = (panel_.min.x + panel_.max.x - width) * 0.5f;
    strip_ = library_ = {};
    probeMuteChat = probeMuteEmote = ImVec2(-1, -1);
    ImGui::SetNextWindowPos(ImVec2(x, header_.max.y + 10 * ui)); ImGui::SetNextWindowSize(ImVec2(width, panel_.max.y - header_.max.y - 20 * ui));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(26 * ui, 18 * ui)); ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10 * ui, 12 * ui));
    ImGui::Begin("##ew_settings_mutes", nullptr, kFixed & ~ImGuiWindowFlags_NoScrollbar & ~ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PushFont(fonts_.bold, 19 * ui); ImGui::TextColored(kGoldV, T("这局的队友")); ImGui::PopFont();
    bool first = true;
    for (const auto& m : host.party) { (void)MuteRow(host, m.id, m.name, true, now, first); first = false; }
    if (host.party.empty()) ImGui::TextColored(kMutedV, T("现在没有队友。联机进了队伍，队友会列在这里。"));
    // People muted before who are not in this party: they stay muted until switched off here.
    std::vector<mute::Entry> away;
    for (const auto& e : mutes) {
        const bool present = std::any_of(host.party.begin(), host.party.end(), [&](const PartyMember& m) { return m.id == e.id; });
        if (!present) away.push_back(e);
    }
    if (!away.empty()) {
        ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();
        ImGui::PushFont(fonts_.bold, 19 * ui); ImGui::TextColored(kGoldV, T("以前屏蔽的")); ImGui::PopFont();
        for (const auto& e : away) { (void)MuteRow(host, e.id, e.name, false, now, first); first = false; }
    }
    ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();
    // Wrapped: the English lines are longer than the panel.
    ImGui::PushStyleColor(ImGuiCol_Text, kMutedV);
    ImGui::TextWrapped("%s", T("屏蔽发言：不再显示他打的字和快捷语（头顶气泡和左下聊天栏都不显示）。"));
    ImGui::TextWrapped("%s", T("屏蔽表情：不再显示他的表情包和动作气泡，也不再下载他的表情。人物动作是游戏自己同步的，照样会做。"));
    ImGui::TextWrapped("%s", T("只在你这台电脑上生效，对方不会知道；屏蔽一直有效，换房间、重开游戏都还在。"));
    ImGui::TextWrapped(T("名单存在表情轮盘目录的「%s」。"), ui::Narrow(mute::FileName).c_str());
    ImGui::PopStyleColor();
    ImGui::End(); ImGui::PopStyleVar(2);
}
}
