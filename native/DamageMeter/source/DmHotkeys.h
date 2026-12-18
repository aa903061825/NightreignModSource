// F7「按键」页（快捷键整理）：各 MOD 的全局按键在一处看、一处改。
// 每个键仍存在它自己那个 MOD 的 ini 里、由那个 MOD 自己读（衣柜、表情轮盘、永夜都会在 ini 改了后重读）。
// 这里只管：照各 MOD 自己的读法读出现值，按各 MOD 的规矩判断一个键能不能用，写回去。
// 纯逻辑（文本进、文本出），界面和单元测试直接用；文件读写在 DmHotkeysIo.h。
#pragma once
#include <windows.h>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace dm::hotkeys {
enum Owner { Wardrobe, Emote, Abyss, kOwners };
// 页上的顺序就是这个顺序
enum Bind { BWardrobe, BLobby, BWheel, BWheelPrev, BWheelNext, BRelic, BQuest, BCurse, BRecord, BInvite, BLan, kBinds };
enum Format { FmtVk, FmtAbyss };
struct Def { Owner owner; const char* section; const char* key; Format format; int fallback; };
// section 为空：不看段（表情轮盘读 ini 不分段）
inline constexpr Def kDefs[kBinds] = {
    {Wardrobe, "WardrobePanel", "HotkeyVk", FmtVk, VK_F5},
    {Emote, "", "LobbyKey", FmtVk, VK_F3},
    {Emote, "", "WheelKey", FmtVk, VK_TAB},
    {Emote, "", "PrevPageKey", FmtVk, 'Q'},
    {Emote, "", "NextPageKey", FmtVk, 'E'},
    {Abyss, "Relic", "open_key", FmtAbyss, VK_OEM_3},
    {Abyss, "Quest", "list_key", FmtAbyss, 'J'},
    {Abyss, "Shenyuan", "curse_key", FmtAbyss, 'K'},
    {Abyss, "Record", "key", FmtAbyss, 'L'},
    {Abyss, "Party", "invite_key", FmtAbyss, VK_F9},
    {Abyss, "Lan", "panel_key", FmtAbyss, VK_F10},
};
// 永夜遗物界面里的页内键（筛选 排序 喜爱 卖出 详情）：只在遗物界面里起作用，在「遗物→设置」改；全局键不能和它们重
constexpr int kInPage = 5;
inline constexpr const char* kInPageKey[kInPage] = {"filter_key", "sort_key", "fav_key", "sell_key", "info_key"};
inline constexpr int kInPageDefault[kInPage] = {'F', 'X', 'V', VK_DELETE, 'I'};

// 各 MOD 现在的键。vk 0 = 没有（联机大厅关了、记录没分到键）
struct State {
    int vk[kBinds]{};
    int wheelModifier = 0;          // 表情轮盘的组合键前一个键（0 无）：改轮盘键时原样留着
    int inPage[kInPage]{};
    bool owner[kOwners]{};          // 那个 MOD 加载了（没加载的行写不可用、不能改）
};

