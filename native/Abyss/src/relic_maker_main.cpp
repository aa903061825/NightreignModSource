// EldenNR-RelicMaker.exe: 自制遗物 outside the game. A colour, three lines
// (ours by name, or any of the game's AttachEffects by ID), always
// 品阶 VI. 制作 appends the relic to <save>.inbox in the save's own format; Core takes it in the hub (TakeInbox, no mark =
// 自制). Saves: %APPDATA%\Nightreign\<steam id>\EldenNR-Relics-<lane>.txt. Text: Windows' own fonts, drawn on demand (no
// font files to ship). --shot FILE.bmp [--demo N] renders a preview and quits without touching any save. see FindSaves
// and Src below. 核心遗物 too (an engine and up to
// three of its 调律, each at a value of the player's choosing, the best by default; 品阶 = how many), and what Core's
// Legal() will turn down is marked 非常规 before it is made (Odd).
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <shellapi.h>
#include <shellscalingapi.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
#include "relic_model.h"
#include "abyss_i18n.generated.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "shcore.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

using namespace relic;
namespace {
// ---------------------------------------------------------------- look
struct Rgb { int r, g, b; };
ImU32 Col(Rgb c, float a = 1) { return IM_COL32(c.r, c.g, c.b, int(255 * std::clamp(a, 0.f, 1.f))); }
Rgb Mix(Rgb a, Rgb b, float t) { return {int(a.r + (b.r - a.r) * t), int(a.g + (b.g - a.g) * t), int(a.b + (b.b - a.b) * t)}; }
constexpr Rgb kColorRgb[4] = {{232, 96, 84}, {98, 152, 240}, {232, 196, 96}, {108, 204, 140}};
constexpr Rgb kGroupRgb[6] = {{236, 186, 110}, {130, 180, 236}, {170, 210, 170}, {190, 176, 236}, {214, 208, 194}, {250, 214, 130}};
constexpr Rgb kGame = {200, 190, 220}, kText = {236, 230, 216}, kDim = {150, 144, 162}, kGold = {226, 196, 128}, kVI = {255, 150, 96};
constexpr Rgb kOk = {150, 214, 160}, kBad = {238, 108, 92};
constexpr Rgb kCoreGold = {250, 214, 130}, kBane = {222, 150, 138}, kTuneDot = {214, 200, 150};   // as relic_ui's
constexpr Rgb kCoreGradeRgb[4] = {{200, 194, 182}, {206, 200, 188}, {118, 168, 242}, {186, 136, 248}};   // relic_ui GradeRgb 0..III
const char* const kColorWord[4] = {"红色", "蓝色", "黄色", "绿色"};
const char* const kSlotName[3] = {"特色", "词条", "词条"};
const Group kOrder[5] = {Group::Func, Group::Attack, Group::Defense, Group::Stats, Group::Other};
const char* const kGroupWord[7] = {"攻击力", "减伤率", "能力值", "其他", "特色", "核心遗物", "游戏词条"};

float S = 1;   // DPI scale
ImFont *gBody = nullptr, *gBold = nullptr;

Rgb Dot(int e) {
    const Effect& f = kEffects[size_t(e)];
    if (f.custom >= 0) return kGame;
    if (f.slot == 0 && f.colour >= 0 && f.colour < 4) return kColorRgb[f.colour];
    return kGroupRgb[int(GroupOf(f.kind))];
}
void Diamond(ImDrawList* d, ImVec2 c, float r, ImU32 col) {
    d->AddQuadFilled({c.x, c.y - r}, {c.x + r, c.y}, {c.x, c.y + r}, {c.x - r, c.y}, col);
}
void Text(ImDrawList* d, ImFont* f, float px, ImVec2 p, ImU32 col, const char* t, float alignX = 0) {   // p.y = the line's middle
    const ImVec2 sz = f->CalcTextSizeA(px * S, FLT_MAX, 0, t);
    d->AddText(f, px * S, {p.x - sz.x * alignX, p.y - sz.y * .5f}, col, t);
}
float TextW(ImFont* f, float px, const char* t) { return f->CalcTextSizeA(px * S, FLT_MAX, 0, t).x; }
std::string Clip(ImFont* f, float px, const char* t, float w) {
    if (TextW(f, px, t) <= w) return t;
    std::string s = t;
    while (!s.empty() && TextW(f, px, (s + "…").c_str()) > w) {   // drop one whole character
        while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80) s.pop_back();
        if (!s.empty()) s.pop_back();
    }
    return s + "…";
}
// up to two lines in w: broken after a "，" when both halves fit, else where the first fills; the second is cut short
std::vector<std::string> Wrap2(ImFont* f, float px, const char* t, float w, bool ascetic = false) {
    if (TextW(f, px, t) <= w) return {t};
    const std::string s = t;
    if (ascetic) {
        // Keep the effect and the per-orb condition intact on separate lines when possible.
        for (const char* sep : {"、", " per ", ". ", ", ", " "}) {
            for (size_t at = s.find(sep); at != std::string::npos; at = s.find(sep, at + 1)) {
                const size_t left = at + (*sep == ' ' ? 0 : *sep == '.' || *sep == ',' ? 1 : strlen(sep));
                const size_t right = at + (*sep == ' ' ? 1 : strlen(sep));
                if (TextW(f, px, s.substr(0, left).c_str()) <= w && TextW(f, px, s.c_str() + right) <= w)
                    return {s.substr(0, left), s.substr(right)};
            }
        }
    }
    size_t comma = std::string::npos;
    for (size_t at = s.find("，"); at != std::string::npos && TextW(f, px, s.substr(0, at + 3).c_str()) <= w; at = s.find("，", at + 3)) comma = at + 3;
    if (comma != std::string::npos && TextW(f, px, s.c_str() + comma) <= w) return {s.substr(0, comma), s.substr(comma)};
    size_t cut = 0;
    for (size_t i = 0; i < s.size();) {
        size_t n = i + 1;
        while (n < s.size() && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) ++n;
        if (TextW(f, px, s.substr(0, n).c_str()) > w) break;
        cut = i = n;
    }
    return {s.substr(0, cut), Clip(f, px, s.c_str() + cut, w)};
}

