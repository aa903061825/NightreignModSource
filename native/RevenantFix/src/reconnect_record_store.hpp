#pragma once
// RevenantFixReconnect.ini holds one [Record_<steamId>] section per teammate
// ever met.  Win32 can only enumerate section names into a caller-sized buffer,
// so the title return used to refuse outright once about 340 teammates had
// instead: its size no longer matters, and stale teammates can be dropped in
// one rewrite.  Pure text functions here; file access is in the two below.
#include <cstdint>
#include <string>
#include <string_view>

namespace revenantfix::internal::reconnect_records {

struct Row {
  uint64_t steam_id = 0;
  uint64_t record_key = 0;
  uint64_t lobby_id = 0;
  uint32_t role = 0;
};

inline char Lower(char c) {
  return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
}
inline bool EqualsNoCase(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (Lower(a[i]) != Lower(b[i])) return false;
  }
  return true;
}
inline std::string_view Trim(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) {
    s.remove_suffix(1);
  }
  return s;
}
// Same values WriteIniU64Hex writes: optional 0x, then hex digits.
inline uint64_t ParseHex(std::string_view s) {
  if (s.size() > 2 && s[0] == '0' && Lower(s[1]) == 'x') s.remove_prefix(2);
  if (s.empty() || s.size() > 16) return 0;
  uint64_t value = 0;
  for (const char raw : s) {
    const char c = Lower(raw);
    if (c >= '0' && c <= '9') value = value << 4 | static_cast<uint64_t>(c - '0');
    else if (c >= 'a' && c <= 'f') value = value << 4 | static_cast<uint64_t>(c - 'a' + 10);
    else return 0;
  }
  return value;
}

// Calls visit(section_text, is_record, row) for every section in file order.
// Text before the first header is passed as a non-record section.
template <typename Visit>
void ForEachSection(std::string_view text, Visit&& visit) {
  constexpr std::string_view kPrefix = "Record_";
  size_t section_begin = 0;
  bool is_record = false;
  Row row{};
  size_t pos = 0;
  while (pos < text.size()) {
    const size_t newline = text.find('\n', pos);
    const size_t next = newline == std::string_view::npos ? text.size() : newline + 1;
    const std::string_view line = Trim(text.substr(pos,
        (newline == std::string_view::npos ? text.size() : newline) - pos));
    if (!line.empty() && line.front() == '[') {
      if (pos > section_begin) {
        visit(text.substr(section_begin, pos - section_begin), is_record, row);
      }
      section_begin = pos;
      row = Row{};
      const std::string_view name = line.substr(1);
      is_record = name.size() > kPrefix.size() &&
          EqualsNoCase(name.substr(0, kPrefix.size()), kPrefix);
    } else if (is_record) {
      const size_t equals = line.find('=');
      if (equals != std::string_view::npos) {
        const std::string_view key = Trim(line.substr(0, equals));
        const std::string_view value = Trim(line.substr(equals + 1));
        if (EqualsNoCase(key, "steamId")) row.steam_id = ParseHex(value);
        else if (EqualsNoCase(key, "recordKey")) row.record_key = ParseHex(value);
        else if (EqualsNoCase(key, "lobbyId")) row.lobby_id = ParseHex(value);
        else if (EqualsNoCase(key, "recordRole")) row.role = static_cast<uint32_t>(ParseHex(value));
      }
    }
    pos = next;
  }
  if (text.size() > section_begin) {
    visit(text.substr(section_begin), is_record, row);
  }
}

// Drops teammates that do not belong to keep_lobby.  Own records (any account
// on this PC) and every other section stay byte for byte.
inline std::string DropStaleTeammates(std::string_view text, uint64_t keep_lobby,
    uint32_t self_role, uint32_t* removed_out) {
  std::string out;
  out.reserve(text.size() < 65536 ? text.size() : 65536);
  uint32_t removed = 0;
  ForEachSection(text, [&](std::string_view section, bool is_record, const Row& row) {
    if (is_record && row.role != self_role &&
        (keep_lobby == 0 || row.lobby_id != keep_lobby)) {
      ++removed;
      return;
    }
    out.append(section);
  });
  if (removed_out != nullptr) *removed_out = removed;
  return out;
}

// Both expect the caller to hold BhrcStateFileGuard (shared / exclusive).
bool ReadStateText(const wchar_t* path, std::string* out);
bool ReplaceStateText(const wchar_t* path, std::string_view text);

}  // namespace revenantfix::internal::reconnect_records
