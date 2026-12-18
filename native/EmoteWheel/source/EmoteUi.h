#pragma once
#include "EmoteI18n.h"
#include "EmoteWheelInput.h"
#include "imgui.h"
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// All emote visuals (wheel, popups, toast, diagnostics). Shared verbatim by the
// game overlay and the standalone preview so the preview is the real UI.
namespace ew::ui {
using U64 = std::uint64_t;
using Hash = std::array<std::uint8_t, 32>;
struct Texture {
    ImTextureID id = 0; unsigned cols = 1, frames = 1, width = 0, height = 0;
    float cellU = 1, cellV = 1, padU = 0, padV = 0; const std::uint32_t* delays = nullptr; std::uint32_t totalMs = 0;
};
enum class StickerState { Missing, Loading, Ready, Failed };
struct StickerRef { StickerState state = StickerState::Missing; Texture texture{}; float progress = 0; };
using StickerLookup = std::function<StickerRef(const Hash&)>;
struct WheelItem { bool used = false, sticker = false; Hash hash{}; int gesture = -1; std::string label, phrase; }; // phrase: quick chat text
struct WheelPage { std::string title; bool settings = false; std::array<WheelItem, input::Slots> items{}; unsigned Mask() const noexcept { unsigned m = 0; for (int i = 0; i < input::Slots; ++i) if (items[i].used) m |= 1u << i; return m; } };
struct Member {
    U64 id = 0; bool local = false; std::string name;
    bool headVisible = false; float headX = 0, headY = 0, distance = 0;
    int hudSlot = -1; // teammate order in the native top-left party list
};
struct Popup {
    U64 memberId = 0, serial = 0; int gesture = -1; bool hasSticker = false; Hash sticker{};
    U64 receivedAtMs = 0, expiresAtMs = 0; bool remote = false;
    std::string text; // chat line (quick phrase or typed); shown instead of a sticker or gesture
};
// Quick phrases (sent to the party as chat text), slot 1 at the top, clockwise.
constexpr const char* PhrasePage[input::Slots] = {TK("跟我来"), TK("这边有好东西"), TK("准备好了"), TK("谢谢"), TK("等等我"), TK("先撤"), TK("快来救我"), TK("我来救你")};
// The settings panel's phrase list: the default page plus a few more.
constexpr const char* PhraseList[] = {TK("跟我来"), TK("这边有好东西"), TK("准备好了"), TK("谢谢"), TK("等等我"), TK("先撤"), TK("快来救我"), TK("我来救你"),
                                      TK("打 Boss 吧"), TK("去下一个点"), TK("小心"), TK("好的"), TK("收到"), TK("辛苦了")};
// Preset phrases are saved and sent as their Chinese text; each side shows them in its own UI language
// (a translated row coming from another UI shows as the viewer's row). Other text is shown as typed.
inline std::string ShowPhrase(const std::string& text) {
    for (const char* p : PhraseList) {
        const nri::Entry* e = nri::Find(p, kEmoteEnglish);
        const auto is = [&](const char* row) { return row != nullptr && text == row; };
        if (text == p || (e != nullptr && (is(e->en) || is(e->tw) || is(e->ja)))) return T(p);
    }
    return text;
}
// One line of the party chat log (oldest first in Frame::chat).
struct ChatLine { U64 serial = 0, atMs = 0, memberId = 0; std::string name, text; bool local = false, system = false; unsigned missed = 0; };
constexpr U64 ChatLineMs = 12000;   // a line stays in the log this long when the wheel and the box are closed
constexpr std::size_t ChatLogLines = 8;
// How long a chat bubble stays: longer lines get more time.
inline U64 ChatBubbleMs(std::size_t codepoints, U64 minimum) noexcept { const U64 v = 2600 + 110 * static_cast<U64>(codepoints); return v < minimum ? minimum : v > 8000 ? 8000 : v; }
// Anchor of each teammate row in the native top-left party list: right end
// of the row (cards open to its right). Fractions of screen height.
struct HudLayout { float x = 0.35f, y = 0.165f, spacing = 0.052f; };
struct Frame {
    U64 nowMs = 0; ImVec2 display{1920, 1080}; float scale = 1;
    const input::WheelState* wheel = nullptr; const std::vector<WheelPage>* pages = nullptr;
    const std::vector<Member>* members = nullptr; const std::vector<Popup>* popups = nullptr;
    StickerLookup lookup; HudLayout hud{};
    float cooldown = 0;      // 0..1 remaining send cooldown
    bool showHudMarkers = false;
    // Wheel placement and hints. The owner names its own bindings.
    ImVec2 wheelCenter{-1, -1};          // negative: screen centre
    bool editor = false;                 // settings tool: no backdrop, tabs or hints
    const char* selectHint = T("移动鼠标选择");
    const char* pageHint = T("Q / E 或滚轮 翻页");
    const char* actionHint = T("松开发送 · 左键立即发送 · 右键/Esc 取消");
    const char* settingsHint = T("左键 打开表情轮盘设置 · 松开关闭");
    const std::vector<ChatLine>* chat = nullptr;
    bool chatExpanded = false;           // wheel or typing box open: the log shows its recent lines
    // 指着屏蔽: while the typing box is open the owner shows the pointer. A teammate's
    // line in the log or his bubble lights up under it; a click opens 屏蔽发言 / 屏蔽表情 for him (Renderer::TakeMuteChange).
    bool pointing = false;
    ImVec2 pointer{-1, -1};
    bool click = false;                               // a mouse button went down this frame
    std::uint8_t (*muted)(U64 memberId) = nullptr;    // what is hidden for him now (MuteChat | MuteEmote)
};
constexpr std::uint8_t MuteChat = 1, MuteEmote = 2;   // = mute::Chat, mute::Emote
// A choice in the pointer menu: hide these for him from now on (0: nothing). The owner saves it.
struct MuteChange { U64 memberId = 0; std::string name; std::uint8_t flags = 0; };
constexpr float WheelInnerRadius = 96.0f, WheelOuterRadius = 236.0f; // at scale 1
struct Fonts { ImFont* regular = nullptr; ImFont* bold = nullptr; ImFont* serif = nullptr; };
// 「联机大厅」 entry on the native 出击 screen (EmoteSortie.h): an icon in the free slot of the tab
// bar, right of 匹配设定, placed in the game's 1920x1080 UI space (shortest side fits, centred).
// Hover shows the name and the key above it, as the native bar names its current tab.
struct SortieEntryLook {
    float appear = 1;          // 0..1 fade with the screen
    float hover = 0;           // 0..1
    const char* label = "";    // 联机大厅
    const char* key = "";      // the lobby key's name (F3)
};
// nativeSlot: the gfx slot (EmoteSortie.h native), whose icon box is (408,150)-(482,224), centre x 445.
bool SortieEntryHit(ImVec2 display, ImVec2 point, bool nativeSlot = false) noexcept;
// The name in fonts.serif (fallback regular); the key too when it is plain ASCII, else fonts.regular.
void DrawSortieEntry(ImDrawList* draw, ImVec2 display, const Fonts& fonts, const SortieEntryLook& look);
// Gesture names (GestureParam rows offered by NR's menu). GestureName is also the 轮盘布局.txt grammar;
// GestureLabel is the name shown on screen.
const char* GestureName(int gesture) noexcept;
inline const char* GestureLabel(int gesture) noexcept { return T(GestureName(gesture)); }
class Renderer {
public:
    void SetFonts(const Fonts& fonts) noexcept { fonts_ = fonts; }
    void Draw(ImDrawList* draw, const Frame& frame);
    // Feedback hooks driven by the owner.
    void NotifySent(int page, int slot, U64 nowMs) noexcept { sentPage_ = page; sentSlot_ = slot; sentAt_ = nowMs; }
    void Toast(const char* text, U64 nowMs, bool warning = false);
    // False once nothing is animating: the owner may skip whole frames.
    bool Active(U64 nowMs) const noexcept {
        return wasOpen_ || (closedAt_ && nowMs < closedAt_ + 200) || !popups_.empty() || (!toast_.empty() && nowMs < toastAt_ + 2700) || nowMs < chatUntil_ || menu_.open;
    }
    // The pointer menu (Frame::pointing): one choice per call, oldest first.
    bool TakeMuteChange(MuteChange& out);
    bool MenuOpen() const noexcept { return menu_.open; }
    void CloseMenu() noexcept { menu_.open = false; }
    // Scripted checks (preview): centre of a teammate's line (bubble false) or bubble from the last frame, of a menu row.
    bool HitCenter(U64 memberId, bool bubble, ImVec2& out) const noexcept;
    bool MenuRowCenter(int row, ImVec2& out) const noexcept;
    // Text that must be pre-baked for the current frame (Chinese glyphs).
    static const char* GlyphText() noexcept;
private:
    struct PopupAnim { U64 memberId = 0, serial = 0, startMs = 0, endMs = 0; float x = 0, y = 0; bool placed = false, head = false; Popup data{}; bool leaving = false; };
    Fonts fonts_{};
    float open_ = 0, hoverAnim_[input::Slots]{}, slotPop_[input::Slots]{};
    bool wasOpen_ = false; U64 openedAt_ = 0, closedAt_ = 0, lastMs_ = 0, pageSwitchAt_ = 0;
    int shownPage_ = 0, previousPage_ = 0, pageDirection_ = 0, lastHover_ = -1;
    float pointerX_ = 0, pointerY_ = 0;
    int sentPage_ = -1, sentSlot_ = -1; U64 sentAt_ = 0;
    std::string toast_; U64 toastAt_ = 0; bool toastWarning_ = false;
    std::vector<PopupAnim> popups_;
    U64 chatUntil_ = 0; float chatPanel_ = 0;
    // What the pointer can pick this frame (teammates' lines and bubbles, drawing order) and the menu it opens.
    struct PointHit { U64 memberId = 0; std::string name; ImVec2 a, b; bool bubble = false; };
    std::vector<PointHit> hits_;
    struct MuteMenu { bool open = false; U64 memberId = 0; std::string name; ImVec2 at{}, p0{}, p1{}; float rowTop = 0, rowH = 0; U64 openedAt = 0; } menu_;
    std::vector<MuteChange> changes_;
    bool Pointed(const Frame& f, ImVec2 a, ImVec2 b) const noexcept;
    bool Picked(U64 memberId) const noexcept { return menu_.open && menu_.memberId == memberId; }
    void DrawMuteMenu(ImDrawList* draw, const Frame& f);
    void DrawWheel(ImDrawList* draw, const Frame& f, float dt);
    void DrawPopups(ImDrawList* draw, const Frame& f, float dt);
    void DrawToast(ImDrawList* draw, const Frame& f);
    void DrawChatLog(ImDrawList* draw, const Frame& f, float dt);
    void DrawItem(ImDrawList* draw, const Frame& f, const WheelItem& item, ImVec2 center, float size, float alpha, float hover, bool large);
};
// Party chat typing box (an ImGui text field in the overlay's style). The
// owner routes keyboard text to ImGui while it is open and decides Esc.
struct ChatInputResult { bool submitted = false, cancelled = false; std::string text; };
class ChatInput {
public:
    void SetFonts(const Fonts& fonts) noexcept { fonts_ = fonts; }
    void Open(U64 nowMs) noexcept { open_ = true; openedAt_ = nowMs; focus_ = 3; buffer_[0] = 0; }
    void Close(U64 nowMs) noexcept { if (open_) closedAt_ = nowMs; open_ = false; }
    bool IsOpen() const noexcept { return open_; }
    bool Visible(U64 nowMs) const noexcept { return open_ || (closedAt_ && nowMs < closedAt_ + 160); }
    // escape: edge from the owner. composition: IME text not yet committed (may be empty).
    ChatInputResult Draw(ImVec2 display, float scale, U64 nowMs, bool escape, const char* composition, const char* hint);
    ImVec2 caret{0, 0};  // screen position for the IME candidate window, valid while open
    char buffer_[160]{}; // public for the scripted preview
private:
    Fonts fonts_{}; bool open_ = false; int focus_ = 0; U64 openedAt_ = 0, closedAt_ = 0;
};
// The IME's candidate page when the overlay draws it (fullscreen): a row under the caret,
// above the text line when there is no room below. caret: bottom of the line being typed.
void DrawImeCandidates(ImDrawList* draw, ImVec2 display, float scale, const Fonts& fonts, ImVec2 caret, float lineHeight,
    const std::vector<std::string>& items, int selected);
// Where the chat box and the log sit (left side, above the item slots).
ImVec2 ChatAnchor(ImVec2 display, float scale) noexcept;
void DrawPhraseIcon(ImDrawList* draw, ImVec2 center, float size, ImU32 color);
// Wraps UTF-8 text to lines no wider than width (breaks at spaces when it can).
// firstWidth: room on the first line when something is drawn before it (negative: same as width).
std::vector<std::string> WrapText(ImFont* font, float size, const std::string& text, float width, std::size_t maxLines, float firstWidth = -1);
// WrapText with lines as even as they can be (no lone character left on the last line).
std::vector<std::string> BalancedWrap(ImFont* font, float size, const std::string& text, float width, std::size_t maxLines);
// Draws one sticker frame (aspect-fit into a square) and returns true if ready.
bool DrawSticker(ImDrawList* draw, const StickerRef& ref, ImVec2 center, float size, float alpha, U64 timeMs, float rounding = 0);
void DrawGestureIcon(ImDrawList* draw, int gesture, ImVec2 center, float size, ImU32 color, float t, float hover);
}
