#pragma once
// Just enough JSON to read the launcher's list of active author packs and an author's emotes.json.
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace ew::json {
struct Value {
    enum class Kind { Null, Bool, Number, String, Array, Object } kind = Kind::Null;
    bool truth = false; double number = 0; std::string text;
    std::vector<Value> items; std::vector<std::string> keys; // object: keys[i] names items[i]
    const Value* Get(std::string_view key) const {
        if (kind == Kind::Object) for (std::size_t i = 0; i < keys.size(); ++i) if (keys[i] == key) return &items[i];
        return nullptr;
    }
    std::string Text(std::string_view key) const { const Value* v = Get(key); return v && v->kind == Kind::String ? v->text : std::string(); }
    bool True(std::string_view key) const { const Value* v = Get(key); return v && v->kind == Kind::Bool && v->truth; }
    // Whole numbers in [low, high] only; anything else gives 0.
    int Whole(std::string_view key, int low, int high) const {
        const Value* v = Get(key);
        if (!v || v->kind != Kind::Number || !(v->number >= low && v->number <= high)) return 0;
        const int whole = static_cast<int>(v->number); return whole == v->number ? whole : 0;
    }
};
class Reader {
    std::string_view s_; std::size_t at_ = 0;
    void Space() { while (at_ < s_.size() && (s_[at_] == ' ' || s_[at_] == '\t' || s_[at_] == '\r' || s_[at_] == '\n')) ++at_; }
    bool Take(char c) { Space(); if (at_ >= s_.size() || s_[at_] != c) return false; ++at_; return true; }
    bool Word(std::string_view w) { if (s_.substr(at_, w.size()) != w) return false; at_ += w.size(); return true; }
    bool Hex(unsigned& out) {
        if (at_ + 4 > s_.size()) return false;
        out = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = s_[at_++];
            const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0) return false;
            out = out * 16 + static_cast<unsigned>(d);
        }
        return true;
    }
    static void Utf8(std::string& out, unsigned c) {
        if (c < 0x80) out += static_cast<char>(c);
        else if (c < 0x800) { out += static_cast<char>(0xC0 | (c >> 6)); out += static_cast<char>(0x80 | (c & 63)); }
        else if (c < 0x10000) { out += static_cast<char>(0xE0 | (c >> 12)); out += static_cast<char>(0x80 | ((c >> 6) & 63)); out += static_cast<char>(0x80 | (c & 63)); }
        else { out += static_cast<char>(0xF0 | (c >> 18)); out += static_cast<char>(0x80 | ((c >> 12) & 63)); out += static_cast<char>(0x80 | ((c >> 6) & 63)); out += static_cast<char>(0x80 | (c & 63)); }
    }
    bool String(std::string& out) {
        if (!Take('"')) return false;
        while (at_ < s_.size()) {
            const char c = s_[at_++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c != '\\') { out += c; continue; }
            if (at_ >= s_.size()) return false;
            switch (const char e = s_[at_++]) {
            case '"': case '\\': case '/': out += e; break;
            case 'b': out += '\b'; break; case 'f': out += '\f'; break; case 'n': out += '\n'; break; case 'r': out += '\r'; break; case 't': out += '\t'; break;
            case 'u': {
                unsigned a = 0, b = 0; if (!Hex(a)) return false;
                if (a >= 0xD800 && a < 0xDC00) {
                    if (!Word("\\u") || !Hex(b) || b < 0xDC00 || b > 0xDFFF) return false;
                    a = 0x10000 + ((a - 0xD800) << 10) + (b - 0xDC00);
                } else if (a >= 0xDC00 && a < 0xE000) return false;
                Utf8(out, a); break; }
            default: return false;
            }
        }
        return false;
    }
    bool Read(Value& v, unsigned depth) {
        Space(); if (at_ >= s_.size() || depth > 32) return false;
        const char c = s_[at_];
        if (c == '"') { v.kind = Value::Kind::String; return String(v.text); }
        if (c == '{' || c == '[') {
            const bool object = c == '{'; const char end = object ? '}' : ']';
            v.kind = object ? Value::Kind::Object : Value::Kind::Array; ++at_;
            if (Take(end)) return true;
            do {
                if (object) { v.keys.emplace_back(); if (!String(v.keys.back()) || !Take(':')) return false; }
                v.items.emplace_back(); if (!Read(v.items.back(), depth + 1)) return false;
            } while (Take(','));
            return Take(end);
        }
        if (Word("true")) { v.kind = Value::Kind::Bool; v.truth = true; return true; }
        if (Word("false")) { v.kind = Value::Kind::Bool; return true; }
        if (Word("null")) return true;
        const std::size_t from = at_;
        while (at_ < s_.size() && std::string_view("+-.0123456789eE").find(s_[at_]) != std::string_view::npos) ++at_;
        const std::string digits(s_.substr(from, at_ - from)); char* end = nullptr;
        v.kind = Value::Kind::Number; v.number = std::strtod(digits.c_str(), &end);
        return !digits.empty() && end == digits.c_str() + digits.size();
    }
public:
    explicit Reader(std::string_view text) : s_(text) {}
    bool Document(Value& v) { if (!Read(v, 0)) return false; Space(); return at_ == s_.size(); }
};
inline bool Parse(std::string_view text, Value& out) { out = {}; return Reader(text).Document(out); }
}
