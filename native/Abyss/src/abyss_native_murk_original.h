#pragma once
#include "abyss_reward_scaling.h"
// Nightreign 9545e873... original Murk credit adapter. Windows x64 only.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#include <intrin.h>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <mutex>
#include <algorithm>
#pragma comment(lib, "bcrypt.lib")

namespace murk_original {
inline constexpr uint32_t kCreditRva = 0x209730;
inline constexpr uint32_t kAwardCallRva = 0x1fd827;
inline constexpr uint32_t kAwardReturnRva = 0x1fd82c;
inline constexpr uint32_t kGameDataManRva = 0x3c078d0;
inline constexpr uint32_t kMaxBalance = 999999999;
inline constexpr size_t kImageSize = 0x7c5d600;
inline constexpr uint32_t kPeTimestamp = 0x69e0dc2a;
inline constexpr std::array<uint8_t, 32> kExeSha256 = {
  0x95,0x45,0xe8,0x73,0x29,0x19,0xbb,0x6a,0x63,0x90,0x4c,0xb7,0x32,0x23,0x64,0x1b,
  0x3c,0x4f,0x9a,0x67,0x86,0x9b,0xe5,0x72,0x26,0x12,0xac,0xca,0x41,0x3e,0x8b,0x3a
};
// Exact unmodified bytes [RVA 209730, 20978B); copied from the pinned installed PE.
inline constexpr std::array<uint8_t, 91> kCreditBytes = {
  0x44,0x8b,0x81,0xd0,0x00,0x00,0x00,0x4c,0x8b,0xd1,0xb9,0xff,0xc9,0x9a,0x3b,0x41,
  0x8d,0x04,0x10,0x3b,0xc1,0x0f,0x4f,0xc1,0x45,0x33,0xc9,0x85,0xc0,0x41,0x8b,0xd1,
  0x0f,0x49,0xd0,0x41,0x89,0x92,0xd0,0x00,0x00,0x00,0x41,0x2b,0xd0,0x85,0xd2,0x7e,
  0x27,0x41,0x8b,0x8a,0x98,0x01,0x00,0x00,0x48,0x63,0xc2,0x48,0x03,0xc8,0xb8,0xff,
  0xff,0xff,0xff,0x48,0x3b,0xc8,0x48,0x0f,0x4f,0xc8,0x48,0x85,0xc9,0x4c,0x0f,0x49,
  0xc9,0x4d,0x89,0x8a,0x98,0x01,0x00,0x00,0x8b,0xc2,0xc3
};
inline constexpr std::array<uint8_t,5> kAwardCall = {0xe8,0x04,0xbf,0x00,0x00};
using CreditFn = int32_t(__fastcall*)(void*, int32_t);

inline bool HashFileReadOnly(const wchar_t* path, std::array<uint8_t,32>& out) {
  if (!path) return false;
  HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                         nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (f == INVALID_HANDLE_VALUE) return false;
  BCRYPT_ALG_HANDLE alg = nullptr;
  BCRYPT_HASH_HANDLE hash = nullptr;
  bool ok = false;
  if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0 &&
      BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) >= 0) {
    uint8_t block[65536]; DWORD n = 0;
    bool readOk = true;
    for (;;) {
      if (!ReadFile(f, block, sizeof(block), &n, nullptr)) { readOk = false; break; }
      if (!n) break;
      if (BCryptHashData(hash, block, n, 0) < 0) { readOk = false; break; }
    }
    if (readOk && n == 0 && BCryptFinishHash(hash, out.data(), (ULONG)out.size(), 0) >= 0) ok = true;
  }
  if (hash) BCryptDestroyHash(hash);
  if (alg) BCryptCloseAlgorithmProvider(alg,0);
  CloseHandle(f);
  return ok;
}

