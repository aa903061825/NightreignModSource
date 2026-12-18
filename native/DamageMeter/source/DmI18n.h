#pragma once
// UI text in the launcher's language (common/NativeI18n): the Chinese text is the key; rows in
// i18n/DamageMeter.{en,zh-TW,ja}.json -> DmI18n.generated.h (native_i18n.py gen). Only draw sites call T();
// records, settings, names and network values stay as they are.
#include "DmTextKey.h"
#include "NativeI18n.h"
#include "DmI18n.generated.h"
#include <string>

inline const char* T(const char* zh) { return nri::Lookup(zh, kDmEnglish); }
inline const char* T(const std::string& zh) { return nri::Lookup(zh, kDmEnglish); }
inline std::wstring TW(const wchar_t* zh) { return nri::LookupWide(zh, kDmEnglish); }
// Same Chinese, other words here (关闭 = Off as a setting, Close on a button): English and Japanese inline,
// Traditional Chinese from the table row of the same Chinese.
inline const char* TX(const char* zh, const char* en, const char* ja) {
    switch (nri::Language()) {
    case nri::Lang::En: return en;
    case nri::Lang::Ja: return ja;
    default: return T(zh);
    }
}
