// 永夜界面四种语言：中文原文当键，画字时查表（ui_draw.h / abyss_ui.cpp 的 TextRaw、TextW、Wrap、Spaced，致谢页）。
// 源码里的中文不用逐处包：整句查不到时，按译表里带 %d / %s 的行（格式串、拼出来的句子）做模板匹配，%s 的部分再查表；
//多行的逐行查，首尾空白不算；还查不到就按「·」、全角空格、空格拆开逐段查（代码拼起来的标签）。只在画字处用：发给队友、存档、比较的字符串不经过这里（接收方画字时照样会查表）。
// 键表 abyss_i18n.generated.h 按简中、英文、繁中、日文排列。修改原文时须同步更新键和译文。
#pragma once
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
#include "NativeI18n.h"
#include "abyss_i18n.generated.h"

namespace abyss_i18n {

inline bool Plain(std::string_view s) {   // nothing to translate: ASCII only
    for (unsigned char c : s) if (c >= 0x80) return false;
    return true;
}

// The row for an exact key in the UI language, or nullptr.
inline const char* Exact(const char* s) {
    const nri::Entry* e = nri::Find(s, kAbyssI18n);
    return e != nullptr ? nri::Pick(*e) : nullptr;
}

namespace detail {
// One printf conversion: 'd' integer, 'f' number, 's' text, 'c' one character, 'x' hex. arg = 1-based position (%2$s) or 0.
struct Conv { char kind; int arg; };
struct Piece { std::string lit; bool conv; Conv c; };
struct Template { std::vector<Piece> from, to; size_t literal = 0; std::string anchor; };

inline bool ParseFormat(std::string_view s, std::vector<Piece>& out) {
    std::string lit;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') { lit += s[i]; continue; }
        if (i + 1 < s.size() && s[i + 1] == '%') { lit += '%'; ++i; continue; }
        size_t j = i + 1; int arg = 0;
        {   size_t k = j; int n = 0; while (k < s.size() && s[k] >= '0' && s[k] <= '9') n = n * 10 + (s[k++] - '0');
            if (k < s.size() && s[k] == '$' && k > j) { arg = n; j = k + 1; } }
        while (j < s.size() && std::string_view("-+ 0#").find(s[j]) != std::string_view::npos) ++j;
        while (j < s.size() && ((s[j] >= '0' && s[j] <= '9') || s[j] == '.' || s[j] == '*')) ++j;
        while (j < s.size() && std::string_view("hlLzjtI").find(s[j]) != std::string_view::npos) ++j;
        if (j >= s.size()) return false;
        char kind;
        switch (s[j]) {
            case 'd': case 'i': case 'u': kind = 'd'; break;
            case 'f': case 'F': case 'g': case 'G': case 'e': case 'E': kind = 'f'; break;
            case 's': kind = 's'; break;
            case 'c': kind = 'c'; break;
            case 'x': case 'X': kind = 'x'; break;
            default: return false;
        }
        if (!lit.empty()) { out.push_back({lit, false, {}}); lit.clear(); }
        out.push_back({{}, true, {kind, arg}});
        i = j;
    }
    if (!lit.empty()) out.push_back({lit, false, {}});
    return true;
}

inline size_t Utf8Len(unsigned char c) { return c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4; }

// Backtracking match of `s` from `pos` against pieces [i..]; captured text per conversion goes to `args`.
inline bool Match(const std::vector<Piece>& p, size_t i, std::string_view s, size_t pos, std::vector<std::string_view>& args) {
    if (i == p.size()) return pos == s.size();
    const Piece& x = p[i];
    if (!x.conv) {
        if (s.compare(pos, x.lit.size(), x.lit) != 0) return false;
        return Match(p, i + 1, s, pos + x.lit.size(), args);
    }
    auto tryLen = [&](size_t n) {
        args.push_back(s.substr(pos, n));
        if (Match(p, i + 1, s, pos + n, args)) return true;
        args.pop_back(); return false;
    };
    const auto digit = [](char c) { return c >= '0' && c <= '9'; };
    switch (x.c.kind) {
        case 'd': case 'f': case 'x': {
            size_t e = pos;
            if (e < s.size() && (s[e] == '-' || s[e] == '+')) ++e;
            const size_t d0 = e;
            if (x.c.kind == 'x') { while (e < s.size() && (digit(s[e]) || ((s[e] | 0x20) >= 'a' && (s[e] | 0x20) <= 'f'))) ++e; }
            else { while (e < s.size() && (digit(s[e]) || (x.c.kind == 'f' && (s[e] == '.' || s[e] == ',')))) ++e; }
            if (e == d0) return false;
            for (size_t n = e - pos; n > d0 - pos; --n) if (tryLen(n)) return true;
            return false;
        }
        case 'c': return pos < s.size() && tryLen(std::min(Utf8Len(static_cast<unsigned char>(s[pos])), s.size() - pos));
        default: {   // text: shortest first; a following literal anchors the candidates
            if (i + 1 < p.size() && !p[i + 1].conv) {
                for (size_t at = s.find(p[i + 1].lit, pos); at != std::string_view::npos; at = s.find(p[i + 1].lit, at + 1))
                    if (tryLen(at - pos)) return true;
                return false;
            }
            for (size_t n = 0; pos + n <= s.size(); n += n < s.size() - pos ? Utf8Len(static_cast<unsigned char>(s[pos + n])) : 1)
                if (tryLen(n)) return true;
            return false;
        }
    }
}

inline const std::vector<Template>& Templates() {
    static const std::vector<Template> all = [] {
        std::vector<Template> v;
        for (const nri::Entry& e : kAbyssI18n) {
            if (e.zh == nullptr) continue;
            const std::string_view zh(e.zh);
            if (zh.find('%') == std::string_view::npos) continue;
            const char* to = nri::Pick(e);
            if (to == nullptr || to == e.zh) continue;
            Template t;
            if (!ParseFormat(zh, t.from) || !ParseFormat(to, t.to)) continue;
            for (const Piece& p : t.from) if (!p.conv) { t.literal += p.lit.size(); if (p.lit.size() > t.anchor.size()) t.anchor = p.lit; }
            if (Plain(t.anchor) || t.anchor.size() < 3) continue;   // a template that is only numbers / ASCII would match anything
            v.push_back(std::move(t));
        }
        return v;
    }();
    return all;
}

inline std::string Tr(std::string_view s, int depth);

inline bool FromTemplate(std::string_view s, int depth, std::string& out) {
    const Template* best = nullptr; std::vector<std::string_view> bestArgs, args;
    for (const Template& t : Templates()) {
        if (best != nullptr && t.literal <= best->literal) continue;
        if (s.find(t.anchor) == std::string_view::npos) continue;
        args.clear();
        if (Match(t.from, 0, s, 0, args)) { best = &t; bestArgs = args; }
    }
    if (best == nullptr) return false;
    std::vector<char> kinds;
    for (const Piece& p : best->from) if (p.conv) kinds.push_back(p.c.kind);
    out.clear();
    size_t next = 0;
    bool squeeze = false;   // an empty %s: no doubled space around it ("封印的器皿" = "封印的%s器皿" with no hero -> "Sealed Urn")
    for (const Piece& p : best->to) {
        if (!p.conv) {
            std::string_view lit = p.lit;
            if (squeeze && !lit.empty() && lit[0] == ' ' && (out.empty() || out.back() == ' ')) lit.remove_prefix(1);
            out += lit; squeeze = false; continue;
        }
        const size_t k = p.c.arg > 0 ? size_t(p.c.arg - 1) : next++;
        if (k >= bestArgs.size()) continue;
        if (kinds[k] == 's') { const std::string t = Tr(bestArgs[k], depth + 1); squeeze = t.empty(); out += t; }
        else { out.append(bestArgs[k].data(), bestArgs[k].size()); squeeze = false; }
    }
    return true;
}

inline std::string Tr(std::string_view s, int depth) {
    if (s.empty() || Plain(s) || depth > 8) return std::string(s);
    {   const std::string key(s);
        if (const char* hit = Exact(key.c_str())) return hit; }
    std::string out;
    if (FromTemplate(s, depth, out)) return out;
    if (s.find('\n') != std::string_view::npos) {   // each line on its own
        out.clear();
        for (size_t a = 0;;) {
            const size_t b = s.find('\n', a);
            out += Tr(s.substr(a, b == std::string_view::npos ? std::string_view::npos : b - a), depth + 1);
            if (b == std::string_view::npos) break;
            out += '\n'; a = b + 1;
        }
        return out;
    }
    // leading / trailing spaces (ASCII and U+3000) are not part of the key
    size_t a = 0, b = s.size();
    for (;;) { if (a < b && s[a] == ' ') ++a; else if (b - a >= 3 && s.compare(a, 3, "\xE3\x80\x80") == 0) a += 3; else break; }
    for (;;) { if (b > a && s[b - 1] == ' ') --b; else if (b - a >= 3 && s.compare(b - 3, 3, "\xE3\x80\x80") == 0) b -= 3; else break; }
    if (a > 0 || b < s.size()) return std::string(s.substr(0, a)) + Tr(s.substr(a, b - a), depth + 1) + std::string(s.substr(b));
    // pieces joined in code ("房主（你）· " + status, name + " " + tier): each piece on its own, if any of them is known
    for (const std::string_view sep : {std::string_view("\xC2\xB7"), std::string_view("\xE3\x80\x80"), std::string_view(" ")}) {
        if (s.find(sep) == std::string_view::npos) continue;
        out.clear(); bool any = false;
        const bool dot = sep.size() == 2;   // «·» between translated Latin words gets a space each side ("Host (You) · Setting Up")
        const auto latin = [](char c) { return c != ' ' && static_cast<unsigned char>(c) < 0x80; };
        for (size_t p = 0;;) {
            const size_t q = s.find(sep, p);
            const std::string_view part = s.substr(p, q == std::string_view::npos ? std::string_view::npos : q - p);
            const std::string t = Tr(part, depth + 1);
            any |= t != part;
            if (dot && p > 0 && !t.empty() && latin(t.front())) out += ' ';
            out += t;
            if (q == std::string_view::npos) break;
            if (dot && !out.empty() && latin(out.back())) out += ' ';
            out += sep; p = q + sep.size();
        }
        if (any) return out;
    }
    return std::string(s);
}
}  // namespace detail

// Display text for `s` in the UI language (s itself when nothing matches). Results of template matches are cached.
inline std::string Tr(const char* s) {
    if (s == nullptr) return {};
    if (nri::Language() == nri::Lang::Zh || Plain(s)) return s;
    if (const char* hit = Exact(s)) return hit;
    static std::mutex lock;
    static std::unordered_map<std::string, std::string> cache;
    {   std::lock_guard<std::mutex> g(lock);
        const auto it = cache.find(s);
        if (it != cache.end()) return it->second; }
    std::string out = detail::Tr(s, 0);
    std::lock_guard<std::mutex> g(lock);
    if (cache.size() > 4096) cache.clear();   // numbers that change every frame
    cache.emplace(s, out);
    return out;
}
inline std::string Tr(const std::string& s) { return Tr(s.c_str()); }

}  // namespace abyss_i18n
