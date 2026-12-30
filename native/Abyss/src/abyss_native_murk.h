#pragma once
// Process-local connection to the pinned original expedition currency consumer.
// This runtime never edits an on-disk executable or writes a currency balance itself.
#include "abyss_native_murk_original.h"
#include "MinHook.h"
#include <atomic>
#include <new>

namespace abyss_native_murk {
using LogFn = void (*)(const char*, ...);

class Runtime {
public:
    bool Install(uintptr_t image, const wchar_t* gamePath, LogFn log) {
        if (Ready()) return true;
        log_ = log;
        const size_t length = ImageLength(image);
        if (!Validate(gamePath, image, length)) {
            if (log_) log_("ABYSS_MURK_INSTALL|ready=0|reason=exact_image_or_original_callsite_mismatch|ordinary_credit_untouched=1");
            return false;
        }
        void* target = reinterpret_cast<void*>(image + murk_original::kCreditRva);
        void* original = nullptr;
        const MH_STATUS create = MH_CreateHook(target,
            reinterpret_cast<void*>(&murk_original::Adapter::Hook), &original);
        if (create != MH_OK || !original) {
            if (log_) log_("ABYSS_MURK_INSTALL|ready=0|reason=hook_create|status=%d|ordinary_credit_untouched=1", int(create));
            return false;
        }
        auto* adapter = new (std::nothrow) murk_original::Adapter(
            image, reinterpret_cast<murk_original::CreditFn>(original));
        if (!adapter || !adapter->Bind()) {
            MH_RemoveHook(target);
            delete adapter;
            if (log_) log_("ABYSS_MURK_INSTALL|ready=0|reason=adapter_bind|ordinary_credit_untouched=1");
            return false;
        }
        const MH_STATUS enable = MH_EnableHook(target);
        if (enable != MH_OK) {
            MH_RemoveHook(target);
            adapter->UnbindAfterDetourRemoved();
            delete adapter;
            if (log_) log_("ABYSS_MURK_INSTALL|ready=0|reason=hook_enable|status=%d", int(enable));
            return false;
        }
        target_ = target;
        // The installed adapter intentionally has process lifetime. DllMain must not
        // destroy a live detour/mutex while other game threads are still returning.
        adapter_.store(adapter, std::memory_order_release);
        // Optional display correction. Never disable crediting on a UI conflict.
        const bool display = InstallRow(image);
        if (log_) log_("ABYSS_MURK_RESULT|ready=%d|caller=1FCB56",int(display));
        if (log_) log_("ABYSS_MURK_INSTALL|ready=1|credit_rva=%08X|award_call_rva=%08X|local_profile_only=1|balance_writes=original_only",
                       murk_original::kCreditRva, murk_original::kAwardCallRva);
        return true;
    }

    bool Ready() const noexcept { return adapter_.load(std::memory_order_acquire) != nullptr; }

    // Only the confirmed run lifecycle calls this, never a settings-panel callback.
    bool ArmConfirmed(uint64_t generation, double rewardMultiplier) {
        auto* adapter = adapter_.load(std::memory_order_acquire);
        if (!adapter || !generation) return false;
        if (generation == confirmedGeneration_) return true;
        const murk_original::Lease lease{generation, rewardMultiplier, true};
        if (!adapter->Arm(lease)) return false;
        confirmedGeneration_ = generation;
        lastLoggedGeneration_ = 0;
        if (log_) log_("ABYSS_MURK_ARM|run=%llu|reward_multiplier=%.9g|murk_multiplier=%.9g|confirmed_run=1",
                       static_cast<unsigned long long>(generation), rewardMultiplier,
                       abyss::MurkMultiplierFromReward(rewardMultiplier));
        return true;
    }

    void Clear(const char* reason) {
        auto* adapter = adapter_.load(std::memory_order_acquire);
        if (adapter) adapter->Clear();
        if (confirmedGeneration_ && log_)
            log_("ABYSS_MURK_CLEAR|run=%llu|reason=%s",
                 static_cast<unsigned long long>(confirmedGeneration_), reason ? reason : "unspecified");
        confirmedGeneration_ = 0;
        lastLoggedGeneration_ = 0;
    }

