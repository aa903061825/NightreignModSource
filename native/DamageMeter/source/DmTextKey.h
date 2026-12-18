#pragma once
// Marks a Chinese UI string that is translated where it is drawn (T() in DmI18n.h). Identity, so constexpr tables
// and the core/tests keep comparing the Chinese text; common/NativeI18n/native_i18n.py collects it as a key.
constexpr const char* TK(const char* zh) { return zh; }