// ---------------------------------------------------------------- ini 文本：[段] 键=值，不分大小写，别的行和注释原样留着
inline std::string Trim(const std::string& s) {
    const auto a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
inline bool Same(const std::string& a, const char* b) { return _stricmp(a.c_str(), b) == 0; }
// 一行是不是 [段]；是就给出段名
inline bool SectionLine(const std::string& t, std::string& name) {
    if (t.size() < 2 || t[0] != '[') return false;
    const auto close = t.find(']');
    if (close == std::string::npos) return false;
    name = Trim(t.substr(1, close - 1));
    return true;
}
// 和 GetPrivateProfileString 一样取第一个；表情轮盘不分段，也取第一个
inline bool Get(const std::string& text, const char* section, const char* key, std::string& value) {
    const bool anySection = !section || !*section;
    bool in = anySection;
    std::size_t start = 0;
    while (start < text.size()) {
        const auto end = text.find('\n', start);
        const std::string t = Trim(text.substr(start, end == std::string::npos ? std::string::npos : end - start));
        std::string name;
        if (SectionLine(t, name)) in = anySection || Same(name, section);
        else if (in && !t.empty() && t[0] != ';' && t[0] != '#') {
            const auto eq = t.find('=');
            if (eq != std::string::npos && Same(Trim(t.substr(0, eq)), key)) { value = Trim(t.substr(eq + 1)); return true; }
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return false;
}
// 改第一个；没有就接在这个段最后一个有内容的行后面；段也没有就在末尾加段
inline std::string Set(const std::string& text, const char* section, const char* key, const std::string& value) {
    const bool anySection = !section || !*section;
    const std::string eol = text.find("\r\n") != std::string::npos || text.empty() ? "\r\n" : "\n";
    const std::string line = std::string(key) + "=" + value;
    bool in = anySection, seen = anySection;
    std::size_t insertAt = std::string::npos;   // 这个段最后一个有内容的行之后
    std::size_t start = 0;
    while (start < text.size()) {
        const auto end = text.find('\n', start);
        const std::size_t next = end == std::string::npos ? text.size() : end + 1;
        const std::string t = Trim(text.substr(start, next - start));
        std::string name;
        if (SectionLine(t, name)) {
            in = anySection || Same(name, section);
            if (in && !anySection) { seen = true; insertAt = next; }
        } else if (in && !t.empty()) {
            const auto eq = t.find('=');
            if (t[0] == ';' || t[0] == '#' || eq == std::string::npos) { start = next; continue; }
            if (Same(Trim(t.substr(0, eq)), key)) {
                const std::size_t body = end != std::string::npos && end > start && text[end - 1] == '\r' ? end - 1 : (end == std::string::npos ? text.size() : end);
                return text.substr(0, start) + line + text.substr(body);
            }
            insertAt = next;   // 段里最后一个键之后（不跟着注释走）
        }
        start = next;
    }
    if (seen && insertAt != std::string::npos) {
        std::string out = text;
        if (insertAt > 0 && out[insertAt - 1] != '\n') { out.insert(insertAt, eol); insertAt += eol.size(); }
        return out.insert(insertAt, line + eol);
    }
    std::string out = text;
    if (!out.empty() && out.back() != '\n') out += eol;
    if (!anySection) out += "[" + std::string(section) + "]" + eol;
    return out + line + eol;
}

// ---------------------------------------------------------------- 键名
// 永夜 ini 里的写法（dll_main.cpp parseKey）：一个字母／数字、~、F1–F12、Del／Ins／Home／End；别的读成 0
inline int ParseAbyss(const std::string& k) {
    if (k.size() == 1 && (std::isalpha(static_cast<unsigned char>(k[0])) || std::isdigit(static_cast<unsigned char>(k[0])))) return std::toupper(static_cast<unsigned char>(k[0]));
    if (k == "~" || k == "`") return VK_OEM_3;
    int n = 0;
    if (k.size() >= 2 && (k[0] == 'F' || k[0] == 'f') && sscanf_s(k.c_str() + 1, "%d", &n) == 1 && n >= 1 && n <= 12) return VK_F1 + n - 1;
    if (Same(k, "Del")) return VK_DELETE;
    if (Same(k, "Ins")) return VK_INSERT;
    if (Same(k, "Home")) return VK_HOME;
    if (Same(k, "End")) return VK_END;
    return 0;
}
inline std::string AbyssName(int vk) {
    char t[8]{};
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) { t[0] = char(vk); return t; }
    if (vk >= VK_F1 && vk <= VK_F12) { std::snprintf(t, sizeof t, "F%d", vk - VK_F1 + 1); return t; }
    switch (vk) {
    case VK_OEM_3: return "~"; case VK_DELETE: return "Del"; case VK_INSERT: return "Ins"; case VK_HOME: return "Home"; case VK_END: return "End";
    default: return {};
    }
}
inline int ParseInt(const std::string& v, int fallback, int low, int high) {
    if (v.empty()) return fallback;
    char* end = nullptr; const long n = std::strtol(v.c_str(), &end, 0);
    return end != v.c_str() && n >= low && n <= high ? int(n) : fallback;
}
// 键帽上的字
inline std::string Label(int vk) {
    char t[16]{};
    if (vk >= VK_F1 && vk <= VK_F24) { std::snprintf(t, sizeof t, "F%d", vk - VK_F1 + 1); return t; }
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) { t[0] = char(vk); return t; }
    switch (vk) {
    case VK_TAB: return "Tab"; case VK_OEM_3: return "～"; case VK_DELETE: return "Del"; case VK_INSERT: return "Ins";
    case VK_HOME: return "Home"; case VK_END: return "End"; case VK_PRIOR: return "PgUp"; case VK_NEXT: return "PgDn";
    case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: return "Shift"; case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: return "Ctrl";
    case VK_MENU: case VK_LMENU: case VK_RMENU: return "Alt"; case VK_CAPITAL: return "Caps";
    default: std::snprintf(t, sizeof t, "0x%02X", vk); return t;
    }
}

// ---------------------------------------------------------------- 读：和各 MOD 自己的读法一致（读到的不对就用它们的默认）
inline void ReadWardrobe(const std::string& text, State& s) {
    std::string v;
    const bool on = !Get(text, "WardrobePanel", "TestHotkey", v) || ParseInt(v, 1, 0, 1) != 0;
    v.clear(); (void)Get(text, "WardrobePanel", "HotkeyVk", v);
    const int vk = ParseInt(v, VK_F5, 1, 255);
    s.vk[BWardrobe] = !on ? 0 : vk == VK_F7 ? VK_F5 : vk;   // 衣柜只拒 F7（F7 设置）
}
inline void ReadEmote(const std::string& text, State& s) {
    auto take = [&](const char* key, int fallback, int low) { std::string v; (void)Get(text, "", key, v); return ParseInt(v, fallback, low, 255); };
    s.vk[BWheel] = take("WheelKey", VK_TAB, 1);
    s.wheelModifier = take("WheelModifier", 0, 0);
    if (s.wheelModifier == s.vk[BWheel]) s.wheelModifier = 0;
    s.vk[BWheelPrev] = take("PrevPageKey", 'Q', 0);
    s.vk[BWheelNext] = take("NextPageKey", 'E', 0);
    s.vk[BLobby] = take("LobbyKey", VK_F3, 0);
}
// 照 dll_main.cpp 读键那段：邀请 → 局域网 → 任务 → 本局诅咒 → 遗物 → 记录，后读的不能和前面的重
inline void ReadAbyss(const std::string& text, State& s) {
    auto parse = [&](const char* section, const char* key) { std::string v; (void)Get(text, section, key, v); return ParseAbyss(v); };
    int invite = VK_F9, lan = VK_F10, quest = 'J', curse = 'K', relic = VK_OEM_3, record = 0;
    if (const int v = parse("Party", "invite_key")) invite = v;
    if (const int v = parse("Lan", "panel_key"); v >= VK_F1 && v <= VK_F12 && v != invite) lan = v;
    if (const int v = parse("Quest", "list_key"); v && v != invite && v != lan) quest = v;
    if (const int v = parse("Shenyuan", "curse_key"); v && v != invite && v != lan && v != quest) curse = v;
    auto relicFree = [&](int v) { return v && v != invite && v != lan && v != quest && v != curse; };
    if (const int v = parse("Relic", "key"); v != 'L' && relicFree(v)) relic = v;   // 以前的写法
    if (const int v = parse("Relic", "open_key"); relicFree(v)) relic = v;
    auto recordFree = [&](int v) { return relicFree(v) && v != relic; };
    std::string rv; const bool hasRecord = Get(text, "Record", "key", rv);
    if (const int v = hasRecord ? ParseAbyss(rv) : 'L'; recordFree(v)) record = v; else record = recordFree('L') ? 'L' : 0;
    s.vk[BInvite] = invite; s.vk[BLan] = lan; s.vk[BQuest] = quest; s.vk[BCurse] = curse; s.vk[BRelic] = relic; s.vk[BRecord] = record;
    for (int i = 0; i < kInPage; ++i) { const int v = parse("Relic", kInPageKey[i]); s.inPage[i] = v && v != lan ? v : kInPageDefault[i]; }
}

// ---------------------------------------------------------------- 能不能用
enum Verdict {
    Ok, Unchanged, Swapped,         // Swapped：和 State::vk[other] 互换
    NotAKey,                        // 这类键不能用（鼠标、Shift、Enter、Esc……）
    Fixed,                          // F7：MOD 设置
    Native,                         // 游戏已在用（原生键盘键位）
    RelicScreen,                    // 遗物界面里在用（页内键，或它翻页、移动用的键）
    FunctionOnly,                   // 局域网面板只收 F1–F12
    Conflict,                       // 和别的行重了，换过去那行又不收原来的键
    Unavailable,                    // 那个 MOD 没加载
};
// 游戏自带的键盘键位（KeyAssignParam，读）：1–4、A C D E F G H M Q R S T V W X Y、F1、F2
inline bool NativeKey(int vk) {
    static constexpr char letters[] = "1234ACDEFGHMQRSTVWXY";
    if (vk == VK_F1 || vk == VK_F2) return true;
    return vk > 0 && vk < 128 && std::strchr(letters, vk) != nullptr;
}
// 永夜遗物界面自己用来移动、翻页的键（relic_ui.cpp KeyBlocked）里，游戏原生键以外的那几个
inline bool RelicScreenKey(int vk) { return vk == 'Z' || vk == 'P' || vk == VK_F8; }
inline bool Capturable(int vk) {
    return (vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9') || (vk >= VK_F1 && vk <= VK_F12) || vk == VK_TAB || vk == VK_OEM_3 ||
           vk == VK_DELETE || vk == VK_INSERT || vk == VK_HOME || vk == VK_END;
}
// 只看这一行自己的规矩（不看别的行）
inline Verdict Fits(const State& s, int bind, int vk) {
    if (!s.owner[kDefs[bind].owner]) return Unavailable;
    if (!Capturable(vk)) return NotAKey;
    if (vk == VK_F7) return Fixed;
    if (kDefs[bind].format == FmtAbyss && ParseAbyss(AbyssName(vk)) != vk) return NotAKey;   // 永夜写不进 ini 的（Tab）
    if (bind == BLan && !(vk >= VK_F1 && vk <= VK_F12)) return FunctionOnly;
    const bool page = bind == BWheelPrev || bind == BWheelNext;   // 翻页键只在轮盘开着时起作用，原生键也行
    if (!page && NativeKey(vk)) return Native;
    if (!page && RelicScreenKey(vk)) return RelicScreen;
    if (!page) for (const int p : s.inPage) if (p == vk) return RelicScreen;
    return Ok;
}
// 按下 vk 想给 bind：Ok／Swapped 时 other 是要跟着换的行（-1 没有）
inline Verdict Judge(const State& s, int bind, int vk, int& other) {
    other = -1;
    if (vk == s.vk[bind] && vk) return Unchanged;
    const Verdict own = Fits(s, bind, vk);
    if (own != Ok) return own;
    for (int b = 0; b < kBinds; ++b) {
        if (b == bind || !s.owner[kDefs[b].owner] || s.vk[b] != vk) continue;   // 没加载的 MOD 不算
        other = b;
        if (!s.vk[bind] || Fits(s, b, s.vk[bind]) != Ok) return Conflict;   // 那行收不了原来的键
        return Swapped;
    }
    return Ok;
}
// 已经撞上的两行（在遗物→设置或手改 ini 弄出来的）：和 bind 同一个键的另一行，没有就 -1
inline int Duplicate(const State& s, int bind) {
    if (!s.vk[bind] || !s.owner[kDefs[bind].owner]) return -1;
    for (int b = 0; b < kBinds; ++b)
        if (b != bind && s.owner[kDefs[b].owner] && s.vk[b] == s.vk[bind]) return b;
    return -1;
}
// 照 Judge 的结果改 State；返回改了哪几行（最多两行）
inline int Apply(State& s, int bind, int vk, int other, int changed[2]) {
    int n = 0;
    if (other >= 0) { s.vk[other] = s.vk[bind]; changed[n++] = other; }
    s.vk[bind] = vk; changed[n++] = bind;
    return n;
}

// ---------------------------------------------------------------- 写：这一行在它 ini 里的值
inline std::string Value(int bind, int vk) { return kDefs[bind].format == FmtAbyss ? AbyssName(vk) : std::to_string(vk); }
inline std::string Write(const std::string& text, int bind, int vk) {
    std::string out = Set(text, kDefs[bind].section, kDefs[bind].key, Value(bind, vk));
    if (bind == BWardrobe) out = Set(out, "WardrobePanel", "TestHotkey", "1");
    return out;
}
// 恢复默认：每行回默认键（默认之间本来就不重）
inline State Defaults(const State& s) {
    State d = s;
    for (int b = 0; b < kBinds; ++b) d.vk[b] = kDefs[b].fallback;
    return d;
}
}