inline bool InExecutableSection(const uint8_t* image, size_t length, uint32_t rva, size_t bytes) {
  if (length < sizeof(IMAGE_DOS_HEADER)) return false;
  auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
  if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0 ||
      size_t(dos->e_lfanew) > length - sizeof(IMAGE_NT_HEADERS64)) return false;
  auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(image + dos->e_lfanew);
  if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
      nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
      nt->OptionalHeader.SizeOfImage != kImageSize || length != kImageSize ||
      nt->FileHeader.TimeDateStamp != kPeTimestamp ||
      (nt->OptionalHeader.ImageBase != 0x140000000ULL &&
       nt->OptionalHeader.ImageBase != reinterpret_cast<uintptr_t>(image))) return false;
  // The real loader writes the relocated base into this image's mapped PE header.
  // Accept only the pinned on-disk preferred base or this exact mapped address;
  // the full installed-file hash and original instruction bytes remain required.
  size_t sectionsOffset = size_t(dos->e_lfanew) + 4 + sizeof(IMAGE_FILE_HEADER) + nt->FileHeader.SizeOfOptionalHeader;
  if (sectionsOffset > length || nt->FileHeader.NumberOfSections > (length-sectionsOffset)/sizeof(IMAGE_SECTION_HEADER)) return false;
  auto s = reinterpret_cast<const IMAGE_SECTION_HEADER*>(image + sectionsOffset);
  for (unsigned i=0; i<nt->FileHeader.NumberOfSections; ++i) {
    uint64_t begin=s[i].VirtualAddress, end=begin+std::max(s[i].Misc.VirtualSize,s[i].SizeOfRawData);
    if ((s[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) && rva>=begin &&
        uint64_t(rva)+bytes<=end && uint64_t(rva)+bytes<=length) return true;
  }
  return false;
}
inline bool ValidateMappedImage(const uint8_t* image, size_t length,
                                const std::array<uint8_t,32>& installedExeSha) {
  if (!image || installedExeSha != kExeSha256 || length < size_t(kGameDataManRva)+sizeof(void*)) return false;
  if (!InExecutableSection(image,length,kCreditRva,kCreditBytes.size()) ||
      !InExecutableSection(image,length,kAwardCallRva,kAwardCall.size())) return false;
  return std::memcmp(image+kCreditRva,kCreditBytes.data(),kCreditBytes.size()) == 0 &&
         std::memcmp(image+kAwardCallRva,kAwardCall.data(),kAwardCall.size()) == 0;
}