// ---------------------------------------------------------------- the saves
// Core keeps <Steam save folder>\EldenNR-Relics-<lane>.txt (lane = nrsc's save_file_extension, "local" without nrsc), or the
// same name next to itself when Steam has no save folder. Identify saves by their extension.
// A game save can receive an inbox before the first relic file exists.
struct Save { std::wstring path; std::string name, acct, when; ULONGLONG t = 0; int relics = 0, pending = 0; };
std::string Narrow(const std::wstring& w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(size_t(n), '\0'); WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), s.data(), n, nullptr, nullptr); return s;
}
std::vector<std::wstring> Dirs(const std::wstring& base) {
    std::vector<std::wstring> out;
    WIN32_FIND_DATAW d{}; HANDLE h = FindFirstFileW((base + L"*").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return out;
    do if ((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && d.cFileName[0] != L'.') out.push_back(d.cFileName); while (FindNextFileW(h, &d));
    FindClose(h); return out;
}
template <class F> void Files(const std::wstring& pattern, F f) {
    WIN32_FIND_DATAW d{}; HANDLE h = FindFirstFileW(pattern.c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) f(d); while (FindNextFileW(h, &d));
    FindClose(h);
}
bool SafeLane(const std::wstring& s) {
    if (s.empty() || s.size() > 64) return false;
    for (wchar_t c : s) if (!((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9'))) return false;
    return true;
}
int CountRelics(const std::wstring& path) {   // records: "r ..." (relic) and "c ..." (核心遗物)
    FILE* f = nullptr; if (_wfopen_s(&f, path.c_str(), L"rb") || !f) return 0;
    int n = 0; char line[512];
    while (fgets(line, sizeof line, f)) if ((line[0] == 'r' || line[0] == 'c') && line[1] == ' ') ++n;
    fclose(f); return n;
}
std::wstring Wide(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), L'\0'); MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), w.data(), n); return w;
}
ULONGLONG Ticks(const FILETIME& ft) { return (ULONGLONG(ft.dwHighDateTime) << 32) | ft.dwLowDateTime; }
bool IsDir(const std::wstring& p) { const DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
std::map<std::wstring, std::string> SteamNames() {   // steam id -> 昵称, from Steam's loginusers.vdf
    std::map<std::wstring, std::string> out;
    wchar_t sp[MAX_PATH]{}; DWORD n = sizeof sp;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, nullptr, sp, &n)) return out;
    FILE* f = nullptr; if (_wfopen_s(&f, (std::wstring(sp) + L"\\config\\loginusers.vdf").c_str(), L"rb") || !f) return out;
    std::string s; char b[4096]; for (size_t r; (r = fread(b, 1, sizeof b, f)) > 0;) s.append(b, r); fclose(f);
    std::vector<std::string> tok;   // the quoted strings, in order
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '"') continue;
        std::string t;
        for (++i; i < s.size() && s[i] != '"'; ++i) t += s[i] == '\\' && i + 1 < s.size() ? s[++i] : s[i];
        tok.push_back(t);
    }
    std::string id;
    for (size_t i = 0; i < tok.size(); ++i) {
        if (tok[i].size() == 17 && strspn(tok[i].c_str(), "0123456789") == 17) id = tok[i];
        else if (tok[i] == "PersonaName" && i + 1 < tok.size() && !id.empty()) out[Wide(id)] = tok[++i];
    }
    return out;
}
std::vector<Save> FindSaves() {
    std::vector<Save> out;
    const auto names = SteamNames();
    auto add = [&](const std::wstring& dir, const std::wstring& lane, const FILETIME& ft, const std::string& acct) {
        const std::wstring path = dir + L"EldenNR-Relics-" + lane + L".txt";
        for (Save& s : out) if (!_wcsicmp(s.path.c_str(), path.c_str())) { s.t = std::max(s.t, Ticks(ft)); return; }
        Save s; s.path = path; s.acct = acct; s.t = Ticks(ft);
        s.relics = CountRelics(path); s.pending = CountRelics(path + L".inbox");
        s.name = lane == L"local" ? "默认" : Narrow(lane);
        out.push_back(s);
    };
    auto relicFiles = [&](const std::wstring& dir, const std::string& acct) {
        Files(dir + L"EldenNR-Relics-*.txt", [&](const WIN32_FIND_DATAW& f) {
            const std::wstring n = f.cFileName;
            if (n.size() <= 19 || _wcsicmp(n.c_str() + n.size() - 4, L".txt")) return;
            const std::wstring lane = n.substr(15, n.size() - 19);
            if (SafeLane(lane)) add(dir, lane, f.ftLastWriteTime, acct);
        });
    };
    wchar_t app[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"APPDATA", app, MAX_PATH)) {
        const std::wstring base = std::wstring(app) + L"\\Nightreign\\";
        for (const auto& id : Dirs(base)) {
            const std::wstring dir = base + id + L"\\";
            const auto nm = names.find(id);
            const std::string acct = nm != names.end() ? nm->second : Narrow(id.size() > 4 ? id.substr(id.size() - 4) : id);
            relicFiles(dir, acct);
            Files(dir + L"NR0000.*", [&](const WIN32_FIND_DATAW& f) {
                const std::wstring ext = f.cFileName + 7;   // after "NR0000."; backups (.bak) are not lanes
                const std::wstring lane = _wcsicmp(ext.c_str(), L"sl2") ? ext : L"local";
                if (SafeLane(lane)) add(dir, lane, f.ftLastWriteTime, acct);
            });
        }
    }
    // Core's fallback (no Steam save folder): next to Core, somewhere above this exe
    wchar_t exe[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, exe, MAX_PATH)) {
        std::wstring dir = exe;
        for (int up = 0; up < 4; ++up) {
            const size_t cut = dir.find_last_of(L'\\', dir.size() >= 2 ? dir.size() - 2 : 0);
            if (cut == std::wstring::npos) break;
            dir.resize(cut + 1);
            relicFiles(dir, "本地");
        }
    }
    for (Save& s : out) {
        FILETIME ft{DWORD(s.t), DWORD(s.t >> 32)};
        SYSTEMTIME st{}, lt{}; FileTimeToSystemTime(&ft, &st); SystemTimeToTzSpecificLocalTime(nullptr, &st, &lt);
        char when[32]; sprintf_s(when, "%02u-%02u %02u:%02u", lt.wMonth, lt.wDay, lt.wHour, lt.wMinute); s.when = when;
    }
    std::sort(out.begin(), out.end(), [](const Save& a, const Save& b) { return a.t > b.t; });   // the last played first
    return out;
}
// one relic in the save's own line format; uid / got 0 (Core gives them), flags 0 (no mark)
std::string RecLine(int colour, const int (&line)[3]) {
    std::string s = "r 0 " + std::to_string(colour) + " 6 0 0";
    for (int e : line) {
        s += ' ';
        if (e < 0) { s += "-:0"; continue; }
        const Effect& f = kEffects[size_t(e)];
        if (f.custom >= 0) s += "ae" + std::to_string(relic_custom::kRow[f.custom].ae) + ":0";
        else s += std::string(relic_cat_ui::kLine[f.line].fid) + ":" + std::to_string(relic_cat_ui::VarToStored(relic_cat_ui::kLine[f.line].fid, unsigned(e - gLineBase[size_t(f.line)])));   // the file's class numbers
    }
    return s + "\n";
}
// a 核心遗物: "c uid engine 品阶 flags got tune:step x3" - the 调律 first, "-1:0" for the rest (Core's Legal wants them so)
std::string CoreLine(int engine, const int (&tune)[3], const int (&step)[3]) {
    std::string t; int n = 0;
    for (int i = 0; i < 3; ++i) if (tune[i] >= 0) { t += ' ' + std::to_string(tune[i]) + ':' + std::to_string(tune_rank::Store(tune[i], step[i])); ++n; }
    for (int i = n; i < 3; ++i) t += " -1:0";
    return "c 0 " + std::to_string(engine) + ' ' + std::to_string(n) + " 0 0" + t + "\n";
}
// ---- 调律
const char* MakerText(const char* key) {
    static constexpr nri::Entry labels[] = {
        {"存档", "Save", "存檔", "セーブ"},
        {" 件", " relics", " 件", "個"},
        {"待入库 ", "Pending ", "待入庫 ", "未受取 "},
        {"制作", "Create", "製作", "作成"},
    };
    return nri::Lookup(nri::Lookup(key, labels), kAbyssI18n);
}
bool Reworked(int e) { return e == kPeak || e == kEarly || e == kThin || e == kGamble; }
const char* TuneWords(int t, const char* text) {
    return (Reworked(relic_cat_ui::kTune[t].engine) || t == 22 || t == 30 || t == 31) ? nri::Lookup(text, kAbyssI18n) : text;
}
int Steps(int t) { const auto& T = relic_cat_ui::kTune[t]; return T.step > 0 ? int(std::lround((T.hi - T.lo) / T.step)) : 0; }
int BestStep(int t) { return strcmp(relic_cat_ui::kTune[t].unit, "N") ? Steps(t) : 0; }   // "N" (every N / from level N): fewer is better
std::string TuneValue(int t, int step) {   // as the relic shows it ("+8%", "1个"); an "N" one: its number
    const int e = TuneEffect(t, step);
    if (e < 0) return "";
    const Effect& f = kEffects[size_t(e)];
    if (t == 32) return "";
    if (!f.fmt) { char b[16]; snprintf(b, sizeof b, "%g", double(f.v[0])); return b; }
    return Fmt(f.fmt, f.v[0]);
}
struct Words { std::string text, value; };
Words TuneRange(int t) {   // the list: its words and range (relic_ui TuneRange, the range kept apart)
    const auto& T = relic_cat_ui::kTune[t];
    auto num = [](float v) { char b[16]; snprintf(b, sizeof b, "%g", double(std::round(v * 10) / 10)); return std::string(b); };
    std::string r = num(T.lo);
    if (T.hi != T.lo) r += "～" + num(T.hi);
    const std::string u = T.unit;
    if (u == "N") { std::string s = TuneWords(t, T.text); const size_t n = s.find('N'); if (n != std::string::npos) s.replace(n, 1, r); return {s, ""}; }
    if (u == "%") return {TuneWords(t, T.text), std::string(strstr(T.text, "减少") ? "-" : "+") + r + "%"};
    if (u == "%/层") return {T.text, "+" + r + "%/层"};
    if (u == "级") return {TuneWords(t, T.text), "+" + r};
    if (u == "个") return {T.text, r + " 个"};
    return {TuneWords(t, T.text), r};
}
bool Append(const std::wstring& save, const std::string& text) {
    HANDLE h = CreateFileW((save + L".inbox").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD n = 0; const bool ok = WriteFile(h, text.data(), DWORD(text.size()), &n, nullptr) && n == text.size();
    CloseHandle(h); return ok;
}

// ---------------------------------------------------------------- the page
// the list shows ours and every AttachEffect the game has (relic_custom, gen/build_custom.py), filtered by source and by the
// 特色's colour; digits find the game's lines by ID (exact first), Enter puts an exact ID in the lit slot; hovering one of
// ours shows I..VI and its description.
enum Src { kSrcAll, kSrcPool, kSrcOff, kSrcGame, kSrcs };
const char* const kSrcWord[kSrcs] = {"全部", "遗物池", "不进池", "游戏词条"};
constexpr int kGameHead = 6;   // the game's lines' heading (after kGroupWord's six)
struct Maker {
    std::vector<Save> saves; int save = 0;
    int colour = 0, slot = 0, line[3] = {-1, -1, -1};
    bool core = false; int engine = 0, tune[3] = {-1, -1, -1}, step[3] = {};   // 核心遗物
    char query[64] = {};
    int src = kSrcAll, hue = -1;   // hue: only 特色 of that colour
    int count[kSrcs] = {};
    std::string status; bool statusOk = true; double statusAt = -10;
    std::string rowsKey; std::vector<int> rows;   // effect; -1 - g = a group's heading
    bool demo = false; int demoTip = -1;   // --demo 9: a line's tooltip, shown without the mouse
    bool demoList = false;                 // --demo 13: the 存档 list open

    void Count() {   // lines, not rows: a line with variants (属性 / 异常状态 ...) counts once
        int last = -1;
        for (int e = 1; e < gCustomBase; ++e) {
            const Effect& f = kEffects[size_t(e)];
            if (!f.pick || f.kind == Kind::Tune || f.line == last) continue;
            last = f.line; ++count[f.pool ? kSrcPool : kSrcOff];
        }
        count[kSrcGame] = int(relic_custom::kRows) - 2;   // rows 0 and 999999999 are the list's ends, not lines
        count[kSrcAll] = count[kSrcPool] + count[kSrcOff] + count[kSrcGame];
    }
    static bool Digits(const char* q) { const size_t n = strlen(q); return n && n <= 10 && strspn(q, "0123456789") == n; }
    static bool GameRow(unsigned c) { return relic_custom::kRow[c].ae != 0 && relic_custom::kRow[c].ae != 999999999u; }
    static int GameLine(const char* q) {   // the game's line whose ID is q (digits only), -1 none
        if (!Digits(q)) return -1;
        const unsigned long long id = strtoull(q, nullptr, 10);
        const auto* end = relic_custom::kRow + relic_custom::kRows;
        const auto* it = std::lower_bound(relic_custom::kRow, end, id, [](const relic_custom::Row& r, unsigned long long v) { return r.ae < v; });
        return it != end && it->ae == id && GameRow(unsigned(it - relic_custom::kRow)) ? gCustomBase + int(it - relic_custom::kRow) : -1;
    }
    static std::string Lower(const char* s) { std::string t = s; for (char& c : t) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a'); return t; }
    const std::vector<int>& Rows() {
        const std::string key = std::string(query) + '\x01' + char('0' + src) + char('0' + hue + 1);
        if (rowsKey == key) return rows;
        rowsKey = key; rows.clear();
        const std::string q = Lower(query);
        const bool digits = Digits(query);
        const int exact = GameLine(query);
        if (exact >= 0 && (src == kSrcAll || src == kSrcGame) && hue < 0) rows.push_back(exact);
        if (src != kSrcGame) for (const Group gq : kOrder) {
            if (hue >= 0 && gq != Group::Func) continue;
            bool head = false;
            for (int e = 1; e < gCustomBase; ++e) {
                const Effect& f = kEffects[size_t(e)];
                if (!f.pick || f.kind == Kind::Tune || GroupOf(f.kind) != gq) continue;
                if ((src == kSrcPool && !f.pool) || (src == kSrcOff && f.pool)) continue;
                if (hue >= 0 && f.colour != hue) continue;
                if (!q.empty() && Lower(f.text).find(q) == std::string::npos) continue;
                if (!head && q.empty()) { rows.push_back(-1 - int(gq)); head = true; }
                rows.push_back(e);
            }
        }
        if ((src == kSrcAll || src == kSrcGame) && hue < 0) {
            bool head = false;
            for (unsigned c = 0; c < relic_custom::kRows; ++c) {
                if (!GameRow(c)) continue;
                const int e = gCustomBase + int(c);
                if (e == exact) continue;
                if (digits ? std::to_string(relic_custom::kRow[c].ae).find(query) == std::string::npos
                           : !q.empty() && Lower(relic_custom::kRow[c].name).find(q) == std::string::npos) continue;
                if (!head && q.empty()) { rows.push_back(-1 - kGameHead); head = true; }
                rows.push_back(e);
            }
        }
        return rows;
    }
    // hovering a line: ours show the value at I..VI (once when they are all the same) and the description; the game's only
    // show their name when it is cut short
    static void Tip(int e, bool clipped) {
        const Effect& f = kEffects[size_t(e)];
        std::string vals; const char* desc = nullptr;
        if (f.custom < 0) {
            desc = f.line >= 0 ? relic_cat_ui::kLine[f.line].desc : nullptr;
            std::string first; bool same = true;
            for (int g = 1; g <= kGrades; ++g) {
                const std::string v = ValueText(e, g);
                if (v.empty()) continue;
                if (first.empty()) first = v; else if (v != first) same = false;
                vals += std::string(vals.empty() ? "" : "　") + kGradeName[g] + " " + v;
            }
            if (same) vals = first;
        }
        if (!clipped && vals.empty() && !desc) return;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {12 * S, 9 * S});
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 5 * S});
        if (ImGui::BeginTooltip()) {
            ImGui::PushTextWrapPos(460 * S);
            ImGui::TextUnformatted(f.text);
            if (!vals.empty()) ImGui::TextColored(ImColor(Col(Mix(kText, kVI, .5f))), "%s", vals.c_str());
            if (desc) ImGui::TextColored(ImColor(Col(kDim)), "%s", desc);
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
        ImGui::PopStyleVar(2);
    }
    void Put(int e) {
        line[slot] = e;
        const Effect& f = kEffects[size_t(e)];
        if (slot == 0 && f.custom < 0 && f.slot == 0 && f.colour >= 0 && f.colour < 4) colour = f.colour;   // a coloured 特色 brings its colour
        for (int k = 1; k <= 2; ++k) { const int s = (slot + k) % 3; if (line[s] < 0) { slot = s; break; } }
    }
    int Tunes() const { return int(tune[0] >= 0) + int(tune[1] >= 0) + int(tune[2] >= 0); }
    bool Any() const { return core ? Tunes() > 0 : line[0] >= 0 || line[1] >= 0 || line[2] >= 0; }
    void PutTune(int t) {
        for (int k = 0; k < 3; ++k) if (tune[k] == t) return;   // once each
        tune[slot] = t; step[slot] = BestStep(t);
        for (int k = 1; k <= 2; ++k) { const int s = (slot + k) % 3; if (tune[s] < 0) { slot = s; break; } }
    }
    // what Core's Legal() (RelicSystem.h) turns down, judged on the same catalog (Core's and Abyss's carry the same fields):
    // the relic is then 非常规 (自制 or not, the room's 非常规遗物失效 stops it)
    bool Odd() const {
        if (core) {
            std::uint64_t seen = 0;   // 32 调律 (one bit each; 64 room)
            static_assert(relic_cat_ui::kTunes <= 64);
            for (int i = 0; i < 3; ++i) {
                const int t = tune[i]; if (t < 0) continue;
                if (relic_cat_ui::kTune[t].engine != engine || ((seen >> t) & 1) || step[i] < 0 || step[i] > Steps(t)) return true;
                seen |= std::uint64_t{1} << t;
            }
            return false;
        }
        int li[3];
        for (int s = 0; s < 3; ++s) {
            const int e = line[s];
            if (e < 0 || kEffects[size_t(e)].custom >= 0 || kEffects[size_t(e)].line < 0) return true;   // empty, or the game's
            li[s] = kEffects[size_t(e)].line;
            const auto& L = relic_cat_ui::kLine[li[s]];
            const int var = e - gLineBase[size_t(li[s])];
            if (!((L.slots >> (s ? 1 : 0)) & 1) || !((L.grades >> (kGrades - 1)) & 1) || var < 0 || var >= std::max<int>(L.nvar, 1)) return true;
        }
        if (li[0] == li[1] || li[0] == li[2] || li[1] == li[2]) return true;
        const auto &f = relic_cat_ui::kLine[li[0]], &a = relic_cat_ui::kLine[li[1]], &b = relic_cat_ui::kLine[li[2]];
        return (a.budget && b.budget) || f.colour != colour;   // one attack number at most; the colour is the 特色's
    }
    void Say(const char* t, bool ok) { status = t; statusOk = ok; statusAt = double(GetTickCount64()) / 1000; }
    void Craft() {
        if (!Any()) return;
        if (saves.empty()) { Say("找不到存档", false); return; }
        if (demo) { Say("制作完成", true); return; }
        if (!Append(saves[size_t(save)].path, core ? CoreLine(engine, tune, step) : RecLine(colour, line))) { Say("无法写入", false); return; }
        ++saves[size_t(save)].pending;
        Say("制作完成", true);
    }
    double recountAt = 0;
    void Recount() {   // the shown save, every 2 s: Core empties the inbox at the roundtable
        const double now = double(GetTickCount64()) / 1000;
        if (demo || saves.empty() || now - recountAt < 2) return;
        recountAt = now;
        Save& s = saves[size_t(save)];
        s.relics = CountRelics(s.path); s.pending = CountRelics(s.path + L".inbox");
    }
    void Frame(ImVec2 size);
};

