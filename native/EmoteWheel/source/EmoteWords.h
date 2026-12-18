#pragma once
// Team chat is peer-to-peer. Normalize and filter locally before sending or displaying.
#ifdef EMOTE_WORDS_FIXTURE
#include "TestWords.h"
#elif __has_include("EmoteWordsData.generated.h")
#include "EmoteWordsData.generated.h"
#else
namespace ew::words::data { inline constexpr const char* kChunks[] = {""}; }
#endif
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>
#pragma comment(lib, "Normaliz.lib")

namespace ew::words {

// Word separators. Whitespace is checked separately.
inline constexpr char32_t kSeparators[] = U" \t\n\r\u3000._-*\u00B7|/\\,\uFF0C\u3002\u3001~\uFF5E!\uFF01?\uFF1F:\uFF1A;\uFF1B\"\u201C\u201D'\u2018\u2019()\uFF08\uFF09[]\u3010\u3011<>\u300A\u300B\u300C\u300D\u300E\u300F\u2026\u2014=+#@&^%$`\u200B\u200C\u200D\u2060\uFEFF";

inline bool Utf8Next(std::string_view s, std::size_t& at, char32_t& c) noexcept {
    if (at >= s.size()) return false;
    const auto b = static_cast<unsigned char>(s[at]);
    const int n = b < 0x80 ? 1 : (b >> 5) == 6 ? 2 : (b >> 4) == 14 ? 3 : (b >> 3) == 30 ? 4 : 0;
    if (n == 0 || at + n > s.size()) { c = 0xFFFD; ++at; return true; }
    c = n == 1 ? b : n == 2 ? (b & 0x1F) : n == 3 ? (b & 0x0F) : (b & 0x07);
    for (int i = 1; i < n; ++i) c = (c << 6) | (static_cast<unsigned char>(s[at + i]) & 0x3F);
    at += n;
    return true;
}
inline void Utf8Put(std::string& out, char32_t c) {
    if (c < 0x80) out += static_cast<char>(c);
    else if (c < 0x800) { out += static_cast<char>(0xC0 | (c >> 6)); out += static_cast<char>(0x80 | (c & 0x3F)); }
    else if (c < 0x10000) { out += static_cast<char>(0xE0 | (c >> 12)); out += static_cast<char>(0x80 | ((c >> 6) & 0x3F)); out += static_cast<char>(0x80 | (c & 0x3F)); }
    else { out += static_cast<char>(0xF0 | (c >> 18)); out += static_cast<char>(0x80 | ((c >> 12) & 0x3F)); out += static_cast<char>(0x80 | ((c >> 6) & 0x3F)); out += static_cast<char>(0x80 | (c & 0x3F)); }
}

class Matcher {
public:
    struct Flat { std::vector<char32_t> chars; std::vector<std::size_t> where; };   // where = index of the source code point
    Matcher() { bits_.push_back(0); }   // node 0 = root

    void Add(std::string_view word, std::uint8_t bit) {
        const Flat f = Flatten(word);
        if (f.chars.empty()) return;
        std::uint32_t node = 0;
        for (const char32_t c : f.chars) {
            const std::uint64_t key = Key(node, c);
            auto it = building_.find(key);
            if (it == building_.end()) { it = building_.emplace(key, static_cast<std::uint32_t>(bits_.size())).first; bits_.push_back(0); }
            node = it->second;
        }
        if (bit == 1 && !(bits_[node] & 1)) ++count;
        bits_[node] |= bit;
    }
    void AddT2s(std::string_view pairs) {
        std::size_t at = 0; char32_t a = 0, b = 0;
        while (Utf8Next(pairs, at, a) && Utf8Next(pairs, at, b)) t2s_[a] = b;
    }
    // After every Add: the edges become one sorted array (looked up by binary search).
    void Seal() {
        edges_.assign(building_.begin(), building_.end());
        std::sort(edges_.begin(), edges_.end());
        building_.clear();
    }
    // Reads the generated list: word lines, `!` allowed phrases, `=` t2s pairs (t2s first, so words are flattened with it).
    void Load(const char* const* chunks, std::size_t chunkCount) {
        std::vector<std::string_view> lines;
        for (std::size_t i = 0; i < chunkCount; ++i) {
            std::string_view s(chunks[i]);
            while (!s.empty()) {
                const std::size_t end = s.find('\n');
                const std::string_view line = s.substr(0, end);
                if (!line.empty() && line[0] != '#') lines.push_back(line);
                if (end == std::string_view::npos) break;
                s.remove_prefix(end + 1);
            }
        }
        for (const auto l : lines) if (l[0] == '=') AddT2s(l.substr(1));
        for (const auto l : lines) if (l[0] != '=') Add(l[0] == '!' ? l.substr(1) : l, l[0] == '!' ? 2 : 1);
        Seal();
    }

