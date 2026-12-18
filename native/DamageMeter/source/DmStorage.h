#pragma once
#include <string>
#include <vector>
#include "DmUi.h"

namespace dm::store {
inline constexpr wchar_t SettingsFile[] = L"DamageMeter.ini";
inline constexpr wchar_t HistoryFile[] = L"DamageMeter.history.dmh";
inline constexpr wchar_t LogFile[] = L"DamageMeter.log";
inline constexpr std::size_t RetainedRuns = 50;
void Clamp(ui::Settings& settings) noexcept;
std::string EncodeSettings(const ui::Settings& settings);
ui::Settings DecodeSettings(const std::string& text);
bool Read(const std::wstring& path, std::vector<std::uint8_t>& bytes, std::size_t maximum);
bool AtomicWrite(const std::wstring& path, const void* bytes, std::size_t size) noexcept;
ui::Settings LoadSettings(const std::wstring& directory);
bool SaveSettings(const std::wstring& directory, const ui::Settings& settings);
bool LoadHistory(const std::wstring& directory, std::vector<RunRecord>& runs);
bool SaveHistory(const std::wstring& directory, const std::vector<RunRecord>& runs);
// 启动器战绩页读的每局 JSON（Records/run-*.json）。onlyMissing：已有同名文件就不重写（启动时补旧局用）
inline constexpr wchar_t RecordsDirectory[] = L"Records\\";
bool SaveRecord(const std::wstring& directory, const RunRecord& run, bool onlyMissing = false);
// 断线续记（DamageMeter.resume，见 ResumeNote）
inline constexpr wchar_t ResumeFile[] = L"DamageMeter.resume";
bool SaveResume(const std::wstring& directory, const ResumeNote& note);
bool LoadResume(const std::wstring& directory, ResumeNote& note);
void DeleteResume(const std::wstring& directory);
// 联机大厅读的本机实况（live.json）：当前角色 0..9，读不到 -1。启动器只认 30 秒内写过、pid 是游戏进程的
inline constexpr wchar_t LiveFile[] = L"live.json";
bool SaveLive(const std::wstring& directory,int hero);
}