bool Button(ImDrawList* d, const char* id, ImVec2 p, ImVec2 sz, const char* label, bool on) {
    ImGui::SetCursorScreenPos(p);
    const bool hit = ImGui::InvisibleButton(id, sz) && on;
    const bool hov = ImGui::IsItemHovered() && on, held = ImGui::IsItemActive() && on;
    d->AddRectFilled(p, {p.x + sz.x, p.y + sz.y}, Col({40, 30, 58}, held ? .95f : hov ? .85f : .6f), 4 * S);
    d->AddRect(p, {p.x + sz.x, p.y + sz.y}, Col(kGold, on ? (hov ? .95f : .6f) : .2f), 4 * S, 0, 1.2f * S);
    Text(d, gBold, 21, {p.x + sz.x * .5f, p.y + sz.y * .5f}, Col(on ? (hov ? kText : kGold) : kDim), label, .5f);
    return hit;
}

void Maker::Frame(ImVec2 size) {
    ImGui::SetNextWindowPos({0, 0}); ImGui::SetNextWindowSize(size);
    ImGui::Begin("##maker", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground |
                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilledMultiColor({0, 0}, size, Col({16, 13, 28}), Col({22, 16, 38}), Col({12, 10, 20}), Col({10, 9, 16}));
    const float m = 40 * S, top = 34 * S;
    // 存档: the last played; a list when there are several (the window's title already says 自制遗物)
    Text(d, gBody, 19, {m, top + 6 * S}, Col(kDim), core ? MakerText("存档") : "存档");
    const float sx = m + 64 * S;
    Recount();
    bool accts = false;
    for (const Save& s : saves) if (s.acct != saves[0].acct) { accts = true; break; }
    auto row = [&](ImDrawList* dl, float x, float y, const Save& s) {   // 包　账号　时间　件数　待入库
        Text(dl, gBody, 18, {x, y}, Col(kText), Clip(gBody, 18, s.name.c_str(), 212 * S).c_str()); x += 226 * S;
        if (accts) { Text(dl, gBody, 18, {x, y}, Col(kDim), Clip(gBody, 18, s.acct.c_str(), 100 * S).c_str()); x += 114 * S; }
        Text(dl, gBody, 18, {x, y}, Col(kDim), s.when.c_str()); x += 116 * S;
        Text(dl, gBody, 18, {x, y}, Col(kDim), (std::to_string(s.relics) + (core ? MakerText(" 件") : " 件")).c_str()); x += 66 * S;
        if (s.pending) Text(dl, gBody, 18, {x, y}, Col(kGold), ((core ? MakerText("待入库 ") : "待入库 ") + std::to_string(s.pending)).c_str());
    };
    if (saves.empty()) Text(d, gBody, 19, {sx, top + 6 * S}, Col(kBad), "找不到存档");
    else if (saves.size() == 1) row(d, sx + 10 * S, top + 6 * S, saves[0]);
    else {
        const ImVec2 at = {sx, top + 6 * S - ImGui::GetFrameHeight() * .5f};
        ImGui::SetCursorScreenPos(at);
        ImGui::SetNextItemWidth((accts ? 640 : 526) * S);
        if (demoList) { ImGui::PushID("##save"); ImGui::OpenPopup("##ComboPopup"); ImGui::PopID(); demoList = false; }
        if (ImGui::BeginCombo("##save", "", ImGuiComboFlags_HeightLarge)) {
            for (int i = 0; i < int(saves.size()); ++i) {
                ImGui::PushID(i);
                if (ImGui::Selectable("##s", i == save, 0, {0, 30 * S})) { save = i; recountAt = 0; }
                const ImVec2 r = ImGui::GetItemRectMin();
                row(ImGui::GetWindowDrawList(), r.x + 10 * S, r.y + 15 * S, saves[size_t(i)]);
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        row(d, at.x + 10 * S, top + 6 * S, saves[size_t(save)]);
    }
    d->AddLine({m, top + 34 * S}, {size.x - m, top + 34 * S}, Col({200, 190, 235}, .3f), 1);

    const float lx = m, lw = 470 * S, rx = lx + lw + 50 * S, rw = size.x - m - rx, y0 = top + 74 * S, yc = y0 + 56 * S;
    // 遗物 / 核心遗物
    {
        float x = lx;
        for (int k = 0; k < 2; ++k) {
            const char* label = MakerText(k ? "核心遗物" : "遗物");
            const float w = TextW(gBold, 21, label);
            ImGui::SetCursorScreenPos({x - 10 * S, y0 - 20 * S});
            char id[8]; sprintf_s(id, "##m%d", k);
            if (ImGui::InvisibleButton(id, {w + 20 * S, 40 * S}) && core != bool(k)) { core = k != 0; slot = 0; }
            const bool hov = ImGui::IsItemHovered(), on = core == bool(k);
            Text(d, gBold, 21, {x, y0}, Col(on ? kText : hov ? Mix(kDim, kText, .5f) : kDim), label);
            if (on) d->AddLine({x, y0 + 19 * S}, {x + w, y0 + 19 * S}, Col(k ? kCoreGold : kGold, .9f), 2 * S);
            x += w + 40 * S;
        }
    }
    auto pill = [&](const char* id, ImVec2 p, ImVec2 sz, bool on, bool& hov) {
        ImGui::SetCursorScreenPos(p);
        const bool hit = ImGui::InvisibleButton(id, sz);
        hov = ImGui::IsItemHovered();
        if (on || hov) d->AddRectFilled(p, {p.x + sz.x, p.y + sz.y}, Col({70, 56, 110}, on ? .55f : .25f), sz.y * .5f);
        if (on) d->AddRect(p, {p.x + sz.x, p.y + sz.y}, Col({190, 170, 250}, .6f), sz.y * .5f, 0, 1.2f * S);
        return hit;
    };
    if (!core) {   // 颜色
        Text(d, gBody, 19, {lx, yc}, Col(kDim), "颜色");
        for (int c = 0; c < 4; ++c) {
            const ImVec2 p = {lx + 64 * S + c * 100 * S, yc - 17 * S}, sz = {90 * S, 34 * S};
            char id[8]; sprintf_s(id, "##c%d", c);
            bool hov = false;
            if (pill(id, p, sz, c == colour, hov)) colour = c;
            Diamond(d, {p.x + 20 * S, p.y + sz.y * .5f}, 6 * S, Col(kColorRgb[c]));
            Text(d, gBody, 19, {p.x + 34 * S, p.y + sz.y * .5f}, Col(c == colour || hov ? kText : kDim), kColorWord[c]);
        }
    } else {   // the engine: its 调律 go with it
        const float gap = 4 * S;
        const bool two = nri::Language() == nri::Lang::En || nri::Language() == nri::Lang::Ja;
        const int cols = two ? 4 : kEngineCount;
        const float w = (lw - (cols - 1) * gap) / static_cast<float>(cols);
        for (int k = 0; k < kEngineCount; ++k) {
            const ImVec2 p = {lx + (k % cols) * (w + gap), yc + (two ? (k / cols) * 34 - 29.f : -17.f) * S}, sz = {w, (two ? 30 : 34) * S};
            char id[8]; sprintf_s(id, "##e%d", k);
            bool hov = false;
            if (pill(id, p, sz, k == engine, hov) && k != engine) { engine = k; for (int i = 0; i < 3; ++i) tune[i] = -1; slot = 0; }
            Text(d, gBody, 18, {p.x + w * .5f, p.y + sz.y * .5f}, Col(k == engine ? kCoreGold : hov ? kText : kDim), MakerText(kEngines[k].name), .5f);
        }
    }
    // the three slots: the lit one takes the next line from the list; right click clears; a 调律's value steps with ‹ ›
    for (int s = 0; s < 3; ++s) {
        const ImVec2 p = {lx, yc + 46 * S + s * 78 * S}, sz = {lw, 68 * S};
        const float cy = p.y + sz.y * .5f;
        // ‹ › first, so they take the hover from the slot under them
        const int t = core ? tune[s] : -1, n = t >= 0 ? Steps(t) : 0;
        const float aw = 26 * S, right = p.x + sz.x - 8 * S;
        float tvw = 0, tvx = 0; bool aHov[2] = {}, aCan[2] = {};
        if (t >= 0) {
            tvw = std::max(TextW(gBody, 18, TuneValue(t, 0).c_str()), TextW(gBody, 18, TuneValue(t, n).c_str()));
            tvx = n > 0 ? right - aw - 4 * S - tvw * .5f : right - 14 * S - tvw * .5f;
        }
        if (n > 0) for (int k = 0; k < 2; ++k) {
            ImGui::SetCursorScreenPos({k ? right - aw : tvx - tvw * .5f - 4 * S - aw, p.y});
            char id[8]; sprintf_s(id, "##a%d%d", s, k);
            aCan[k] = k ? step[s] < n : step[s] > 0;
            if (ImGui::InvisibleButton(id, {aw, sz.y}) && aCan[k]) step[s] += k ? 1 : -1;
            aHov[k] = ImGui::IsItemHovered();
        }
        ImGui::SetCursorScreenPos(p);
        char id[8]; sprintf_s(id, "##s%d", s);
        if (ImGui::InvisibleButton(id, sz, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight)) {
            if (ImGui::IsMouseReleased(ImGuiMouseButton_Right)) (core ? tune[s] : line[s]) = -1;
            slot = s;
        }
        const bool hov = ImGui::IsItemHovered() || aHov[0] || aHov[1], on = s == slot;
        d->AddRectFilled(p, {p.x + sz.x, p.y + sz.y}, Col({12, 10, 22}, on ? .85f : .55f), 3 * S);
        d->AddRect(p, {p.x + sz.x, p.y + sz.y}, on ? Col({235, 228, 255}, .85f) : Col({255, 255, 255}, hov ? .35f : .14f), 3 * S, 0, (on ? 1.6f : 1.f) * S);
        if (core) {   // no label (the list says 调律): the words get the room, on two lines when long
            if (t < 0) { Text(d, gBody, 20, {p.x + 40 * S, cy}, Col(kDim, .5f), "—"); continue; }
            const char* words = TuneWords(t, kEffects[size_t(TuneEffect(t, step[s]))].text);
            for (int k = 0; k < (n > 0 ? 2 : 0); ++k) {
                const float ax = k ? right - aw * .5f : tvx - tvw * .5f - 4 * S - aw * .5f, r = 5.5f * S;
                const ImU32 c = Col(kCoreGold, aCan[k] ? (aHov[k] ? 1.f : .55f) : .15f);
                if (k) d->AddTriangleFilled({ax - r * .55f, cy - r}, {ax - r * .55f, cy + r}, {ax + r * .75f, cy}, c);
                else d->AddTriangleFilled({ax + r * .55f, cy - r}, {ax + r * .55f, cy + r}, {ax - r * .75f, cy}, c);
            }
            Text(d, gBody, 18, {tvx, cy}, Col(Mix(kText, kCoreGold, .5f)), TuneValue(t, step[s]).c_str(), .5f);
            const float tx = p.x + 42 * S, tw = tvx - tvw * .5f - (n > 0 ? aw + 14 * S : 16 * S) - tx;
            Diamond(d, {p.x + 24 * S, cy}, 5 * S, Col(kTuneDot));
            const auto ls = Wrap2(gBody, 19, words, tw, Reworked(engine) || t == 22 || t == 30);
            for (size_t i = 0; i < ls.size(); ++i) Text(d, gBody, 19, {tx, ls.size() > 1 ? cy + (i ? 12 : -12) * S : cy}, Col(kText), ls[i].c_str());
            if (ImGui::IsItemHovered() && !ls.back().empty() && ls.back().size() >= 3 && ls.back().compare(ls.back().size() - 3, 3, "…") == 0 && ImGui::BeginTooltip()) {
                ImGui::TextUnformatted(words); ImGui::EndTooltip();
            }
            continue;
        }
        Text(d, gBody, 19, {p.x + 24 * S, cy}, Col(kDim), kSlotName[s]);
        const int e = line[s];
        if (e < 0) { Text(d, gBody, 20, {p.x + 96 * S, cy}, Col(kDim, .5f), "—"); continue; }
        const Effect& f = kEffects[size_t(e)];
        std::string v = f.custom >= 0 ? std::to_string(relic_custom::kRow[f.custom].ae) : ValueText(e, kGrades);
        const float vw = v.empty() ? 0 : TextW(gBody, 18, v.c_str()) + 20 * S;
        Diamond(d, {p.x + 102 * S, cy}, 5 * S, Col(Dot(e)));
        Text(d, gBody, 20, {p.x + 118 * S, cy}, Col(kText), Clip(gBody, 20, f.text, sz.x - 118 * S - 24 * S - vw).c_str());
        if (!v.empty()) Text(d, gBody, 18, {p.x + sz.x - 22 * S, cy}, f.custom >= 0 ? Col(kDim) : Col(Mix(kText, kVI, .5f)), v.c_str(), 1);
        if (hov && f.custom < 0 && ImGui::BeginTooltip()) { ImGui::TextUnformatted(f.text); ImGui::EndTooltip(); }
    }
    // 品阶 (VI; a 核心遗物's = its 调律), 非常规 when Core will say so, 制作
    {
        const float by = yc + 46 * S + 3 * 78 * S + 30 * S;
        const int nt = Tunes();
        const std::string gt = !core ? "品阶 VI" : nt ? std::string(MakerText("品阶 ")) + kGradeName[nt] : "";
        if (!gt.empty()) Text(d, gBold, 24, {lx, by + 25 * S}, Col(core ? kCoreGradeRgb[nt] : kVI), gt.c_str());
        const bool any = Any();
        if (any && Odd()) Text(d, gBold, 19, {lx + TextW(gBold, 24, gt.c_str()) + 18 * S, by + 26 * S}, Col(kBad), "非常规");
        if (Button(d, "##make", {lx + lw - 200 * S, by}, {200 * S, 50 * S}, core ? MakerText("制作") : "制作", any)) Craft();
        const double t = double(GetTickCount64()) / 1000 - statusAt;
        if (t < 3) Text(d, gBody, 19, {lx + lw - 100 * S, by + 80 * S}, Col(statusOk ? kOk : kBad, float(std::min(1.0, (3 - t) * 2))), status.c_str(), .5f);
    }
    // 核心遗物: the engine's 固有效果 (and its cost), then its 调律 with their ranges (one already on goes dim)
    if (core) {
        const EngineDef& en = kEngines[engine];
        Text(d, gBody, 19, {rx, y0}, Col(kDim), MakerText("固有效果"));
        float yy = y0 + 38 * S;
        auto inherent = [&](const char* raw, Rgb colour, bool translate) {
            Diamond(d, {rx + 8 * S, yy}, 5 * S, Col(colour));
            const auto lines = Wrap2(gBody, 19, translate ? nri::Lookup(raw, kAbyssI18n) : raw, rw - 24 * S, true);
            for (size_t i = 0; i < lines.size(); ++i) {
                if (i) yy += 22 * S;
                Text(d, gBody, 19, {rx + 24 * S, yy}, Col(colour), lines[i].c_str());
            }
        };
        inherent(en.boon, kText, Reworked(engine));
        if (en.boon2) { yy += 32 * S; inherent(en.boon2, kText, Reworked(engine) || engine == kAscetic); }
        if (en.boon3) { yy += 32 * S; inherent(en.boon3, kText, true); }
        if (en.bane) { yy += 32 * S; inherent(en.bane, kBane, Reworked(engine)); }
        yy += 30 * S;
        d->AddLine({rx, yy}, {rx + rw, yy}, Col({200, 190, 235}, .14f), 1);
        const float rh = 42 * S, w = rw - 16 * S;
        yy += 8 * S;
        Text(d, gBold, 18, {rx + 6 * S, yy + rh * .5f + 4 * S}, Col(kGold, .85f), MakerText("调律"));
        yy += rh;
        for (unsigned t = 0; t < relic_cat_ui::kTunes; ++t) {
            if (relic_cat_ui::kTune[t].engine != engine) continue;
            const float cy = yy + rh * .5f;
            const bool used = tune[0] == int(t) || tune[1] == int(t) || tune[2] == int(t);
            ImGui::SetCursorScreenPos({rx, yy});
            char id[8]; sprintf_s(id, "##t%u", t);
            if (ImGui::InvisibleButton(id, {w, rh}) && !used) PutTune(int(t));
            const bool hov = ImGui::IsItemHovered() && !used;
            if (hov) d->AddRectFilled({rx + 4 * S, yy + 3 * S}, {rx + w - 4 * S, yy + rh - 3 * S}, Col({120, 132, 200}, .14f), 3 * S);
            const Words wd = TuneRange(int(t));
            const float vw = wd.value.empty() ? 0 : TextW(gBody, 17, wd.value.c_str()) + 24 * S, tw = w - 38 * S - 16 * S - vw;
            const float a = used ? .4f : 1.f;
            Diamond(d, {rx + 20 * S, cy}, 5 * S, Col(kTuneDot, .95f * a));
            if (Reworked(engine) || t == 22 || t == 30) {
                const auto ls = Wrap2(gBody, 19, wd.text.c_str(), tw, true);
                for (size_t j = 0; j < ls.size(); ++j)
                    Text(d, gBody, 19, {rx + 38 * S, ls.size() > 1 ? cy + (j ? 10 : -10) * S : cy},
                         Col(hov ? kText : Rgb{214, 208, 194}, a), ls[j].c_str());
            } else Text(d, gBody, 19, {rx + 38 * S, cy}, Col(hov ? kText : Rgb{214, 208, 194}, a), Clip(gBody, 19, wd.text.c_str(), tw).c_str());
            if (!wd.value.empty()) Text(d, gBody, 17, {rx + w - 14 * S, cy}, Col(Mix(kText, kCoreGold, .5f), a), wd.value.c_str(), 1);
            if (ImGui::IsItemHovered() && TextW(gBody, 19, wd.text.c_str()) > tw && ImGui::BeginTooltip()) { ImGui::TextUnformatted(wd.text.c_str()); ImGui::EndTooltip(); }
            yy += rh;
        }
        ImGui::End();
        return;
    }
    // the search: words for ours, an ID for the game's
    {
        const ImVec2 p = {rx, y0 - 22 * S};
        const float h = 44 * S;
        d->AddRectFilled(p, {p.x + rw, p.y + h}, Col({8, 7, 16}, .8f), 3 * S);
        d->AddLine({p.x, p.y + h}, {p.x + rw, p.y + h}, ImGui::IsItemActive() ? Col(kGold) : Col({200, 190, 235}, .35f), 2 * S);
        const ImVec2 ic = {p.x + 22 * S, p.y + h * .5f - 2 * S};
        d->AddCircle(ic, 7.5f * S, Col(kDim), 0, 2 * S);
        d->AddLine({ic.x + 5.5f * S, ic.y + 5.5f * S}, {ic.x + 11 * S, ic.y + 11 * S}, Col(kDim), 2 * S);
        ImGui::SetCursorScreenPos({p.x + 44 * S, p.y + (h - ImGui::GetFrameHeight()) * .5f});
        ImGui::SetNextItemWidth(rw - 56 * S);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, 0); ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, 0); ImGui::PushStyleColor(ImGuiCol_FrameBgActive, 0);
        if (ImGui::InputTextWithHint("##q", "名称 / ID", query, sizeof query, ImGuiInputTextFlags_EnterReturnsTrue))
            if (const int g = GameLine(query); g >= 0) Put(g);
        ImGui::PopStyleColor(3);
    }
    // the filters: where the line comes from, and a 特色's colour
    {
        const float cy = y0 + 46 * S, ch = 32 * S;
        float x = rx;
        for (int k = 0; k < kSrcs; ++k) {
            char label[48]; sprintf_s(label, "%s  %d", kSrcWord[k], count[k]);
            const float w = TextW(gBody, 16, label) + 22 * S;
            const ImVec2 p = {x, cy - ch * .5f};
            ImGui::SetCursorScreenPos(p);
            char id[8]; sprintf_s(id, "##f%d", k);
            if (ImGui::InvisibleButton(id, {w, ch})) { src = k; if (k == kSrcGame) hue = -1; }
            const bool hov = ImGui::IsItemHovered(), on = k == src;
            if (on || hov) d->AddRectFilled(p, {p.x + w, p.y + ch}, Col({70, 56, 110}, on ? .55f : .25f), ch * .5f);
            if (on) d->AddRect(p, {p.x + w, p.y + ch}, Col({190, 170, 250}, .6f), ch * .5f, 0, 1.2f * S);
            Text(d, gBody, 16, {p.x + w * .5f, cy}, Col(on || hov ? kText : kDim), label, .5f);
            x += w + 6 * S;
        }
        for (int c = 0; c < 4; ++c) {   // 红 蓝 黄 绿, ending at the list's right edge
            const ImVec2 p = {rx + rw - (4 - c) * 34 * S, cy - ch * .5f};
            ImGui::SetCursorScreenPos(p);
            char id[8]; sprintf_s(id, "##h%d", c);
            if (ImGui::InvisibleButton(id, {30 * S, ch})) { hue = hue == c ? -1 : c; if (hue >= 0 && src == kSrcGame) src = kSrcAll; }
            const bool hov = ImGui::IsItemHovered(), on = c == hue;
            if (on || hov) d->AddRectFilled(p, {p.x + 30 * S, p.y + ch}, Col({70, 56, 110}, on ? .55f : .25f), ch * .5f);
            Diamond(d, {p.x + 15 * S, cy}, (on ? 7.f : 6.f) * S, Col(kColorRgb[c], on || hov || hue < 0 ? 1.f : .45f));
        }
    }
    // the list
    {
        const ImVec2 p = {rx, y0 + 74 * S};
        const float h = size.y - p.y - 40 * S, rh = 42 * S;
        ImGui::SetCursorScreenPos(p);
        ImGui::BeginChild("##list", {rw, h}, 0, ImGuiWindowFlags_NoBackground);
        ImDrawList* l = ImGui::GetWindowDrawList();
        const auto& r = Rows();
        if (r.empty()) Text(l, gBody, 20, {p.x + rw * .5f, p.y + 80 * S}, Col(kDim), Digits(query) ? "没有这个 ID" : "没有符合条件的词条", .5f);
        ImGuiListClipper clip; clip.Begin(int(r.size()), rh);
        while (clip.Step())
            for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
                const int e = r[size_t(i)];
                const ImVec2 q = ImGui::GetCursorScreenPos();
                const float cy = q.y + rh * .5f, w = rw - 16 * S;
                ImGui::PushID(i);
                if (e < 0) {   // a group's heading
                    ImGui::Dummy({w, rh});
                    Text(l, gBold, 18, {q.x + 6 * S, cy + 4 * S}, Col(kGold, .85f), kGroupWord[-1 - e]);
                    ImGui::PopID(); continue;
                }
                if (ImGui::InvisibleButton("##r", {w, rh})) Put(e);
                const bool hov = ImGui::IsItemHovered();
                if (hov) l->AddRectFilled({q.x + 4 * S, q.y + 3 * S}, {q.x + w - 4 * S, q.y + rh - 3 * S}, Col({120, 132, 200}, .14f), 3 * S);
                const Effect& f = kEffects[size_t(e)];
                std::string v = f.custom >= 0 ? std::to_string(relic_custom::kRow[f.custom].ae) : ValueText(e, kGrades);
                const float vw = v.empty() ? 0 : TextW(gBody, 17, v.c_str()) + 24 * S;
                Diamond(l, {q.x + 20 * S, cy}, 5 * S, Col(Dot(e), .95f));
                Text(l, gBody, 19, {q.x + 38 * S, cy}, Col(hov ? kText : Rgb{214, 208, 194}), Clip(gBody, 19, f.text, w - 38 * S - 16 * S - vw).c_str());
                if (!v.empty()) Text(l, gBody, 17, {q.x + w - 14 * S, cy}, f.custom >= 0 ? Col(kDim) : Col(Mix(kText, kVI, .5f)), v.c_str(), 1);
                if (hov) Tip(e, TextW(gBody, 19, f.text) > w - 38 * S - 16 * S - vw);
                ImGui::PopID();
            }
        ImGui::EndChild();
    }
    if (demoTip > 0) Tip(demoTip, true);
    ImGui::End();
}