    Flat Flatten(std::string_view text) const {
        Flat f; std::size_t at = 0, index = 0; char32_t c = 0;
        wchar_t one[2]{}, norm[32]{}, lower[64]{};
        while (Utf8Next(text, at, c)) {
            int n = 0;
            if (c < 0x80) { norm[0] = static_cast<wchar_t>(c >= 'A' && c <= 'Z' ? c + 32 : c); n = 1; }
            else {
                int len = 0;
                if (c >= 0x10000) { one[0] = static_cast<wchar_t>(0xD800 + ((c - 0x10000) >> 10)); one[1] = static_cast<wchar_t>(0xDC00 + ((c - 0x10000) & 0x3FF)); len = 2; }
                else { one[0] = static_cast<wchar_t>(c); len = 1; }
                n = NormalizeString(NormalizationKC, one, len, norm, 32);
                if (n <= 0) { std::copy(one, one + len, norm); n = len; }
                const int m = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, norm, n, lower, 64, nullptr, nullptr, 0);
                if (m > 0) { std::copy(lower, lower + m, norm); n = m; }
            }
            for (int i = 0; i < n; ++i) {
                char32_t d = norm[i];
                if (d >= 0xD800 && d < 0xDC00 && i + 1 < n) { d = 0x10000 + ((d - 0xD800) << 10) + (norm[i + 1] - 0xDC00); ++i; }
                if (const auto t = t2s_.find(d); t != t2s_.end()) d = t->second;
                if (Separator(d)) continue;
                f.chars.push_back(d); f.where.push_back(index);
            }
            ++index;
        }
        return f;
    }

    // Blocked (start, end) spans over the flat text, allowed phrases applied.
    std::vector<std::pair<std::size_t, std::size_t>> Hits(const Flat& f) const {
        std::vector<std::pair<std::size_t, std::size_t>> blocks, allows;
        for (std::size_t i = 0; i < f.chars.size(); ++i) {
            std::uint32_t node = 0;
            for (std::size_t j = i; j < f.chars.size(); ++j) {
                const std::uint64_t key = Key(node, f.chars[j]);
                const auto it = std::lower_bound(edges_.begin(), edges_.end(), std::pair<std::uint64_t, std::uint32_t>{key, 0});
                if (it == edges_.end() || it->first != key) break;
                node = it->second;
                if (bits_[node] & 1) blocks.emplace_back(i, j);
                if (bits_[node] & 2) allows.emplace_back(i, j);
            }
        }
        if (!allows.empty()) {
            std::erase_if(blocks, [&](const auto& b) { return std::any_of(allows.begin(), allows.end(), [&](const auto& a) { return a.first <= b.first && b.second <= a.second; }); });
        }
        return blocks;
    }
    // The first blocked word (as matched, UTF-8), or "".
    std::string First(std::string_view text) const {
        const Flat f = Flatten(text); const auto hits = Hits(f);
        std::string out;
        if (!hits.empty()) for (std::size_t k = hits[0].first; k <= hits[0].second; ++k) Utf8Put(out, f.chars[k]);
        return out;
    }
    // text with each blocked word's code points (and separators between them) turned into '*'.
    std::string Mask(std::string_view text) const {
        const Flat f = Flatten(text); const auto hits = Hits(f);
        if (hits.empty()) return std::string(text);
        std::vector<bool> hit;
        for (const auto& h : hits) {
            if (hit.size() <= f.where[h.second]) hit.resize(f.where[h.second] + 1, false);
            for (std::size_t k = f.where[h.first]; k <= f.where[h.second]; ++k) hit[k] = true;
        }
        std::string out; std::size_t at = 0, index = 0; char32_t c = 0;
        while (Utf8Next(text, at, c)) { if (index < hit.size() && hit[index]) out += '*'; else Utf8Put(out, c); ++index; }
        return out;
    }

    unsigned count = 0;   // distinct blocked words

private:
    static std::uint64_t Key(std::uint32_t node, char32_t c) noexcept { return (static_cast<std::uint64_t>(node) << 21) | (c & 0x1FFFFF); }
    static bool Separator(char32_t c) noexcept {
        for (const char32_t s : kSeparators) if (s == c && s) return true;
        if (c == 0x0B || c == 0x0C || (c >= 0x1C && c <= 0x1F) || c == 0x85 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) ||
            c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F) return true;   // the rest of Python's isspace()
        return false;
    }
    std::unordered_map<std::uint64_t, std::uint32_t> building_;
    std::vector<std::pair<std::uint64_t, std::uint32_t>> edges_;
    std::vector<std::uint8_t> bits_;
    std::unordered_map<char32_t, char32_t> t2s_;
};

// The built-in list, built on first use.
inline const Matcher& List() {
    static std::once_flag once;
    static Matcher m;
    std::call_once(once, [] { m.Load(data::kChunks, sizeof(data::kChunks) / sizeof(data::kChunks[0])); });
    return m;
}
inline bool Blocked(std::string_view text) { return !List().First(text).empty(); }
inline std::string Mask(std::string_view text) { return List().Mask(text); }

}  // namespace ew::words
