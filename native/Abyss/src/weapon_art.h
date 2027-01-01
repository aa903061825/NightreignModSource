// abyss_weapons.pak: every weapon's own menu picture, by EquipParamWeapon.iconId (not in this repository).
// Only the table is kept; one picture (about 8 KB) is read when asked for.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace weapon_art {

inline constexpr unsigned kSize = 160;
inline std::string Key(std::uint32_t icon) { return "FG_WEAPON_" + std::to_string(icon); }   // its sprite

class Pack {
public:
    bool Open(const std::wstring& path) {
        path_ = path; table_.clear();
        std::ifstream f(path, std::ios::binary | std::ios::ate); if (!f) return false;
        const std::uint64_t length = std::uint64_t(f.tellg()); f.seekg(0);
        char magic[4]; std::uint32_t h[3]{};
        if (length < 16 || !f.read(magic, 4) || !f.read(reinterpret_cast<char*>(h), 12) || memcmp(magic, "AWPI", 4) || h[0] != 1 || h[2] != kSize || h[1] > (length - 16) / sizeof(Entry)) return false;
        std::vector<Entry> t(h[1]);
        if (!f.read(reinterpret_cast<char*>(t.data()), std::streamsize(t.size() * sizeof(Entry)))) return false;
        for (size_t i = 0; i < t.size(); ++i)
            if (t[i].off > length || t[i].size > length - t[i].off || t[i].size < 1024 + 2 * kSize || t[i].size > 1024 + kSize * (kSize + 2) || (i && t[i - 1].icon >= t[i].icon)) return false;
        table_ = std::move(t); return true;
    }
    size_t Count() const { return table_.size(); }
    bool Has(std::uint32_t icon) const { const auto at = Find(icon); return at != table_.end() && at->icon == icon; }
    // 256 colours, then per row: the first pixel, how many, their colours. rgba: kSize x kSize.
    bool Read(std::uint32_t icon, std::vector<unsigned char>& rgba) const {
        const auto at = Find(icon); if (at == table_.end() || at->icon != icon) return false;
        std::ifstream f(path_, std::ios::binary); std::vector<unsigned char> b(at->size);
        if (!f || !f.seekg(at->off) || !f.read(reinterpret_cast<char*>(b.data()), std::streamsize(b.size()))) return false;
        rgba.assign(size_t(kSize) * kSize * 4, 0);
        size_t p = 1024;
        for (unsigned y = 0; y < kSize; ++y) {
            if (p + 2 > b.size()) return false;
            const unsigned first = b[p], n = b[p + 1]; p += 2;
            if (first + n > kSize || p + n > b.size()) return false;
            for (unsigned k = 0; k < n; ++k) memcpy(&rgba[(size_t(y) * kSize + first + k) * 4], &b[size_t(b[p + k]) * 4], 4);
            p += n;
        }
        return p == b.size();
    }
private:
    struct Entry { std::uint32_t icon, off, size; };
    std::vector<Entry>::const_iterator Find(std::uint32_t icon) const { return std::lower_bound(table_.begin(), table_.end(), icon, [](const Entry& e, std::uint32_t v) { return e.icon < v; }); }
    std::wstring path_;
    std::vector<Entry> table_;
};

}  // namespace weapon_art
