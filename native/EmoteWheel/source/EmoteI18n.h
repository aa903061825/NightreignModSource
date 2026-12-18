#pragma once
// English UI text (common/NativeI18n). Keys are the Chinese strings; i18n/EmoteWheel.en.json holds the rows,
// EmoteI18n.generated.h is generated from it (native_i18n.py gen). Wrap display text only: layout-file grammar,
// gesture names in 轮盘布局.txt, chat payloads and file names stay Chinese.
#include "NativeI18n.h"
#include "EmoteI18n.generated.h"
#include <string>

// TK marks a key that is stored untranslated (tables) and passed through T() where it is shown.
constexpr const char* TK(const char* zh) { return zh; }
inline const char* T(const char* zh) { return nri::Lookup(zh, kEmoteEnglish); }
inline const char* T(const std::string& zh) { return nri::Lookup(zh, kEmoteEnglish); }
inline std::wstring TW(const wchar_t* zh) { return nri::LookupWide(zh, kEmoteEnglish); }
