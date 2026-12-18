#pragma once
#include <windows.h>
#include <cstddef>
#include <cstdint>

namespace HavokCapacity {
constexpr size_t ImageBytes = 130405888;
constexpr size_t BudgetRva = 0x39d9ca8;
constexpr size_t HeapRva = 0x3c2da70;
constexpr size_t ProfileRva = 0x442e024;
constexpr uint64_t OriginalBytes = 820ull * 1024 * 1024;
constexpr uint64_t ExpandedBytes = 1640ull * 1024 * 1024;
constexpr char GameSha256[] = "9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a";
enum class Result { Applied, AlreadyPatched, UnsupportedHash, UnsupportedImage,
    SignatureMismatch, NameMismatch, UnsupportedProfile, HeapAlreadyCreated,
    BudgetOccupied, BudgetNotWritable, BudgetRaced };
const char* Name(Result r);
bool FileSha256(const wchar_t* path, char (&hex)[65]);
Result Apply(unsigned char* base, size_t bytes, const char* sourceSha256);
}
