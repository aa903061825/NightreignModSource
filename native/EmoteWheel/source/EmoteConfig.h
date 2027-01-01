#pragma once
// Player settings shared by the game DLL, the settings/preview tool and tests:
// EmoteWheel.ini (UTF-8, [EmoteWheel] key=value) with keyboard and gamepad
// bindings, plus the gamepad trigger state machine.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include "EmoteI18n.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <atomic>
#include <map>
#include <string>
#include <vector>

namespace ew::config {
// ---- Gamepad buttons (XInput bits; triggers mapped to two extra bits) -------
namespace pad {
constexpr std::uint32_t Up = 0x0001, Down = 0x0002, Left = 0x0004, Right = 0x0008, Menu = 0x0010, View = 0x0020,
    LS = 0x0040, RS = 0x0080, LB = 0x0100, RB = 0x0200, A = 0x1000, B = 0x2000, X = 0x4000, Y = 0x8000,
    LT = 0x10000, RT = 0x20000;
constexpr std::uint32_t All = 0x3F3FF;
struct Name { std::uint32_t bit; const char* id; const char* label; };
inline const Name* Names() noexcept {
    static const Name names[] = { // labels shown through T() in Label()
        {View, "View", TK("视图键")}, {Menu, "Menu", TK("菜单键")}, {LB, "LB", "LB"}, {RB, "RB", "RB"}, {LT, "LT", "LT"}, {RT, "RT", "RT"},
        {A, "A", "A"}, {B, "B", "B"}, {X, "X", "X"}, {Y, "Y", "Y"}, {LS, "LS", TK("左摇杆按下")}, {RS, "RS", TK("右摇杆按下")},
        {Up, "Up", TK("十字键上")}, {Down, "Down", TK("十字键下")}, {Left, "Left", TK("十字键左")}, {Right, "Right", TK("十字键右")}, {0, nullptr, nullptr}};
    return names;
}
inline const char* Label(std::uint32_t bit) noexcept {
    for (const Name* n = Names(); n->bit; ++n) if (n->bit == bit) return T(n->label);
    return "?";
}
inline std::uint32_t Parse(const std::string& id) noexcept {
    for (const Name* n = Names(); n->bit; ++n) if (_stricmp(n->id, id.c_str()) == 0) return n->bit;
    return 0;
}
}

// A gamepad combo: an optional modifier held first, then a trigger. A single
// button combo uses only `trigger` and opens after `holdMs`.
struct PadCombo { std::uint32_t modifier = 0, trigger = pad::View; std::uint32_t holdMs = 300; };
struct KeyCombo { int modifier = 0, key = VK_TAB; };

struct Settings {
    KeyCombo wheel{};
    int prevPageKey = 'Q', nextPageKey = 'E';
    int diagnosticsKey = VK_F11;
    int lobbyKey = VK_F3;             // 游戏内联机大厅 (launcher's lobby page drawn in game); 0 = off
    bool diagnostics = false;
    bool diagnosticsHotkey = false;   // : DiagnosticsKey only works with DiagnosticsHotkey=1
    bool gamepad = true;
    PadCombo padWheel{};
    // Trigger quick release (TriggerShaper), on by default; percent of the trigger's travel.
    bool triggerQuick = true; int triggerDropPct = 30, triggerRisePct = 10;
    float sensitivity = 1.0f;     // virtual pointer units per raw mouse count
    float headHeight = 2.05f;     // metres above the actor origin for the bubble tail
    float maxHeadDistance = 90.0f;
    int mirror = -1;              // -1 auto (calibrated from native name tags), 0/1 forced
    std::uint32_t durationMs = 3000;
    bool modEmotes = true;        // emotes mods send by themselves (EmoteMods.cpp)
    float hudX = 0.35f, hudY = 0.165f, hudSpacing = 0.052f;
};

// ---- Names -------------------------------------------------------------------
inline std::string KeyName(int key) {
    switch (key) {
    case 0: return T("无");
    case VK_TAB: return "Tab"; case VK_SPACE: return T("空格"); case VK_RETURN: return T("回车"); case VK_BACK: return T("退格");
    case VK_CAPITAL: return "CapsLock"; case VK_ESCAPE: return "Esc";
    case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: return "Shift";
    case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: return "Ctrl";
    case VK_MENU: case VK_LMENU: case VK_RMENU: return "Alt";
    case VK_MBUTTON: return T("鼠标中键"); case VK_XBUTTON1: return T("鼠标侧键1"); case VK_XBUTTON2: return T("鼠标侧键2");
    case VK_OEM_3: return "`"; case VK_OEM_MINUS: return "-"; case VK_OEM_PLUS: return "="; case VK_OEM_4: return "[";
    case VK_OEM_6: return "]"; case VK_OEM_5: return "\\"; case VK_OEM_1: return ";"; case VK_OEM_7: return "'";
    case VK_OEM_COMMA: return ","; case VK_OEM_PERIOD: return "."; case VK_OEM_2: return "/";
    case VK_INSERT: return "Insert"; case VK_DELETE: return "Delete"; case VK_HOME: return "Home"; case VK_END: return "End";
    case VK_PRIOR: return "PageUp"; case VK_NEXT: return "PageDown";
    case VK_UP: return "↑"; case VK_DOWN: return "↓"; case VK_LEFT: return "←"; case VK_RIGHT: return "→";
    default: break;
    }
    char text[24]{};
    if (key >= VK_F1 && key <= VK_F24) std::snprintf(text, sizeof(text), "F%d", key - VK_F1 + 1);
    else if ((key >= '0' && key <= '9') || (key >= 'A' && key <= 'Z')) std::snprintf(text, sizeof(text), "%c", key);
    else if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9) std::snprintf(text, sizeof(text), T("小键盘%d"), key - VK_NUMPAD0);
    else std::snprintf(text, sizeof(text), T("键%d"), key);
    return text;
}
inline bool IsModifierKey(int key) noexcept {
    return key == VK_SHIFT || key == VK_CONTROL || key == VK_MENU || (key >= VK_LSHIFT && key <= VK_RMENU);
}
inline std::string ComboName(const KeyCombo& c) { return c.modifier ? KeyName(c.modifier) + " + " + KeyName(c.key) : KeyName(c.key); }
inline std::string PadComboName(const PadCombo& c) {
    return c.modifier ? std::string(pad::Label(c.modifier)) + " + " + pad::Label(c.trigger) : std::string(pad::Label(c.trigger));
}
inline std::string PadComboId(const PadCombo& c) {
    auto id = [](std::uint32_t bit) -> std::string { for (const pad::Name* n = pad::Names(); n->bit; ++n) if (n->bit == bit) return n->id; return "View"; };
    return c.modifier ? id(c.modifier) + "+" + id(c.trigger) : id(c.trigger);
}
inline bool ParsePadCombo(const std::string& text, PadCombo& out) {
    const auto plus = text.find('+');
    const std::uint32_t a = pad::Parse(text.substr(0, plus));
    const std::uint32_t b = plus == std::string::npos ? 0 : pad::Parse(text.substr(plus + 1));
    if (!a || (plus != std::string::npos && (!b || b == a))) return false;
    if (b) { out.modifier = a; out.trigger = b; } else { out.modifier = 0; out.trigger = a; }
    return true;
}

