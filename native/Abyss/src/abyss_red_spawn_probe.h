#pragma once
#include "abyss_native_menu.h"
namespace abyss_red_spawn {
// Pinned 1FE740 getter reads this manager byte; 6B7A48 admits mode 2.
// Depth is a virtual call in the generator and is deliberately not guessed.
inline constexpr std::uintptr_t ManagerRva = 0x3c078d0;
inline constexpr std::size_t ModeOffset = 0xda;
struct Snapshot { bool valid{}; std::uint8_t mode{0xff}; };
inline Snapshot Inspect(std::uintptr_t image, abyss_menu::ReadMemory read = abyss_menu::ReadProcess, void* context = nullptr) noexcept {
    Snapshot snapshot{}; std::uintptr_t manager{};
    if(image && read(context,image+ManagerRva,&manager,sizeof manager) && manager &&
       read(context,manager+ModeOffset,&snapshot.mode,sizeof snapshot.mode)) snapshot.valid=true;
    return snapshot;
}
}
