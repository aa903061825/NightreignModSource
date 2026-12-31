#include "DmStorage.h"
#include "DmRuntime.h"
#include "DmBounded.h"
#include "DmRecords.h"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cerrno>
#include <climits>
#include <sstream>

namespace dm::store {
void Clamp(ui::Settings& s) noexcept {
    s.live = std::clamp(s.live,0,2); s.position = std::clamp(s.position,0,3); s.size = std::clamp(s.size,0,2);
    s.panelX = std::isfinite(s.panelX) ? std::clamp(s.panelX,-1.0f,1.0f) : -1;
    s.panelY = std::isfinite(s.panelY) ? std::clamp(s.panelY,-1.0f,1.0f) : -1;
    s.showDps = std::clamp(s.showDps,0,1); s.showTaken = std::clamp(s.showTaken,0,1); s.poiseBars = std::clamp(s.poiseBars,0,2); s.poiseNumbers = std::clamp(s.poiseNumbers,0,1);
    s.popups = std::clamp(s.popups,0,1); s.statusPopups = std::clamp(s.statusPopups,0,1);
    s.popupSize = std::clamp(s.popupSize,0,2); s.popupMerge = std::clamp(s.popupMerge,0,3);
    s.settle = std::clamp(s.settle,0,2); s.settleStay = std::clamp(s.settleStay,0,3); s.idle = std::clamp(s.idle,0,2);
    s.netStatus = std::clamp(s.netStatus,0,1); s.instantDodge = std::clamp(s.instantDodge,0,1); s.holdLock = std::clamp(s.holdLock,0,1);
    s.shrinkAllow = std::clamp(s.shrinkAllow,0,1);
    s.mateHide = std::clamp(s.mateHide,0,2); s.selfHide = std::clamp(s.selfHide,0,2);
    s.mateFade = std::clamp(s.mateFade,0,4); s.selfFade = std::clamp(s.selfFade,0,4);
    for (int* m : {&s.mateSources,&s.selfSources}) if (*m < 0 || *m > ui::Settings::kSourceMask) *m = 0;
    for (auto* fx : {s.fxMate,s.fxSelf}) for (int i = 0; i < ui::Settings::kFxCount; ++i) fx[i] = std::uint8_t(std::min<int>(fx[i],ui::Settings::kFxLevels - 1));
}
//  前的设置换算进按类别调整：按来源隐藏的位 → 隐藏，透明度 20/40% → 半透明、60/80% → 很淡，HideTeam 3（队友全部不画）→ 整列隐藏
void MigrateFx(int hide,int fade,int sources,std::uint8_t (&fx)[ui::Settings::kFxCount]) noexcept {
    using S = ui::Settings;
    if (sources < 0 || sources > S::kSourceMask) sources = 0;
    fade = std::clamp(fade,0,4);
    const std::uint8_t faded = std::uint8_t(fade == 0 ? S::FxShow : fade <= 2 ? S::FxHalf : S::FxFaint);
    for (int i = 0; i < S::kFxCount; ++i) fx[i] = std::uint8_t(hide >= 3 || (i < S::kSourceCount && (sources >> i & 1)) ? S::FxHide : faded);
}
// FxTeam=0123…：一类一位，多出来的位不管，少的当 0，不是 0–3 的当 0
void DecodeFx(const std::string& value,std::uint8_t (&fx)[ui::Settings::kFxCount]) noexcept {
    for (int i = 0; i < ui::Settings::kFxCount; ++i) {
        const char c = i < int(value.size()) ? value[std::size_t(i)] : '0';
        fx[i] = std::uint8_t(c >= '0' && c <= '3' ? c - '0' : 0);
    }
}
std::string EncodeSettings(const ui::Settings& input) {
    auto s = input; Clamp(s);
    char mate[ui::Settings::kFxCount + 1], self[ui::Settings::kFxCount + 1];
    ui::FxDigits(s.fxMate,mate); ui::FxDigits(s.fxSelf,self);
    char text[3072]{};
    std::snprintf(text,sizeof(text),
        "; NightreignDamageMeter 1.0 - F7 changes these options. UTF-8.\r\n"
        "; No personal poise / stance-break counters. PoiseBars: 0 off, 1 locked target only, 2 Boss bars always (default). PoiseNumbers: value under the bar.\r\n"
        "[DamageMeter]\r\nVersion=1\r\nLive=%d\r\nPosition=%d\r\nPanelX=%.6f\r\nPanelY=%.6f\r\nSize=%d\r\n"
        "ShowDps=%d\r\nShowTaken=%d\r\nPoiseBars=%d\r\nPoiseNumbers=%d\r\nPopups=%d\r\nStatusPopups=%d\r\n"
        "PopupSize=%d\r\nPopupMerge=%d\r\nSettle=%d\r\nSettleStay=%d\r\nIdle=%d\r\n"
        "; NetStatus: teammate ping / packet loss beside their names in the game's left party panels (1 show, 0 hide).\r\nNetStatus=%d\r\n"
        "; InstantDodge: roll when the dodge button is pressed instead of when it is let go, done by GameplayFixes (0 off, 1 on).\r\nInstantDodge=%d\r\n"
        "; HoldLockDowned: holding the lock-on button locks onto a downed teammate first (0 off, 1 on).\r\nHoldLockDowned=%d\r\n"
        "; Screen effects, done locally by GameplayFixes (enemy effects are never touched).\r\n"
        "; HideTeam / HideSelf: skip repeated effects to save performance. 0 off (default), 1 some, 2 heavy. Effects on the body and weapon trails are not skipped.\r\n"
        "HideTeam=%d\r\nHideSelf=%d\r\n"
        "; FxTeam / FxSelf: one digit per kind of effect. 0 as is (default), 1 half as bright, 2 faint, 3 not created at all (saves performance).\r\n"
        ";   Order: latent abilities and other passives, sorceries and incantations, weapon skills, character skills, ultimate arts, thrown items, Revenant's family, normal attacks, body and weapon, weapon trails.\r\n"
        "FxTeam=%s\r\nFxSelf=%s\r\n"
        "; AllowShrinkPause: 1 lets F7 pause the ring shrink and change its speed, 0 (default) blocks both. In co-op only the host's counts.\r\n"
        "AllowShrinkPause=%d\r\n",
        s.live,s.position,double(s.panelX),double(s.panelY),s.size,s.showDps,s.showTaken,s.poiseBars,s.poiseNumbers,
        s.popups,s.statusPopups,s.popupSize,s.popupMerge,s.settle,s.settleStay,s.idle,s.netStatus,s.instantDodge,s.holdLock,s.mateHide,s.selfHide,mate,self,s.shrinkAllow);
    return text;
}
ui::Settings DecodeSettings(const std::string& text) {
    ui::Settings out;
    if (text.size() > 65536) return out;
    // 2.6.8～2.6.9 的 Effects=（0 关，1 精简队友，2 队友和自己）：没写新键时换算成 HideTeam / HideSelf
    int legacyEffects = -1; bool hideWritten = false, fxMateWritten = false, fxSelfWritten = false;
    std::istringstream input(text); std::string line;
    auto trim = [](std::string value) {
        const auto first = value.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) return std::string{};
        return value.substr(first,value.find_last_not_of(" \t\r\n") - first + 1);
    };
    while (std::getline(input,line)) {
        line = trim(line);
        if (line.empty() || line[0] == ';' || line[0] == '#' || line[0] == '[') continue;
        const auto equals = line.find('='); if (equals == std::string::npos) continue;
        const auto name = trim(line.substr(0,equals)), value = trim(line.substr(equals+1));
        char* end = nullptr; errno = 0;
        if (name == "FxTeam") { DecodeFx(value,out.fxMate); fxMateWritten = true; continue; }
        if (name == "FxSelf") { DecodeFx(value,out.fxSelf); fxSelfWritten = true; continue; }
        if (name == "PanelX" || name == "PanelY") {
            const float number = std::strtof(value.c_str(),&end);
            if (end == value.c_str() || *end || errno == ERANGE || !std::isfinite(number)) continue;
            (name == "PanelX" ? out.panelX : out.panelY) = number; continue;
        }
        const auto number = std::strtol(value.c_str(),&end,10);
        if (end == value.c_str() || *end || errno == ERANGE || number < INT_MIN || number > INT_MAX) continue;
        struct Option { const char* name; int* field; };
        const Option options[]{
            {"Live",&out.live},{"Position",&out.position},{"Size",&out.size},
            {"ShowDps",&out.showDps},{"ShowTaken",&out.showTaken},{"PoiseBars",&out.poiseBars},{"PoiseNumbers",&out.poiseNumbers},
            {"Popups",&out.popups},{"StatusPopups",&out.statusPopups},{"PopupSize",&out.popupSize},
            {"PopupMerge",&out.popupMerge},{"Settle",&out.settle},{"SettleStay",&out.settleStay},{"Idle",&out.idle},
            {"NetStatus",&out.netStatus},{"InstantDodge",&out.instantDodge},{"HoldLockDowned",&out.holdLock},{"HideTeam",&out.mateHide},{"HideSelf",&out.selfHide},{"FadeTeam",&out.mateFade},{"FadeSelf",&out.selfFade},
            {"AllowShrinkPause",&out.shrinkAllow},{"HideSourcesTeam",&out.mateSources},{"HideSourcesSelf",&out.selfSources}
        };
        if (name == "Effects") { legacyEffects = static_cast<int>(number); continue; }
        if (name == "HideTeam" || name == "HideSelf") hideWritten = true;
        for (const auto& option : options) if (name == option.name) { *option.field = static_cast<int>(number); break; }
    }
    if (!hideWritten && legacyEffects > 0) { out.mateHide = 1; out.selfHide = legacyEffects >= 2 ? 1 : 0; }
    if (!fxMateWritten) MigrateFx(out.mateHide,out.mateFade,out.mateSources,out.fxMate);
    if (!fxSelfWritten) MigrateFx(0,out.selfFade,out.selfSources,out.fxSelf);
    if (out.mateHide >= 3) out.mateHide = 0;   // 「全部」已换成整列隐藏
    out.mateFade = out.selfFade = out.mateSources = out.selfSources = 0;   // 只在换算时用，换完不留
    Clamp(out); return out;
}
bool Read(const std::wstring& path,std::vector<std::uint8_t>& bytes,std::size_t maximum) {
    bytes.clear();
    const HANDLE file = CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file,&size) || size.QuadPart <= 0 || static_cast<unsigned long long>(size.QuadPart) > maximum || size.QuadPart > MAXDWORD) { CloseHandle(file); return false; }
    bytes.resize(static_cast<std::size_t>(size.QuadPart));
    DWORD read = 0; const bool okay = ReadFile(file,bytes.data(),static_cast<DWORD>(bytes.size()),&read,nullptr) != FALSE && read == bytes.size();
    CloseHandle(file);
    if (!okay) bytes.clear();
    return okay;
}
bool AtomicWrite(const std::wstring& path,const void* data,std::size_t size) noexcept {
    if (!data || !size || size > 32*1024*1024) return false;
    try {
        const auto temporary = path + L".tmp";
        const HANDLE file = CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;
        DWORD written = 0;
        bool okay = WriteFile(file,data,static_cast<DWORD>(size),&written,nullptr) != FALSE && written == size;
        if (okay) okay = FlushFileBuffers(file) != FALSE;
        CloseHandle(file);
        if (okay) okay = MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH) != FALSE;
        if (!okay) DeleteFileW(temporary.c_str());
        return okay;
    } catch (...) { return false; }
}
ui::Settings LoadSettings(const std::wstring& directory) {
    std::vector<std::uint8_t> bytes;
    if (!Read(directory + SettingsFile,bytes,65536)) {
        ui::Settings defaults;
        if (!SaveSettings(directory,defaults)) app::Log("SETTINGS_WRITE_FAILED error=%lu",GetLastError());
        return defaults;
    }
    return DecodeSettings(std::string(bytes.begin(),bytes.end()));
}
bool SaveSettings(const std::wstring& directory,const ui::Settings& settings) {
    const auto text = EncodeSettings(settings);
    return AtomicWrite(directory + SettingsFile,text.data(),text.size());
}
bool LoadHistory(const std::wstring& directory,std::vector<RunRecord>& runs) {
    std::vector<std::uint8_t> bytes;
    runs.clear();
    const auto path = directory + HistoryFile;
    if (!Read(path,bytes,32*1024*1024)) return GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES;
    if (!history::Load(bytes.data(),bytes.size(),runs)) { app::Log("HISTORY_REJECTED bytes=%zu original_preserved=1",bytes.size()); return false; }
    if (runs.size() > RetainedRuns) runs.erase(runs.begin(),runs.end() - RetainedRuns);
    return true;
}
bool SaveHistory(const std::wstring& directory,const std::vector<RunRecord>& input) {
    std::vector<RunRecord> runs;
    const auto start = input.size() > RetainedRuns ? input.size() - RetainedRuns : 0;
    runs.assign(input.begin() + static_cast<std::ptrdiff_t>(start),input.end());
    auto bytes = history::Save(runs);
    while (bytes.size() > 32*1024*1024 && runs.size() > 1) {
        runs.erase(runs.begin()); bytes = history::Save(runs);
    }
    return AtomicWrite(directory + HistoryFile,bytes.data(),bytes.size());
}
bool SaveResume(const std::wstring& directory,const ResumeNote& note) {
    const auto text = note.Encode();
    return AtomicWrite(directory + ResumeFile,text.data(),text.size());
}
bool LoadResume(const std::wstring& directory,ResumeNote& note) {
    std::vector<std::uint8_t> bytes; note = {};
    return Read(directory + ResumeFile,bytes,ResumeNote::kMaxBytes) && ResumeNote::Decode(std::string(bytes.begin(),bytes.end()),note);
}
void DeleteResume(const std::wstring& directory) { (void)DeleteFileW((directory + ResumeFile).c_str()); }
bool SaveLive(const std::wstring& directory,int hero) {
    const auto text = records::LiveJson(GetCurrentProcessId(),hero);
    // 每几秒写一次的小文件：换名保证读的人不会读到半截，但不 FlushFileBuffers（不值得让统计线程等磁盘）
    const auto path = directory + LiveFile, temporary = path + L".tmp";
    const HANDLE file = CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool okay = WriteFile(file,text.data(),DWORD(text.size()),&written,nullptr) != FALSE && written == text.size();
    CloseHandle(file);
    if (okay) okay = MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING) != FALSE;
    if (!okay) DeleteFileW(temporary.c_str());
    return okay;
}
bool SaveRecord(const std::wstring& directory,const RunRecord& run,bool onlyMissing) {
    const auto folder = directory + RecordsDirectory;
    if (!CreateDirectoryW(folder.c_str(),nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return false;
    const auto name = records::FileName(run);
    const auto path = folder + std::wstring(name.begin(),name.end());   // 文件名只有 ASCII
    if (onlyMissing && GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return true;
    const auto text = records::Json(run);
    if (!AtomicWrite(path,text.data(),text.size())) return false;
    // 只留最新的 RetainedFiles 个（文件名按开始时间排）
    std::vector<std::wstring> files;
    WIN32_FIND_DATAW found{};
    const HANDLE search = FindFirstFileW((folder + L"run-*.json").c_str(),&found);
    if (search != INVALID_HANDLE_VALUE) {
        do { if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) files.emplace_back(found.cFileName); } while (FindNextFileW(search,&found));
        FindClose(search);
    }
    if (files.size() > records::RetainedFiles) {
        std::sort(files.begin(),files.end());
        for (std::size_t i = 0; i + records::RetainedFiles < files.size(); ++i) DeleteFileW((folder + files[i]).c_str());
    }
    return true;
}
}

namespace dm::app {
namespace {
struct LogLine { U64 at = 0; char text[512]{}; };
BoundedQueue<LogLine,256> logLines;
std::atomic<U64> lostLines{0};
HANDLE logHandle = INVALID_HANDLE_VALUE;
std::wstring logPath;
std::array<char,32768> logBuffer{};
std::size_t logUsed = 0;
U64 logBytes = 0, nextFlush = 0;
constexpr U64 LogLimit = 4*1024*1024;
bool WriteLogBuffer() noexcept {
    if (!logUsed) return true;
    if (logHandle == INVALID_HANDLE_VALUE) { logUsed = 0; return false; }
    DWORD written = 0;
    const bool okay = WriteFile(logHandle,logBuffer.data(),static_cast<DWORD>(logUsed),&written,nullptr) != FALSE && written == logUsed;
    logBytes += written; logUsed = 0;
    return okay;
}
void RotateLog() noexcept {
    if (logBytes < LogLimit || logPath.empty()) return;
    WriteLogBuffer();
    if (logHandle != INVALID_HANDLE_VALUE) CloseHandle(logHandle);
    logHandle = INVALID_HANDLE_VALUE;
    bool renamed = false;
    try { renamed = MoveFileExW(logPath.c_str(),(logPath + L".previous").c_str(),MOVEFILE_REPLACE_EXISTING) != FALSE; } catch (...) {}
    // If a viewer denies rename, truncate only our own current log. Never let a
    // denied rotation turn the bounded log into an unlimited disk consumer.
    logHandle = CreateFileW(logPath.c_str(),FILE_APPEND_DATA,FILE_SHARE_READ,nullptr,renamed ? OPEN_ALWAYS : CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    logBytes = 0;
}
}
void Log(const char* format,...) noexcept {
    if (!format) return;
    LogLine line; line.at = GetTickCount64();
    va_list args; va_start(args,format);
    (void)_vsnprintf_s(line.text,sizeof(line.text),_TRUNCATE,format,args);
    va_end(args);
    if (!logLines.Push(line)) lostLines.fetch_add(1,std::memory_order_relaxed);
}
void InitializeLogging(const std::wstring& directory) {
    logPath = directory + store::LogFile;
    logHandle = CreateFileW(logPath.c_str(),FILE_APPEND_DATA,FILE_SHARE_READ,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    LARGE_INTEGER size{};
    if (logHandle != INVALID_HANDLE_VALUE && GetFileSizeEx(logHandle,&size)) logBytes = static_cast<U64>(size.QuadPart);
    RotateLog();
    SYSTEMTIME time{}; GetLocalTime(&time);
    Log("SESSION_START local_time=%04u-%02u-%02uT%02u:%02u:%02u pid=%lu build=damage-meter channel=19817",
        time.wYear,time.wMonth,time.wDay,time.wHour,time.wMinute,time.wSecond,GetCurrentProcessId());
    FlushLogging(true);
}
void FlushLogging(bool force) noexcept {
    LogLine line; unsigned budget = 0;
    while (budget++ < 256 && logLines.Pop(line)) {
        char text[576]{};
        const int count = std::snprintf(text,sizeof(text),"%llu %s\r\n",line.at,line.text);
        if (count <= 0) continue;
        const auto size = std::min(static_cast<std::size_t>(count),sizeof(text)-1);
        if (logUsed + size > logBuffer.size()) (void)WriteLogBuffer();
        std::memcpy(logBuffer.data() + logUsed,text,size); logUsed += size;
    }
    const U64 now = GetTickCount64();
    if (force || now >= nextFlush || logUsed > logBuffer.size()/2) {
        nextFlush = now + 1000; (void)WriteLogBuffer(); RotateLog();
        if (force && logHandle != INVALID_HANDLE_VALUE) (void)FlushFileBuffers(logHandle);
    }
    const auto lost = lostLines.exchange(0,std::memory_order_relaxed);
    if (lost) Log("LOG_QUEUE_DROPPED count=%llu",lost);
}
void CloseLogging() noexcept {
    FlushLogging(true);
    if (logHandle != INVALID_HANDLE_VALUE) CloseHandle(logHandle);
    logHandle = INVALID_HANDLE_VALUE; logUsed = 0; logBytes = 0;
}
}