// ---- ini (UTF-8, one [EmoteWheel] section; comments preserved on save) -------
inline bool ReadText(const std::wstring& path, std::string& text) {
    text.clear();
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{}; bool ok = GetFileSizeEx(f, &size) && size.QuadPart < (1 << 20);
    if (ok) { text.resize(static_cast<std::size_t>(size.QuadPart)); DWORD read = 0; ok = ReadFile(f, text.data(), static_cast<DWORD>(text.size()), &read, nullptr) && read == text.size(); }
    CloseHandle(f);
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF && static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) text.erase(0, 3);
    return ok;
}
inline bool WriteText(const std::wstring& path, const std::string& text) {
    const std::wstring temp = path + L".tmp";
    HANDLE f = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0; const bool ok = WriteFile(f, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) && written == text.size();
    CloseHandle(f);
    if (!ok || !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) { DeleteFileW(temp.c_str()); return false; }
    return true;
}
inline std::string Trim(const std::string& s) {
    const auto a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
inline std::map<std::string, std::string> ParseIni(const std::string& text) {
    std::map<std::string, std::string> values; std::size_t start = 0;
    while (start <= text.size()) {
        const auto end = text.find('\n', start);
        const std::string line = Trim(text.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (!line.empty() && line[0] != ';' && line[0] != '#' && line[0] != '[') {
            const auto eq = line.find('=');
            if (eq != std::string::npos) values[Trim(line.substr(0, eq))] = Trim(line.substr(eq + 1));
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return values;
}
inline Settings Load(const std::wstring& path) {
    Settings s; std::string text;
    if (!ReadText(path, text)) return s;
    const auto v = ParseIni(text);
    auto integer = [&](const char* k, int fallback, int low, int high) {
        auto it = v.find(k); if (it == v.end() || it->second.empty()) return fallback;
        char* end = nullptr; const long value = std::strtol(it->second.c_str(), &end, 0);
        return end != it->second.c_str() && value >= low && value <= high ? static_cast<int>(value) : fallback;
    };
    auto real = [&](const char* k, float fallback, float low, float high) {
        auto it = v.find(k); if (it == v.end() || it->second.empty()) return fallback;
        char* end = nullptr; const float value = std::strtof(it->second.c_str(), &end);
        return end != it->second.c_str() && std::isfinite(value) && value >= low && value <= high ? value : fallback;
    };
    s.wheel.key = integer("WheelKey", VK_TAB, 1, 255);
    s.wheel.modifier = integer("WheelModifier", 0, 0, 255);
    if (s.wheel.modifier == s.wheel.key) s.wheel.modifier = 0;
    s.prevPageKey = integer("PrevPageKey", 'Q', 0, 255);
    s.nextPageKey = integer("NextPageKey", 'E', 0, 255);
    s.diagnosticsKey = integer("DiagnosticsKey", VK_F11, 1, 255);
    s.lobbyKey = integer("LobbyKey", VK_F3, 0, 255);
    s.diagnostics = integer("Diagnostics", 0, 0, 1) != 0;
    s.diagnosticsHotkey = integer("DiagnosticsHotkey", 0, 0, 1) != 0;
    s.gamepad = integer("Gamepad", 1, 0, 1) != 0;
    if (auto it = v.find("GamepadWheel"); it != v.end()) { PadCombo c; if (ParsePadCombo(it->second, c)) s.padWheel = c; }
    s.padWheel.holdMs = static_cast<std::uint32_t>(integer("GamepadHoldMs", 300, 0, 2000));
    s.modEmotes = integer("ModEmotes", 1, 0, 1) != 0;
    s.triggerQuick = integer("GamepadTriggerQuickRelease", 1, 0, 1) != 0;
    s.triggerDropPct = integer("GamepadTriggerReleaseDrop", 30, 10, 90);
    s.triggerRisePct = integer("GamepadTriggerPressRise", 10, 5, 50);
    s.sensitivity = real("MouseSensitivity", 1.0f, 0.05f, 20.0f);
    s.headHeight = real("HeadHeight", 2.05f, 0.5f, 6.0f);
    s.maxHeadDistance = real("MaxHeadDistance", 90.0f, 5.0f, 500.0f);
    s.durationMs = static_cast<std::uint32_t>(real("DurationSeconds", 3.0f, 1.0f, 10.0f) * 1000.0f);
    const int mirror = integer("ProjectionMirror", -1, -1, 1); s.mirror = mirror;
    s.hudX = real("HudAnchorX", s.hudX, 0.0f, 3.0f);
    // 0.30 shipped until and put the cards over the native ping text;
    // updates keep the old ini, so that value means the default.
    if (s.hudX > 0.2995f && s.hudX < 0.3005f) s.hudX = Settings{}.hudX;
    s.hudY = real("HudAnchorY", s.hudY, 0.0f, 1.0f);
    s.hudSpacing = real("HudRowSpacing", s.hudSpacing, 0.0f, 0.5f);
    return s;
}
// Rewrites only the keys the settings tool owns; comments and other keys stay.
inline bool SaveBindings(const std::wstring& path, const Settings& s) {
    char buffer[64];
    std::vector<std::pair<std::string, std::string>> owned;
    auto put = [&](const char* k, const std::string& value) { owned.push_back({k, value}); };
    put("WheelKey", std::to_string(s.wheel.key));
    put("WheelModifier", std::to_string(s.wheel.modifier));
    put("PrevPageKey", std::to_string(s.prevPageKey));
    put("NextPageKey", std::to_string(s.nextPageKey));
    put("Gamepad", s.gamepad ? "1" : "0");
    put("GamepadWheel", PadComboId(s.padWheel));
    put("GamepadHoldMs", std::to_string(s.padWheel.holdMs));
    std::snprintf(buffer, sizeof(buffer), "%.2f", s.sensitivity); put("MouseSensitivity", buffer);
    std::snprintf(buffer, sizeof(buffer), "%g", s.durationMs / 1000.0); put("DurationSeconds", buffer);
    put("ModEmotes", s.modEmotes ? "1" : "0");
    std::string text; (void)ReadText(path, text);
    if (text.find("[EmoteWheel]") == std::string::npos) text = "[EmoteWheel]\r\n" + text;
    std::vector<bool> done(owned.size());
    std::string out; std::size_t start = 0;
    while (start < text.size()) {
        auto end = text.find('\n', start);
        std::string line = text.substr(start, end == std::string::npos ? std::string::npos : end - start + 1);
        const std::string t = Trim(line);
        const auto eq = t.find('=');
        if (!t.empty() && t[0] != ';' && t[0] != '#' && eq != std::string::npos) {
            const std::string key = Trim(t.substr(0, eq));
            for (std::size_t i = 0; i < owned.size(); ++i) if (owned[i].first == key) {
                line = key + "=" + owned[i].second + "\r\n"; done[i] = true; break;
            }
        }
        out += line;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    if (!out.empty() && out.back() != '\n') out += "\r\n";
    for (std::size_t i = 0; i < owned.size(); ++i) if (!done[i]) out += owned[i].first + "=" + owned[i].second + "\r\n";
    return WriteText(path, out);
}
inline std::uint64_t WriteStamp(const std::wstring& path) noexcept {
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a)) return 0;
    return (static_cast<std::uint64_t>(a.ftLastWriteTime.dwHighDateTime) << 32 | a.ftLastWriteTime.dwLowDateTime) ^ a.nFileSizeLow;
}

// ---- Gamepad --------------------------------------------------------------
struct PadState { bool connected = false; std::uint32_t buttons = 0; float rx = 0, ry = 0, lx = 0, ly = 0; };
inline std::uint32_t PadBits(WORD buttons, BYTE lt, BYTE rt) noexcept {
    return (buttons & 0xF3FFu) | (lt > 64 ? pad::LT : 0u) | (rt > 64 ? pad::RT : 0u);
}
inline float Stick(SHORT v) noexcept { return std::clamp(v / 32767.0f, -1.0f, 1.0f); }
// Hiding input from the game fails open: the game-side hooks only hide keys,
// mouse or pad buttons while the overlay's input pass (stamped every frame)
// has run within this window. A reader's clock may trail the stamp slightly.
constexpr std::uint64_t InputBeatMs = 500;
inline bool InputFresh(std::uint64_t beat, std::uint64_t now) noexcept { return beat != 0 && (now <= beat || now - beat < InputBeatMs); }

struct PadOutput {
    bool held = false;       // wheel held (combo active)
    bool aim = false; float ax = 0, ay = 0; // right stick direction (screen space, unit length) when deflected
    int page = 0;            // -1 / +1 page step
    bool send = false, cancel = false;
    bool timedOut = false;   // held open too long: closed and the button handed back
};
// Bits the game must not see this instant. Computed from the raw buttons so a
// combo button is hidden from the very first poll, before Update runs.
struct PadMask { std::uint32_t hide = 0, inject = 0; bool hideRightStick = false; };

class PadTracker {
public:
    static constexpr std::uint32_t WheelControls = pad::LB | pad::RB | pad::Left | pad::Right | pad::A | pad::B;
    // Nobody keeps the wheel open this long: a stuck or phantom button would
    // otherwise hide attack, dodge and the camera for good.
    static constexpr std::uint64_t MaxOpenMs = 20000;
    void Configure(const PadCombo& combo, bool enabled) noexcept {
        if (combo.modifier != combo_.modifier || combo.trigger != combo_.trigger || enabled != enabled_) { phase_ = Phase::Idle; sticky_ = 0; }
        combo_ = combo; enabled_ = enabled;
        // Hide the combo's first button from the very first game poll.
        if (phase_ == Phase::Idle) guardFirst_.store(enabled ? (combo.modifier ? combo.modifier : combo.trigger) : 0, std::memory_order_relaxed);
    }
    PadOutput Update(const PadState& s, std::uint64_t now, bool wheelOpen) noexcept {
        PadOutput o;
        const std::uint32_t b = s.connected && enabled_ ? s.buttons : 0;
        const std::uint32_t first = combo_.modifier ? combo_.modifier : combo_.trigger;
        const bool firstDown = (b & first) != 0;
        const bool complete = (b & (combo_.modifier | combo_.trigger)) == (combo_.modifier | combo_.trigger);
        switch (phase_) {
        case Phase::Idle:
            if (firstDown && !(previous_ & first)) { phase_ = Phase::Pending; since_ = now; }
            break;
        case Phase::Pending:
            if (!firstDown) { inject_ = first; injectUntil_ = now + 120; phase_ = Phase::Idle; break; } // a tap stays a tap
            if (combo_.modifier ? complete : now - since_ >= combo_.holdMs) { phase_ = Phase::Active; opened_ = true; since_ = now; }
            else if (combo_.modifier && now - since_ >= std::max<std::uint32_t>(combo_.holdMs, 150)) phase_ = Phase::Passthrough;
            break;
        case Phase::Active:
            if (!complete) { phase_ = Phase::Idle; sticky_ = b & (WheelControls | combo_.modifier | combo_.trigger); }
            else if (now - since_ >= MaxOpenMs) { phase_ = Phase::Passthrough; o.cancel = o.timedOut = true; } // until released
            break;
        case Phase::Passthrough:
            if (!firstDown) phase_ = Phase::Idle;
            break;
        }
        sticky_ &= b;
        o.held = phase_ == Phase::Active;
        if (o.held && wheelOpen) {
            const std::uint32_t pressed = b & ~previous_;
            if (pressed & (pad::LB | pad::Left)) o.page = -1;
            if (pressed & (pad::RB | pad::Right)) o.page = 1;
            o.send = (pressed & pad::A) != 0;
            o.cancel = (pressed & pad::B) != 0;
            const float m = std::sqrt(s.rx * s.rx + s.ry * s.ry);
            if (m > 0.45f) { o.aim = true; o.ax = s.rx / m; o.ay = -s.ry / m; }
        }
        if (o.send || o.cancel) sticky_ |= b & (pad::A | pad::B);
        previous_ = b;
        hide_.store(Hidden(), std::memory_order_relaxed);
        inject_out_.store(now < injectUntil_ ? inject_ : 0, std::memory_order_relaxed);
        const std::uint32_t firstHeld = enabled_ && phase_ != Phase::Passthrough ? first : 0;
        guard_.store(combo_.modifier && firstHeld ? combo_.trigger : 0, std::memory_order_relaxed);
        guardFirst_.store(firstHeld, std::memory_order_relaxed);
        stick_.store(phase_ == Phase::Active, std::memory_order_relaxed);
        return o;
    }
    // Called from the game's XInput hook with the raw buttons of this pad.
    // Thread-safe: reads only the values published by the last Update.
    PadMask Mask(std::uint32_t raw) const noexcept {
        PadMask m;
        m.hide = hide_.load(std::memory_order_relaxed);
        m.inject = inject_out_.load(std::memory_order_relaxed);
        m.hideRightStick = stick_.load(std::memory_order_relaxed);
        // The combo's first button is always held back until we know it is not
        // ours; once it is down the second button is held back too.
        const std::uint32_t first = guardFirst_.load(std::memory_order_relaxed);
        m.hide |= first;
        if (raw & first) m.hide |= guard_.load(std::memory_order_relaxed);
        return m;
    }
    // No focus, or the pad is busy elsewhere (settings panel, chat box): hide
    // nothing, drop a half-done press, and ignore buttons still down afterwards.
    void Suspend() noexcept {
        phase_ = Phase::Idle; sticky_ = 0; inject_ = 0; injectUntil_ = 0; previous_ = ~0u; opened_ = false;
        hide_.store(0, std::memory_order_relaxed); inject_out_.store(0, std::memory_order_relaxed);
        guard_.store(0, std::memory_order_relaxed); guardFirst_.store(0, std::memory_order_relaxed); stick_.store(false, std::memory_order_relaxed);
    }
    bool Active() const noexcept { return phase_ == Phase::Active; }
    bool TakeOpened() noexcept { const bool v = opened_; opened_ = false; return v; }
private:
    enum class Phase { Idle, Pending, Active, Passthrough };
    std::uint32_t Hidden() const noexcept {
        std::uint32_t h = sticky_;
        if (phase_ == Phase::Active) h |= WheelControls | combo_.modifier | combo_.trigger;
        return h;
    }
    PadCombo combo_{}; bool enabled_ = true;
    Phase phase_ = Phase::Idle; std::uint64_t since_ = 0, injectUntil_ = 0;
    std::uint32_t inject_ = 0, sticky_ = 0, previous_ = 0; bool opened_ = false;
    std::atomic<std::uint32_t> hide_{0}, inject_out_{0}, guard_{0}, guardFirst_{0};
    std::atomic<bool> stick_{false};
};

// ---- Trigger quick release -------------------------------------------------
// The game turns each trigger into a button at a fixed depth of its own. A
// trigger let up only part of the way and pulled again is then one long hold:
// a charged incantation keeps charging and the next cast needs the trigger let
// all the way out first. As on a rapid-trigger
// keyboard, a let-up counts from the deepest point since the pull, and a pull
// from the shallowest point since the let-up. While pulled the game gets the
// raw value, so it never sees a release later than it would without this; let
// up, it gets 0. Values are 0..1 (Steam Input's trigger range).
struct TriggerTuning { bool enabled = true; float releaseDrop = 0.30f, pressRise = 0.10f; };
class TriggerShaper {
public:
    static constexpr float Rest = 0.02f;   // at or below this the trigger is out, whatever the depth before
    static constexpr float Early = 0.15f;  // a let-up or pull above this depth is one the game alone would have missed (for the log)
    float Shape(float raw, const TriggerTuning& t) noexcept {
        if (!(raw > 0.0f)) raw = 0.0f; else if (raw > 1.0f) raw = 1.0f;   // NaN reads as out
        early_ = false;
        if (!t.enabled) { pulled_ = raw > Rest; extreme_ = raw; return raw; }
        if (pulled_) {
            extreme_ = (std::max)(extreme_, raw);
            if (raw > Rest && raw > extreme_ - t.releaseDrop) return raw;
            pulled_ = false; extreme_ = raw; early_ = raw > Early; return 0.0f;
        }
        extreme_ = (std::min)(extreme_, raw);
        if (raw > Rest && raw >= extreme_ + t.pressRise) { early_ = extreme_ > Early; pulled_ = true; extreme_ = raw; return raw; }
        return 0.0f;
    }
    bool Pulled() const noexcept { return pulled_; }
    bool ChangedEarly() const noexcept { return early_; }   // the last Shape changed state where the game's own depth would not have
private:
    bool pulled_ = false, early_ = false; float extreme_ = 0.0f;
};
}