inline bool ValidateInstalledImage(const wchar_t* installedExePath, const uint8_t* image, size_t length) {
  std::array<uint8_t,32> digest{};
  return HashFileReadOnly(installedExePath,digest) && ValidateMappedImage(image,length,digest);
}
struct Lease {
  uint64_t runGeneration;       // Monotonic, unique local session token, retained through result scene.
  double rewardMultiplier;      // Confirmed Eternal run's RewardMultiplier, captured before results.
  bool eternalConfirmed;
};
struct Receipt {
  uint64_t runGeneration = 0;
  int32_t originalAmount = 0, submittedAmount = 0, actualDelta = 0;
  uint32_t balanceBefore = 0, balanceAfter = 0;
  bool applied = false;
};
// The item builder is shared with other rewards. This one call constructs the
// expedition's Murk row, AFTER the caller has saved its unscaled 16-bit total.
inline constexpr uint32_t kRowRva=0x8b99f0, kMurkRowCall=0x1fcb56;
using RowFn=void*(__fastcall*)(void*,const uint32_t*,int32_t,const void*);
class Adapter {
public:
  // trampoline is the installed hook library's ORIGINAL entry, never the detoured address.
  Adapter(uintptr_t imageBase, CreditFn trampoline) : base_(imageBase), original_(trampoline) {}
  Adapter(const Adapter&) = delete;
  Adapter& operator=(const Adapter&) = delete;
  bool Arm(const Lease& in) {
    if (!in.runGeneration || !in.eternalConfirmed ||
        !std::isfinite(in.rewardMultiplier) || in.rewardMultiplier < 0) return false;
    std::lock_guard<std::mutex> lock(mu_);
    if (in.runGeneration <= lastGeneration_) return false;
    lastGeneration_ = in.runGeneration;
    lease_ = in;
    armed_ = true; claimed_ = false; receipt_ = {}; display_ = {};
    return true;
  }
  void Clear() {
    std::lock_guard<std::mutex> lock(mu_);
    armed_ = false; claimed_ = false; receipt_ = {}; display_ = {};
  }
  Receipt PollReceipt() const { std::lock_guard<std::mutex> lock(mu_); return receipt_; }
  // Called from Hook with the actual machine return PC. Public for isolated machine-code tests.
  int32_t Dispatch(void* profile, int32_t amount, uintptr_t callerReturn) {
    if (!original_) __fastfail(FAST_FAIL_INVALID_ARG);
    int32_t submitted = amount;
    uint32_t before = 0;
    uint64_t claimedRun = 0;
    if (amount > 0 && profile && callerReturn == base_ + kAwardReturnRva && profile == LocalProfile()) {
      std::lock_guard<std::mutex> lock(mu_);
      if (armed_ && !claimed_ && lease_.eternalConfirmed && TryRead32(profile,0xd0,before)) {
        if (before <= kMaxBalance) {
          claimed_ = true; claimedRun = lease_.runGeneration;
          const double factor = abyss::MurkMultiplierFromReward(lease_.rewardMultiplier);
          if (factor != 1.0) {
            const uint32_t headroom = kMaxBalance-before;
            // Bound BEFORE conversion to int32: original code adds in signed 32 bits.
            const uint32_t safe = std::min<uint32_t>(headroom,
              uint32_t(std::numeric_limits<int32_t>::max()-before));
            if (factor >= double(safe)/double(amount)) submitted = int32_t(safe);
            else submitted = int32_t(std::floor(double(amount)*factor + 0.5));
          }
        }
      }
    }
    // Exactly one original invocation on every intercepted call. Never writes balance here.
    const int32_t actual = original_(profile,submitted);
    if (claimedRun) {
      uint32_t after = 0;
      const bool verified = TryRead32(profile,0xd0,after) && after >= before &&
                            after-before == uint32_t(actual) && (actual > 0 || (actual == 0 && before == kMaxBalance));
      const bool consistent = verified && actual > 0;
      // Counterfactual is the exact original 32-bit add and clamp on the
      // same before balance. A changed argument at the cap may change nothing.
      const uint32_t wrapped = before + uint32_t(amount);
      int32_t signedSum = 0;
      std::memcpy(&signedSum,&wrapped,sizeof(signedSum));
      const int32_t unmodifiedDelta = std::clamp(signedSum,0,int32_t(kMaxBalance)) - int32_t(before);
      std::lock_guard<std::mutex> lock(mu_);
      if (armed_ && lease_.runGeneration == claimedRun && verified)
        display_ = {profile, GetCurrentThreadId(), GetTickCount64(), amount, actual};
      if (armed_ && lease_.runGeneration == claimedRun && consistent) {
        receipt_ = {claimedRun,amount,submitted,actual,before,after,
                    submitted != amount && actual != unmodifiedDelta};
      }
    }
    return actual;
  }
  // Only the native list construction on the awarding thread can consume it.
  // A second Murk item from 1FCA9D (converted reward) must keep its own count.
  static void SetRowOriginal(RowFn fn) { rowOriginal_.store(fn,std::memory_order_release); }
  static __declspec(noinline) void* __fastcall RowHook(void* out,const uint32_t* item,int32_t n,const void* extra) {
    auto* adapter=active_.load(std::memory_order_acquire);
    if (adapter && reinterpret_cast<uintptr_t>(_ReturnAddress())==adapter->base_+kMurkRowCall+5 &&
        item && *item==0x8000000au) n=adapter->DisplayCount(n);
    return rowOriginal_.load(std::memory_order_acquire)(out,item,n,extra);
  }
  // Bind only after ValidateMappedImage, trampoline creation, and disabling the detour until ready.
  bool Bind() { Adapter* expected=nullptr; return active_.compare_exchange_strong(expected,this); }
  void UnbindAfterDetourRemoved() { Adapter* expected=this; active_.compare_exchange_strong(expected,nullptr); Clear(); }
  static __declspec(noinline) int32_t __fastcall Hook(void* profile, int32_t amount) {
    auto* adapter=active_.load(std::memory_order_acquire);
    if (!adapter) __fastfail(FAST_FAIL_INVALID_ARG);
    return adapter->Dispatch(profile,amount,reinterpret_cast<uintptr_t>(_ReturnAddress()));
  }
private:
  // Keep SEH in leaf helpers without C++ objects; never catch the original credit call.
  static bool TryReadPointer(const void* address, void*& out) noexcept {
    __try { out = *reinterpret_cast<void* const*>(address); return true; }
    __except(EXCEPTION_EXECUTE_HANDLER) { out = nullptr; return false; }
  }
  static bool TryRead32(const void* p, size_t off, uint32_t& out) noexcept {
    __try { out = *reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(p)+off); return true; }
    __except(EXCEPTION_EXECUTE_HANDLER) { out = 0; return false; }
  }
  void* LocalProfile() const noexcept {
    void* manager = nullptr;
    void* profile = nullptr;
    if (!TryReadPointer(reinterpret_cast<const void*>(base_+kGameDataManRva),manager) || !manager) return nullptr;
    if (!TryReadPointer(static_cast<const uint8_t*>(manager)+8,profile)) return nullptr;
    return profile;
  }
  struct Display {
    void* profile{}; DWORD thread{}; ULONGLONG tick{}; int32_t base{},actual{};
  } display_;
  inline static std::atomic<RowFn> rowOriginal_{nullptr};
  int32_t DisplayCount(int32_t n) {
    std::lock_guard<std::mutex> lock(mu_);
    if (!armed_ || !display_.profile || display_.thread!=GetCurrentThreadId() ||
        display_.base!=n || GetTickCount64()-display_.tick>5000 || display_.profile!=LocalProfile()) return n;
    const auto actual=display_.actual;
    display_={};
    return actual;
  }
  uintptr_t base_;
  CreditFn original_;
  mutable std::mutex mu_;
  Lease lease_{};
  uint64_t lastGeneration_ = 0;
  bool armed_ = false, claimed_ = false;
  Receipt receipt_{};
  inline static std::atomic<Adapter*> active_{nullptr};
};
} // namespace murk_original





