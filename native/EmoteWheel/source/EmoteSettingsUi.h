#pragma once
#include "EmoteConfig.h"
#include "EmoteLibrary.h"
#include "EmoteMute.h"
#include "EmotePages.h"
#include "EmoteUi.h"
#include <cstring>
#include <functional>
#include <string>
#include <vector>

// In-game settings panel (opened from the wheel's last tab): wheel layout
// editor, key/gamepad bindings and 屏蔽队友 (mute teammates). The game overlay and the offline preview
// draw this same panel; it reads and writes EmoteWheel.ini and 轮盘布局.txt.
namespace ew::settings {
using U64 = std::uint64_t;
// Union of the connected pads, read without the game's input mask.
struct PadInput { int connected = 0; std::uint32_t buttons = 0; float lx = 0, ly = 0, rx = 0, ry = 0; };
// A teammate in the party right now (not me): Steam ID and Steam name.
struct PartyMember { U64 id = 0; std::string name; };
struct Host {
    std::wstring root;                         // folder holding EmoteWheel.ini and the layout file
    ui::StickerLookup lookup;
    std::function<bool(int)> keyDown;          // real key state
    std::function<void()> openCustomFolder;
    std::function<void()> pickImages;               // system file picker, runs asynchronously
    std::function<bool(std::string&)> takeNotice;   // one-shot result text of async work (picker)
    std::function<void(const std::wstring&)> recycleCustom; // custom sticker file -> Recycle Bin, asynchronously
    std::vector<PartyMember> party;            // for 屏蔽队友; empty outside a party
    bool modEmotes = false;                    // a mod uses emotes this run: show its switch
    bool canSave = true;
};
enum class Tab { Layout, Bindings, Mutes };
enum class Recording { None, WheelKey, PrevKey, NextKey, Pad };
struct Result { bool settingsSaved = false, layoutSaved = false, mutesChanged = false, closed = false; };

class Panel {
public:
    void SetFonts(const ui::Fonts& fonts) noexcept { fonts_ = fonts; editRenderer_.SetFonts(fonts); }
    void Open(const Host& host, U64 now);
    void Close(U64 now) noexcept;
    // Open or still playing its closing animation.
    bool Visible(U64 now) const noexcept { return open_ || (closedAt_ && now < closedAt_ + 160); }
    bool IsOpen() const noexcept { return open_; }
    // Draws over the whole display. pad = this frame's gamepad state.
    Result Draw(const Host& host, U64 now, ImVec2 display, const PadInput& pad);