// ---------------------------------------------------------------- DX11 + Win32
ID3D11Device* gDev = nullptr; ID3D11DeviceContext* gCtx = nullptr; IDXGISwapChain* gSwap = nullptr; ID3D11RenderTargetView* gRtv = nullptr;
UINT gW = 0, gH = 0;
void MakeRtv() { ID3D11Texture2D* bb = nullptr; gSwap->GetBuffer(0, IID_PPV_ARGS(&bb)); gDev->CreateRenderTargetView(bb, nullptr, &gRtv); bb->Release(); }
void DropRtv() { if (gRtv) { gRtv->Release(); gRtv = nullptr; } }
LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (ImGui_ImplWin32_WndProcHandler(h, msg, wp, lp)) return 1;
    switch (msg) {
    case WM_SIZE: if (gDev && wp != SIZE_MINIMIZED) { gW = LOWORD(lp); gH = HIWORD(lp); DropRtv(); gSwap->ResizeBuffers(0, gW, gH, DXGI_FORMAT_UNKNOWN, 0); MakeRtv(); } return 0;
    case WM_GETMINMAXINFO: { auto* mm = reinterpret_cast<MINMAXINFO*>(lp); mm->ptMinTrackSize = {LONG(900 * S), LONG(600 * S)}; return 0; }
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}
bool SaveBmp(const wchar_t* path) {   // the back buffer as a 24-bit BMP (--shot)
    ID3D11Texture2D* bb = nullptr; gSwap->GetBuffer(0, IID_PPV_ARGS(&bb));
    D3D11_TEXTURE2D_DESC td{}; bb->GetDesc(&td); td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ; td.MiscFlags = 0;
    ID3D11Texture2D* st = nullptr; gDev->CreateTexture2D(&td, nullptr, &st); gCtx->CopyResource(st, bb); bb->Release();
    D3D11_MAPPED_SUBRESOURCE ms{}; if (FAILED(gCtx->Map(st, 0, D3D11_MAP_READ, 0, &ms))) { st->Release(); return false; }
    const int w = int(td.Width), hgt = int(td.Height), stride = (w * 3 + 3) & ~3;
    std::vector<unsigned char> px(size_t(stride) * hgt);
    for (int y = 0; y < hgt; ++y) for (int x = 0; x < w; ++x) {
        const unsigned char* s = static_cast<unsigned char*>(ms.pData) + size_t(y) * ms.RowPitch + x * 4;
        unsigned char* o = px.data() + size_t(hgt - 1 - y) * stride + x * 3; o[0] = s[2]; o[1] = s[1]; o[2] = s[0];
    }
    gCtx->Unmap(st, 0); st->Release();
    BITMAPFILEHEADER fh{}; BITMAPINFOHEADER ih{};
    ih.biSize = sizeof ih; ih.biWidth = w; ih.biHeight = hgt; ih.biPlanes = 1; ih.biBitCount = 24; ih.biSizeImage = DWORD(px.size());
    fh.bfType = 0x4D42; fh.bfOffBits = sizeof fh + sizeof ih; fh.bfSize = fh.bfOffBits + DWORD(px.size());
    FILE* f = nullptr; if (_wfopen_s(&f, path, L"wb") || !f) return false;
    fwrite(&fh, sizeof fh, 1, f); fwrite(&ih, sizeof ih, 1, f); fwrite(px.data(), 1, px.size(), f); fclose(f);
    return true;
}
void AddFonts(ImGuiIO& io) {   // 微软雅黑 (bold for the titles), then what it lacks from the Japanese / Korean / older system fonts
    wchar_t win[MAX_PATH]{}; GetWindowsDirectoryW(win, MAX_PATH);
    const std::string dir = Narrow(win) + "\\Fonts\\";
    auto has = [&](const char* f) { return GetFileAttributesA((dir + f).c_str()) != INVALID_FILE_ATTRIBUTES; };
    auto build = [&](const char* main) -> ImFont* {
        const char* first = has(main) ? main : has("msyh.ttc") ? "msyh.ttc" : has("simsun.ttc") ? "simsun.ttc" : nullptr;
        if (!first) return io.Fonts->AddFontDefault();
        ImFont* f = io.Fonts->AddFontFromFileTTF((dir + first).c_str(), 19 * S);
        ImFontConfig merge; merge.MergeMode = true;
        for (const char* more : {"YuGothM.ttc", "malgun.ttf", "simsun.ttc", "seguisym.ttf"})
            if (has(more) && strcmp(more, first)) io.Fonts->AddFontFromFileTTF((dir + more).c_str(), 19 * S, &merge);
        return f;
    };
    gBody = build("msyh.ttc");
    gBold = build("msyhbd.ttc");
}
}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    int argc = 0; LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring shot; int demo = -1;
    for (int i = 1; i + 1 < argc; ++i) {
        if (!wcscmp(argv[i], L"--shot")) shot = argv[++i];
        else if (!wcscmp(argv[i], L"--demo")) demo = _wtoi(argv[++i]);
    }
    BuildEffects();
    for (unsigned t = 0; t < relic_cat_ui::kTunes; ++t) for (int s = 0; s <= Steps(int(t)); ++s) TuneEffect(int(t), s);   // all made now: kEffects never grows under a reference
    Maker mk;
    mk.Count();
    if (demo == 14) { mk.demo = mk.demoList = true; mk.saves = FindSaves(); }   // the real 存档 list, open; nothing written
    else if (demo >= 0) {   // a preview: made-up saves, nothing written
        mk.demo = true;
        auto fake = [](const char* name, const char* acct, const char* when, int relics, int pending) {
            Save s; s.name = name; s.acct = acct; s.when = when; s.relics = relics; s.pending = pending; return s;
        };
        mk.saves = {fake("Example A", "Player A", "01-03 10:00", 0, 6), fake("Example B", "Player A", "01-03 09:00", 0, 0),
                    fake("Example C", "Player A", "01-02 10:00", 12, 0), fake("Example C", "玩家乙", "01-02 09:00", 3, 0),
                    fake("Example D", "玩家乙", "01-01 10:00", 0, 0), fake("正式版", "Player A", "01-01 09:00", 41, 0)};
        if (demo == 13) mk.demoList = true;
        if (demo == 5) mk.src = kSrcPool;
        if (demo == 6) mk.hue = 0;
        if (demo == 7) strcpy_s(mk.query, "7000");
        if (demo == 8) mk.src = kSrcGame;
        if (demo == 9) for (int e = 1; e < gCustomBase; ++e)
            if (kEffects[size_t(e)].line >= 0 && !strcmp(relic_cat_ui::kLine[kEffects[size_t(e)].line].fid, "NF-6040300")) { mk.demoTip = e; break; }
        if (demo >= 1) {
            auto ours = [](const char* fid) { for (int e = 1; e < gCustomBase; ++e) if (kEffects[size_t(e)].line >= 0 && !strcmp(relic_cat_ui::kLine[kEffects[size_t(e)].line].fid, fid)) return e; return -1; };
            mk.line[0] = ours("NF-passive-hp"); mk.line[1] = Maker::GameLine("10001"); mk.line[2] = Maker::GameLine("13001");
            if (mk.line[0] >= 0 && kEffects[size_t(mk.line[0])].colour >= 0) mk.colour = kEffects[size_t(mk.line[0])].colour;
            mk.slot = 2;
        }
        if (demo == 2) strcpy_s(mk.query, "14000");
        if (demo == 3) strcpy_s(mk.query, "血量");
        if (demo == 4) mk.Say("制作完成", true);
        // 10 / 11: 核心遗物 (登峰造极 with three 调律; 苦行 with the two per-orb tunes); 12: a relic Core takes as legal
        if (demo == 10 || demo == 11) {
            mk.core = true; mk.engine = demo == 10 ? 2 : 4;
            const int pick[2][3] = {{11, 12, 14}, {22, 30, -1}};
            for (int i = 0; i < 3; ++i) if (pick[demo - 10][i] >= 0) { mk.slot = i; mk.PutTune(pick[demo - 10][i]); }
            if (demo == 11) { mk.step[1] = 1; mk.slot = 2; }
        }
        if (demo >= 15 && demo <= 17) {
            const int demos[][4] = {{kEarly, 17, 18, 29}, {kThin, 32, 36, 42}, {kGamble, 38, 39, 43}};
            const auto& row = demos[demo == 17 ? 0 : demo - 14];
            mk.core = true; mk.engine = row[0];
            for (int i = 0; i < 3; ++i) { mk.slot = i; mk.PutTune(row[i + 1]); }
        }
        if (demo == 12) {
            auto first = [](int s, int a) {   // a pool line that sits in slot s at VI, not attack line a's partner in budget
                for (int e = 1; e < gCustomBase; ++e) {
                    const Effect& f = kEffects[size_t(e)];
                    if (!f.pool || f.line < 0) continue;
                    const auto& L = relic_cat_ui::kLine[f.line];
                    if (f.slot != (s ? 1 : 0) || !((L.grades >> (kGrades - 1)) & 1) || (a >= 0 && (f.line == kEffects[size_t(a)].line || L.budget))) continue;
                    return e;
                }
                return -1;
            };
            mk.line[0] = first(0, -1); mk.line[1] = first(1, -1); mk.line[2] = first(2, mk.line[1]);
            mk.colour = kEffects[size_t(mk.line[0])].colour; mk.slot = 2;
        }
    } else mk.saves = FindSaves();

    const HMONITOR mon = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
    UINT dx = 96, dy = 96; GetDpiForMonitor(mon, MDT_EFFECTIVE_DPI, &dx, &dy);
    S = shot.empty() ? dx / 96.f : 1.f;
    WNDCLASSEXW wc{sizeof wc, CS_CLASSDC, Proc, 0, 0, inst, LoadIconW(nullptr, IDI_APPLICATION), LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, L"EldenNRRelicMaker", nullptr};
    RegisterClassExW(&wc);
    RECT rc{0, 0, LONG(1200 * S), LONG(760 * S)}; AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    HWND hwnd = CreateWindowW(wc.lpszClassName, L"自制遗物", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, rc.right - rc.left, rc.bottom - rc.top, nullptr, nullptr, inst, nullptr);
    RECT cr{}; GetClientRect(hwnd, &cr); gW = UINT(cr.right); gH = UINT(cr.bottom);
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2; sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd; sd.SampleDesc.Count = 1; sd.Windowed = TRUE; sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    const D3D_FEATURE_LEVEL fl[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    if (FAILED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, fl, 2, D3D11_SDK_VERSION, &sd, &gSwap, &gDev, nullptr, &gCtx)) &&
        FAILED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, fl, 2, D3D11_SDK_VERSION, &sd, &gSwap, &gDev, nullptr, &gCtx))) return 1;
    MakeRtv();
    if (shot.empty()) { ShowWindow(hwnd, SW_SHOWDEFAULT); UpdateWindow(hwnd); }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO(); io.IniFilename = nullptr;
    ImGuiStyle& st = ImGui::GetStyle();
    ImGui::StyleColorsDark(&st);
    st.WindowPadding = {0, 0}; st.FrameRounding = 3; st.PopupRounding = 4; st.ScrollbarSize = 8; st.ScrollbarRounding = 4; st.ItemSpacing = {0, 0};
    st.Colors[ImGuiCol_Text] = ImColor(236, 230, 216); st.Colors[ImGuiCol_TextDisabled] = ImColor(130, 124, 142);
    st.Colors[ImGuiCol_PopupBg] = ImColor(20, 16, 34, 245); st.Colors[ImGuiCol_Border] = ImColor(120, 110, 160, 120);
    st.Colors[ImGuiCol_FrameBg] = ImColor(30, 24, 48); st.Colors[ImGuiCol_FrameBgHovered] = ImColor(44, 36, 70); st.Colors[ImGuiCol_FrameBgActive] = ImColor(52, 42, 82);
    st.Colors[ImGuiCol_Header] = ImColor(70, 56, 110, 160); st.Colors[ImGuiCol_HeaderHovered] = ImColor(90, 72, 140, 200); st.Colors[ImGuiCol_HeaderActive] = ImColor(100, 80, 150);
    st.Colors[ImGuiCol_Button] = ImColor(30, 24, 48); st.Colors[ImGuiCol_ButtonHovered] = ImColor(44, 36, 70);
    st.Colors[ImGuiCol_ScrollbarBg] = ImColor(0, 0, 0, 0); st.Colors[ImGuiCol_ScrollbarGrab] = ImColor(110, 96, 150, 150); st.Colors[ImGuiCol_ScrollbarGrabHovered] = ImColor(150, 130, 200, 200);
    st.Colors[ImGuiCol_TextSelectedBg] = ImColor(150, 120, 230, 110); st.Colors[ImGuiCol_InputTextCursor] = ImColor(255, 250, 244);
    st.ScaleAllSizes(S);
    AddFonts(io);
    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(gDev, gCtx);

    bool done = false; int frames = 0;
    while (!done) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); if (msg.message == WM_QUIT) done = true; }
        if (done) break;
        if (IsIconic(hwnd)) { Sleep(30); continue; }
        ImGui_ImplDX11_NewFrame(); ImGui_ImplWin32_NewFrame(); ImGui::NewFrame();
        ImGui::PushFont(gBody, 19 * S);
        if (!shot.empty()) io.MousePos = {-1, -1};
        mk.Frame({float(gW), float(gH)});
        ImGui::PopFont();
        ImGui::Render();
        const float clear[4] = {.05f, .04f, .08f, 1};
        gCtx->OMSetRenderTargets(1, &gRtv, nullptr); gCtx->ClearRenderTargetView(gRtv, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        if (!shot.empty() && ++frames >= 4) { SaveBmp(shot.c_str()); break; }
        gSwap->Present(1, 0);
    }
    ImGui_ImplDX11_Shutdown(); ImGui_ImplWin32_Shutdown(); ImGui::DestroyContext();
    DropRtv(); gSwap->Release(); gCtx->Release(); gDev->Release();
    DestroyWindow(hwnd); UnregisterClassW(wc.lpszClassName, inst);
    return 0;
}
