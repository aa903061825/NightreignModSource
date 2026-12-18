// Pad button names in the screens' hints. The screens are written with the Xbox names; a PlayStation pad
// (UiInput::padSony) gets its own: × ○ □ △, L1 R1 L2 R2, OPTIONS, and 触摸板 for View (Steam Input's
// PlayStation layouts and our DirectInput reading both put View on the touchpad).
#pragma once
#include <cstring>
#include <string>

namespace padname {
// One button's name.
inline const char* Key(const char* xbox, bool sony) {
    if (!sony || xbox == nullptr) return xbox;
    static const struct { const char* x; const char* p; } kNames[] = {
        {"A", "×"}, {"B", "○"}, {"X", "□"}, {"Y", "△"}, {"LB", "L1"}, {"RB", "R1"}, {"LT", "L2"}, {"RT", "R2"},
        {"View", "触摸板"}, {"Start", "OPTIONS"}};
    for (const auto& n : kNames) if (std::strcmp(xbox, n.x) == 0) return n.p;
    return xbox;
}
// A hint line written with Xbox names: every whole run of ASCII letters and digits goes through key (a button
// name comes back renamed, any other word as it was).
template <class F> inline std::string LineWith(const char* t, F key) {
    if (t == nullptr) return {};
    std::string out, word;
    auto flush = [&]() { if (!word.empty()) { out += key(word.c_str()); word.clear(); } };
    for (const char* p = t; *p; ++p) {
        const char c = *p;
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) word += c;
        else { flush(); out += c; }
    }
    flush();
    return out;
}
inline std::string Line(const char* t, bool sony) {
    if (t == nullptr) return {};
    if (!sony) return t;
    return LineWith(t, [](const char* w) { return Key(w, true); });
}
inline std::string Line(const std::string& t, bool sony) { return Line(t.c_str(), sony); }

//  遗物 设置's pad column: the buttons by their XInput bits (XINPUT_GAMEPAD_*), and the ones its rows can take.
constexpr unsigned short kStart = 0x0010, kView = 0x0020, kL3 = 0x0040, kR3 = 0x0080, kA = 0x1000, kB = 0x2000, kX = 0x4000, kY = 0x8000;
constexpr unsigned short kMovable = kStart | kView | kL3 | kR3 | kX | kY;
inline const char* NameOf(unsigned short bit) {
    switch (bit) {
        case kStart: return "Start"; case kView: return "View"; case kL3: return "L3"; case kR3: return "R3";
        case kA: return "A"; case kB: return "B"; case kX: return "X"; case kY: return "Y";
        default: return "";
    }
}
inline unsigned short BitOf(const char* xbox) {
    if (xbox == nullptr) return 0;
    for (unsigned short b : {kStart, kView, kL3, kR3, kA, kB, kX, kY}) if (std::strcmp(xbox, NameOf(b)) == 0) return b;
    return 0;
}
}  // namespace padname