    // State (public for the scripted self-test).
    Tab tab = Tab::Layout; int page = 0, selected = -1;
    config::Settings settings; ui::Layout layout;
    std::vector<library::Info> stickers, received; std::vector<ui::WheelPage> editPages;
    ImVec2 probeAdd{-1, -1}, probeReceived{-1, -1}, probeTileClose{-1, -1}, probeDeleteYes{-1, -1}, probeTile{-1, -1}, probeGesture{-1, -1}, probeCenter{}, probeClose{-1, -1}, probeTabBindings{-1, -1}, probePhrase{-1, -1}, probePhraseAdd{-1, -1};
    ImVec2 probeSlotPhrase{-1, -1}, probeOwnPhrase{-1, -1}, probeOwnPhraseClose{-1, -1}; float probeScale = 1;
    ImVec2 probeTabMutes{-1, -1}, probeMuteChat{-1, -1}, probeMuteEmote{-1, -1}; // first row's two switches
    std::vector<mute::Entry> mutes;
    ImVec2 SlotPoint(int slot) const;
    Recording recording = Recording::None;

private:
    struct Drag { bool active = false, moved = false; ui::LayoutSlot item; int fromPage = -1, fromSlot = -1; ImVec2 start{}; };
    struct Rect { ImVec2 min{}, max{}; bool Contains(ImVec2 p) const { return p.x >= min.x && p.y >= min.y && p.x < max.x && p.y < max.y; } };
    ui::Fonts fonts_{}; ui::Renderer editRenderer_;
    bool open_ = false; U64 openedAt_ = 0, closedAt_ = 0, libraryVersion_ = 0;
    std::wstring iniPath_, layoutPath_;
    Drag drag_;
    input::WheelState editView_;
    std::string status_; U64 statusAt_ = 0; bool statusWarn_ = false;
    bool keyPrev_[256]{}; int recModifierAlone_ = 0; std::uint32_t padUnion_ = 0, padPrev_ = 0; std::vector<std::uint32_t> padOrder_;
    char titleBuffer_[64]{}; int titleBufferPage_ = -1;
    char phraseBuffer_[160]{};
    // The phrase box above the wheel: text of the selected slot (or the next empty one).
    char slotPhrase_[160]{}; int slotPhraseKey_ = -2; std::string slotPhraseSource_; bool slotPhraseActive_ = false, slotPhraseNew_ = false, focusSlotPhrase_ = false;
    int libraryPage_ = -1; // page the library last scrolled for
    bool escPrev_ = true; float ui_ = 1; Rect panel_, header_, strip_, library_;
    std::uint32_t padBlocked_ = 0, padEff_ = 0, padPressed_ = 0;
    std::wstring deleteFile_; bool deleteBuiltin_ = false, openDelete_ = false, deleteArmed_ = false;
    std::string deletePhrase_; // own quick phrase waiting for the delete question
    std::vector<std::wstring> removing_; // custom files sent to the Recycle Bin, hidden until the rescan
    Result result_;

    void RebuildPages();
    void RefreshLibrary();
    void AskDelete(const library::Info& s) { deleteFile_ = s.file; deleteBuiltin_ = s.origin == library::Origin::Builtin; deletePhrase_.clear(); openDelete_ = true; }
    void AskDeletePhrase(const std::string& text) { deletePhrase_ = text; deleteFile_.clear(); openDelete_ = true; }
    bool Asking() const noexcept { return !deleteFile_.empty() || !deletePhrase_.empty(); }
    void CancelAsk() noexcept { deleteFile_.clear(); deletePhrase_.clear(); }
    void DeletePopup(const Host& host, U64 now);
    void PlaceItem(const Host& host, const ui::LayoutSlot& item, U64 now);
    // text is a Chinese key (TK) or already translated; failures show in the warning colour.
    void Status(const char* text, U64 now, bool warn = false) { statusWarn_ = warn || std::strstr(text, "失败") != nullptr; status_ = T(text); statusAt_ = now; } // i18n-ignore
    void LayoutChanged(const Host& host, U64 now);
    void SettingsChanged(const Host& host, U64 now);
    ui::StickerRef Lookup(const Host& host, const ui::Hash& h) const { return host.lookup ? host.lookup(h) : ui::StickerRef{}; }
    void Header(U64 now);
    void HandlePad(const Host& host, U64 now, const PadInput& pad);
    void LayoutTab(const Host& host, U64 now, ImDrawList* d);
    void PhraseRow(const Host& host, U64 now);
    void Library(const Host& host, U64 now);
    void BindingsTab(const Host& host, U64 now, const PadInput& pad);
    void MutesTab(const Host& host, U64 now);
    bool MuteRow(const Host& host, U64 id, const std::string& name, bool here, U64 now, bool first);
    void BindingRow(const char* label, const std::string& value, Recording r, const char* hint, const Host& host);
    void StartRecording(const Host& host, Recording r);
    void PollRecording(const Host& host, U64 now, const PadInput& pad);
    void DrawSlotItem(const Host& host, ImDrawList* d, const ui::LayoutSlot& slot, ImVec2 c, float size, U64 now, float alpha) const;
    void PlaceDrop(const Host& host, int target, U64 now);
    int NextEmpty(int after) const;
    ImVec2 WheelCenter(float& scale) const;
    int SlotAt(ImVec2 c, float scale, ImVec2 m) const;
};
}