    murk_original::Receipt Poll() {
        auto* adapter = adapter_.load(std::memory_order_acquire);
        if (!adapter) return {};
        const auto receipt = adapter->PollReceipt();
        if (receipt.runGeneration && (receipt.runGeneration != lastLoggedGeneration_ ||
                                     receipt.balanceAfter != lastLoggedBalance_ ||
                                     receipt.balanceBefore != lastLoggedBefore_)) {
            lastLoggedGeneration_ = receipt.runGeneration;
            lastLoggedBalance_ = receipt.balanceAfter;
            lastLoggedBefore_ = receipt.balanceBefore;
            if (log_) log_("ABYSS_MURK_RECEIPT|run=%llu|native_base=%d|submitted=%d|actual_delta=%d|balance_before=%u|balance_after=%u|scaled=%u|original_call=1",
                static_cast<unsigned long long>(receipt.runGeneration), receipt.originalAmount,
                receipt.submittedAmount, receipt.actualDelta, receipt.balanceBefore,
                receipt.balanceAfter, unsigned(receipt.applied));
        }
        return receipt;
    }

    uint64_t ConfirmedGeneration() const noexcept { return confirmedGeneration_; }

#if defined(ABYSS_NATIVE_MURK_TEST)
    // Tests own all fixture threads. Never call from DLL_PROCESS_DETACH.
    bool UninstallForTest() {
        auto* adapter = adapter_.load(std::memory_order_acquire);
        if (!adapter) return true;
        if (rowTarget_) {
            if (MH_DisableHook(rowTarget_) != MH_OK || MH_RemoveHook(rowTarget_) != MH_OK) return false;
            rowTarget_=nullptr;
            murk_original::Adapter::SetRowOriginal(nullptr);
        }
        if (MH_DisableHook(target_) != MH_OK || MH_RemoveHook(target_) != MH_OK) return false;
        adapter_.store(nullptr, std::memory_order_release);
        adapter->UnbindAfterDetourRemoved();
        delete adapter;
        target_ = nullptr;
        confirmedGeneration_ = 0;
        return true;
    }
#endif

private:
    void* rowTarget_ = nullptr;
    static bool RowMatches(uintptr_t image) noexcept {
        // Install already validated the file hash, architecture and PE layout.
        static constexpr uint8_t entry[]={0x4c,0x8b,0xdc,0x49,0x89,0x4b,0x08,0x53,0x48,0x83,0xec,0x40};
        static constexpr uint8_t call[]={0xe8,0x95,0xce,0x6b,0};
        __try {
            return std::memcmp(reinterpret_cast<void*>(image+murk_original::kRowRva),entry,sizeof entry)==0 &&
                   std::memcmp(reinterpret_cast<void*>(image+murk_original::kMurkRowCall),call,sizeof call)==0;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    bool InstallRow(uintptr_t image) {
        if (!RowMatches(image)) return false;
        void* target=reinterpret_cast<void*>(image+murk_original::kRowRva);
        void* original=nullptr;
        if (MH_CreateHook(target,reinterpret_cast<void*>(&murk_original::Adapter::RowHook),&original)!=MH_OK) return false;
        murk_original::Adapter::SetRowOriginal(reinterpret_cast<murk_original::RowFn>(original));
        if (!original || MH_EnableHook(target)!=MH_OK) {
            MH_RemoveHook(target);
            murk_original::Adapter::SetRowOriginal(nullptr);
            return false;
        }
        rowTarget_=target;
        return true;
    }
    static size_t ImageLength(uintptr_t image) noexcept {
        __try {
            if (!image) return 0;
            const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
            if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0 || dos->e_lfanew > 0x1000) return 0;
            const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(image + dos->e_lfanew);
            if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;
            return nt->OptionalHeader.SizeOfImage;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }
    static bool Validate(const wchar_t* path, uintptr_t image, size_t length) noexcept {
        __try {
            return murk_original::ValidateInstalledImage(path, reinterpret_cast<const uint8_t*>(image), length);
        } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    std::atomic<murk_original::Adapter*> adapter_{nullptr};
    void* target_ = nullptr;
    LogFn log_ = nullptr;
    uint64_t confirmedGeneration_ = 0;
    uint64_t lastLoggedGeneration_ = 0;
    uint32_t lastLoggedBalance_ = 0, lastLoggedBefore_ = 0;
};
inline Runtime runtime;
} // namespace abyss_native_murk
