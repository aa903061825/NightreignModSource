#pragma once
#include "EmoteChat.h"
#include "EmoteConfig.h"
#include "EmoteLibrary.h"
#include "EmoteUi.h"
#include <algorithm>
#include <array>
#include <string>
#include <vector>

// Wheel pages. Without a layout file: stickers (built-in first, then custom),
// 8 per page, then the quick-phrase page and the pages of native gestures.
// With 轮盘布局.txt the player decides every page and slot (written by the
// settings tool). Shared by the overlay, the settings/preview tool and the tests.
namespace ew::ui {
constexpr int GesturePage[input::Slots] = {7, 0, 2, 23, 24, 20, 60, 70}; // 挥手 敬礼 致谢 过来 等一下 向前指 拍手 开心到跳起来
// Every gesture the settings panel offers: the default page plus rows Nightreign keeps
// in GestureParam but leaves out of its own menu (animations a000_0809x0 are present).
constexpr int GestureList[] = {7, 0, 2, 23, 24, 20, 60, 70, 91, 98}; // ... 盘腿坐 有何贵干
// PhrasePage / PhraseList live in EmoteUi.h (the renderer shows them through ShowPhrase).
// Page names below are stored in 轮盘布局.txt as Chinese; PageTitle shows them in the UI language.
constexpr const char* PhrasePageTitle = TK("快捷语"); // saved as is, shown via PageTitle
constexpr std::size_t MaximumOwnPhrases = 48;
constexpr std::size_t MaximumPages = 12;
constexpr const wchar_t* LayoutFileName = L"轮盘布局.txt"; // i18n-ignore: file name

struct LayoutSlot { enum class Kind { Empty, Sticker, Gesture, Phrase } kind = Kind::Empty; std::wstring file; int gesture = -1; std::string phrase; };
struct LayoutPage { std::string title; std::array<LayoutSlot, input::Slots> slots{}; };
struct Layout {
    bool present = false;          // false: no layout file, use the default pages
    bool appendUnplaced = true;    // stickers not placed anywhere go to extra "更多" pages
    bool autoPhrases = true;       // a layout without any phrase gets the 快捷语 page (layouts saved before chat existed)
    std::vector<LayoutPage> pages;
    std::vector<std::wstring> hidden; // built-in stickers the player removed from the list
    std::vector<std::string> phrases; // phrases the player wrote; kept in the settings list even off the wheel
};
// Default page names ("表情", "动作 2", "更多 3"…) in the UI language; names the player typed stay as they are.
inline std::string PageTitle(const std::string& title) {
    const std::size_t space = title.find_last_of(' ');
    if (space != std::string::npos && space + 1 < title.size() && title.find_first_not_of("0123456789", space + 1) == std::string::npos)
        return std::string(T(title.substr(0, space))) + title.substr(space);
    return T(title);
}
inline LayoutSlot PhraseSlot(const char* text) { LayoutSlot slot; slot.kind = LayoutSlot::Kind::Phrase; slot.phrase = text; return slot; }
inline LayoutPage DefaultPhrasePage() {
    LayoutPage page; page.title = PhrasePageTitle;
    for (int i = 0; i < input::Slots; ++i) page.slots[static_cast<std::size_t>(i)] = PhraseSlot(PhrasePage[i]);
    return page;
}
inline bool HasPhrase(const Layout& layout) noexcept {
    for (const auto& page : layout.pages) for (const auto& slot : page.slots) if (slot.kind == LayoutSlot::Kind::Phrase) return true;
    return false;
}
inline bool PresetPhrase(const std::string& text) noexcept {
    for (const char* p : PhraseList) if (text == p) return true;
    return false;
}
inline bool PhraseUsed(const Layout& layout, const std::string& text) noexcept {
    for (const auto& page : layout.pages) for (const auto& slot : page.slots) if (slot.kind == LayoutSlot::Kind::Phrase && slot.phrase == text) return true;
    return false;
}
// Adds a phrase the player wrote to their list (presets and repeats are already there).
// False only when the list is full.
inline bool KeepOwnPhrase(Layout& layout, const std::string& text) {
    if (text.empty() || PresetPhrase(text) || std::find(layout.phrases.begin(), layout.phrases.end(), text) != layout.phrases.end()) return true;
    if (layout.phrases.size() >= MaximumOwnPhrases) return false;
    layout.phrases.push_back(text); return true;
}
// Rewrites one slot as a phrase. Editing words the player wrote that no other slot
// uses replaces them in the list, so an edit does not leave the old version behind.
inline bool EditPhraseSlot(Layout& layout, std::size_t page, int index, const std::string& text) {
    if (text.empty() || page >= layout.pages.size() || index < 0 || index >= input::Slots) return false;
    LayoutSlot& slot = layout.pages[page].slots[static_cast<std::size_t>(index)];
    if (slot.kind == LayoutSlot::Kind::Phrase && slot.phrase == text) return false;
    const std::string old = slot.kind == LayoutSlot::Kind::Phrase ? slot.phrase : std::string();
    slot = PhraseSlot(text.c_str());
    const auto it = std::find(layout.phrases.begin(), layout.phrases.end(), old);
    if (!old.empty() && it != layout.phrases.end() && !PhraseUsed(layout, old)) {
        const bool known = PresetPhrase(text) || std::find(layout.phrases.begin(), layout.phrases.end(), text) != layout.phrases.end();
        if (known) layout.phrases.erase(it); else *it = text;
    }
    KeepOwnPhrase(layout, text);
    return true;
}
// Deletes a phrase the player wrote: out of the list and off every slot.
inline bool RemoveOwnPhrase(Layout& layout, const std::string& text) {
    bool changed = false;
    const auto it = std::find(layout.phrases.begin(), layout.phrases.end(), text);
    if (it != layout.phrases.end()) { layout.phrases.erase(it); changed = true; }
    for (auto& page : layout.pages) for (auto& slot : page.slots)
        if (slot.kind == LayoutSlot::Kind::Phrase && slot.phrase == text) { slot = {}; changed = true; }
    return changed;
}

inline std::wstring Wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(std::max(0, n)), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
inline std::string Narrow(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(std::max(0, n)), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
inline int GestureByName(const std::string& name) {
    for (int g : GestureList) if (name == GestureName(g)) return g;
    char* end = nullptr; const long v = std::strtol(name.c_str(), &end, 10);
    return end != name.c_str() && *end == '\0' && v >= 0 && v < 1000 ? static_cast<int>(v) : -1;
}

inline bool LoadLayout(const std::wstring& path, Layout& out) {
    out = Layout{};
    std::string text;
    if (!config::ReadText(path, text)) return false;
    out.present = true;
    std::size_t start = 0;
    while (start <= text.size()) {
        const auto end = text.find('\n', start);
        const std::string line = config::Trim(text.substr(start, end == std::string::npos ? std::string::npos : end - start));
        start = end == std::string::npos ? text.size() + 1 : end + 1;
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        if (line.front() == '[' && line.back() == ']') {
            if (out.pages.size() >= MaximumPages) break;
            LayoutPage page; page.title = config::Trim(line.substr(1, line.size() - 2));
            if (page.title.empty()) page.title = "表情"; // i18n-ignore-begin: 轮盘布局.txt grammar
            out.pages.push_back(page); continue;
        }
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = config::Trim(line.substr(0, eq)), value = config::Trim(line.substr(eq + 1));
        if (key == "新表情自动加到最后") { out.appendUnplaced = value != "否" && value != "0"; continue; }
        if (key == "自动加快捷语页") { out.autoPhrases = value != "否" && value != "0"; continue; }
        if (key == "隐藏内置表情") { if (!value.empty()) out.hidden.push_back(Wide(value)); continue; }
        if (key == "自己的快捷语") { const std::string phrase = chat::Clean(value.data(), value.size()); if (!phrase.empty()) KeepOwnPhrase(out, phrase); continue; }
        char* endp = nullptr; const long index = std::strtol(key.c_str(), &endp, 10);
        if (out.pages.empty() || endp == key.c_str() || index < 1 || index > input::Slots) continue;
        LayoutSlot& slot = out.pages.back().slots[static_cast<std::size_t>(index - 1)];
        const auto space = value.find(' ');
        const std::string kind = value.substr(0, space), arg = space == std::string::npos ? std::string() : config::Trim(value.substr(space + 1));
        if ((kind == "表情" || kind == "sticker") && !arg.empty()) { slot.kind = LayoutSlot::Kind::Sticker; slot.file = Wide(arg); }
        else if (kind == "动作" || kind == "gesture") { const int g = GestureByName(arg); if (g >= 0) { slot.kind = LayoutSlot::Kind::Gesture; slot.gesture = g; } }
        else if (kind == "短语" || kind == "phrase") { std::string phrase = chat::Clean(arg.data(), arg.size()); if (!phrase.empty()) { slot.kind = LayoutSlot::Kind::Phrase; slot.phrase = std::move(phrase); } }
    }
    // i18n-ignore-end
    // Phrases written on the wheel (by hand or before the list existed) join the list.
    for (const auto& page : out.pages) for (const auto& slot : page.slots) if (slot.kind == LayoutSlot::Kind::Phrase) KeepOwnPhrase(out, slot.phrase);
    // Layouts saved before quick phrases existed get the phrase page once (saving writes it out).
    if (out.autoPhrases && !HasPhrase(out) && out.pages.size() < MaximumPages) out.pages.push_back(DefaultPhrasePage());
    return true;
}
inline bool SaveLayout(const std::wstring& path, const Layout& layout) { // i18n-ignore-begin: file grammar
    std::string t =
        "# 表情轮盘布局（由「表情轮盘设置」保存，也可以手动编辑；删除本文件即恢复默认）\r\n"
        "# [页面名称] 开始新的一页；1~8 号格从正上方开始顺时针。\r\n"
        "# 格子写法：  表情 文件名      或   动作 名称      或   短语 要发给队友的话（最多 50 个字）\r\n"
        "# 动作名称：挥手 敬礼 致谢 过来 等一下 向前指 拍手 开心到跳起来 盘腿坐 有何贵干\r\n"
        "# 自己的快捷语=… 是自己写的快捷语，不放在轮盘上也留在设置的快捷语列表里。\r\n";
    t += std::string("新表情自动加到最后=") + (layout.appendUnplaced ? "是" : "否") + "\r\n";
    // Removing every phrase is a choice: do not bring the phrase page back.
    if (!HasPhrase(layout)) t += "自动加快捷语页=否\r\n";
    for (const auto& file : layout.hidden) t += "隐藏内置表情=" + Narrow(file) + "\r\n";
    for (const auto& phrase : layout.phrases) t += "自己的快捷语=" + phrase + "\r\n";
    for (const auto& page : layout.pages) {
        t += "\r\n[" + page.title + "]\r\n";
        for (int i = 0; i < input::Slots; ++i) {
            const auto& slot = page.slots[static_cast<std::size_t>(i)];
            if (slot.kind == LayoutSlot::Kind::Sticker) t += std::to_string(i + 1) + "=表情 " + Narrow(slot.file) + "\r\n";
            else if (slot.kind == LayoutSlot::Kind::Gesture) t += std::to_string(i + 1) + "=动作 " + GestureName(slot.gesture) + "\r\n";
            else if (slot.kind == LayoutSlot::Kind::Phrase) t += std::to_string(i + 1) + "=短语 " + slot.phrase + "\r\n";
        }
    }
    return config::WriteText(path, t);
} // i18n-ignore-end

// The layout the game shows when no layout file exists (also the editor's start).
inline Layout DefaultLayout(const std::vector<library::Info>& stickers) {
    Layout layout; layout.present = false; layout.appendUnplaced = true;
    const std::size_t stickerPages = (stickers.size() + input::Slots - 1) / input::Slots;
    for (std::size_t p = 0; p < stickerPages; ++p) {
        LayoutPage page; page.title = stickerPages > 1 ? "表情 " + std::to_string(p + 1) : "表情"; // i18n-ignore: saved, shown via PageTitle
        for (int i = 0; i < input::Slots; ++i) {
            const std::size_t k = p * input::Slots + static_cast<std::size_t>(i);
            if (k >= stickers.size()) break;
            page.slots[static_cast<std::size_t>(i)].kind = LayoutSlot::Kind::Sticker;
            page.slots[static_cast<std::size_t>(i)].file = stickers[k].file;
        }
        layout.pages.push_back(page);
    }
    layout.pages.push_back(DefaultPhrasePage());
    LayoutPage gestures; gestures.title = "动作"; // i18n-ignore
    for (int i = 0; i < input::Slots; ++i) { gestures.slots[static_cast<std::size_t>(i)].kind = LayoutSlot::Kind::Gesture; gestures.slots[static_cast<std::size_t>(i)].gesture = GesturePage[i]; }
    layout.pages.push_back(gestures);
    LayoutPage more; more.title = "动作 2"; // i18n-ignore // gestures beyond the first page, from the top slot
    for (std::size_t i = input::Slots; i < std::size(GestureList); ++i) { more.slots[i - input::Slots].kind = LayoutSlot::Kind::Gesture; more.slots[i - input::Slots].gesture = GestureList[i]; }
    layout.pages.push_back(more);
    return layout;
}
inline const library::Info* FindSticker(const std::vector<library::Info>& stickers, const std::wstring& file) {
    const library::Info* found = nullptr;
    for (const auto& s : stickers) if (!s.file.empty() && _wcsicmp(s.file.c_str(), file.c_str()) == 0) {
        found = &s; if (s.origin == library::Origin::Custom) break; // a custom file outranks a built-in of the same name
    }
    return found;
}
inline bool Hidden(const Layout& layout, const library::Info& s) {
    if (s.origin != library::Origin::Builtin) return false;
    for (const auto& f : layout.hidden) if (_wcsicmp(f.c_str(), s.file.c_str()) == 0) return true;
    return false;
}
// Clears every slot that shows this file (after deleting or hiding it).
inline bool ClearSticker(Layout& layout, const std::wstring& file) {
    bool changed = false;
    for (auto& page : layout.pages) for (auto& slot : page.slots)
        if (slot.kind == LayoutSlot::Kind::Sticker && _wcsicmp(slot.file.c_str(), file.c_str()) == 0) { slot = {}; changed = true; }
    return changed;
}
inline WheelItem ItemFor(const std::vector<library::Info>& stickers, const LayoutSlot& slot) {
    WheelItem item;
    if (slot.kind == LayoutSlot::Kind::Gesture) { item.used = true; item.gesture = slot.gesture; }
    else if (slot.kind == LayoutSlot::Kind::Phrase) { item.used = !slot.phrase.empty(); item.phrase = slot.phrase; }
    else if (slot.kind == LayoutSlot::Kind::Sticker) {
        if (const auto* s = FindSticker(stickers, slot.file)) { item.used = true; item.sticker = true; item.hash = s->hash; item.label = s->label; }
    }
    return item;
}
// keepEmpty: the editor shows every page, the game skips pages with nothing on them.
inline std::vector<WheelPage> BuildPages(const std::vector<library::Info>& stickers, const Layout& source, bool keepEmpty = false) {
    const Layout layout = source.present ? source : DefaultLayout(stickers);
    std::vector<WheelPage> pages;
    std::vector<bool> placed(stickers.size());
    for (const auto& lp : layout.pages) {
        WheelPage page; page.title = PageTitle(lp.title);
        for (int i = 0; i < input::Slots; ++i) {
            page.items[static_cast<std::size_t>(i)] = ItemFor(stickers, lp.slots[static_cast<std::size_t>(i)]);
            if (lp.slots[static_cast<std::size_t>(i)].kind == LayoutSlot::Kind::Sticker)
                if (const auto* s = FindSticker(stickers, lp.slots[static_cast<std::size_t>(i)].file)) placed[static_cast<std::size_t>(s - stickers.data())] = true;
        }
        if (keepEmpty || page.Mask()) pages.push_back(std::move(page));
    }
    if (layout.present && layout.appendUnplaced && !keepEmpty) {
        WheelPage extra; int n = 0, count = 0;
        for (std::size_t k = 0; k < stickers.size(); ++k) {
            if (placed[k] || Hidden(layout, stickers[k])) continue;
            // Same content under another name already placed: not "new".
            bool dup = false; for (std::size_t j = 0; j < stickers.size(); ++j) if (placed[j] && stickers[j].hash == stickers[k].hash) dup = true;
            if (dup) continue;
            auto& item = extra.items[static_cast<std::size_t>(n)];
            item.used = true; item.sticker = true; item.hash = stickers[k].hash; item.label = stickers[k].label;
            if (++n == input::Slots) { extra.title = count ? T("更多") + std::string(" ") + std::to_string(count + 1) : T("更多"); pages.push_back(extra); extra = {}; n = 0; ++count; }
        }
        if (n) { extra.title = count ? T("更多") + std::string(" ") + std::to_string(count + 1) : T("更多"); pages.push_back(extra); }
    }
    if (pages.empty()) pages.push_back(WheelPage{T("表情"), {}});
    return pages;
}
inline std::vector<WheelPage> BuildPages(const std::vector<library::Info>& stickers) { return BuildPages(stickers, Layout{}); }
// In-game entry to the settings tool: the last tab of the wheel. It holds no
// items; a click (or A) on it opens the tool, releasing just closes the wheel.
inline void AppendSettingsPage(std::vector<WheelPage>& pages) {
    WheelPage page; page.title = T("设置"); page.settings = true; pages.push_back(std::move(page));
}
}
