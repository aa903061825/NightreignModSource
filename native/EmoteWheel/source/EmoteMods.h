#pragma once
// Emotes sent by mods. Two ways in: a mod's DLL calls EldenNR_EmoteApiV1 (api/EldenNR_EmoteApiV1.h), or an author pack ships
// emotes/emotes.json next to its content folder, "when the player gets this effect, send this picture". Both only ask; the
// sending, muting, transfer and display are those of the player's own stickers. Text and gestures are not offered.
#include "EmoteApi.h"
#include <cstdint>
#include <string>

namespace ew::mods {
using U64 = std::uint64_t;
// Worker thread, once, after library::Start: the settings, then the tables of the author packs active in this run.
void Start(const std::wstring& root) noexcept;
void Configure(bool enabled, std::uint32_t durationMs) noexcept;
// Worker thread, every pass: hands a waiting emote to the network.
void Tick(U64 now) noexcept;
// Game thread. Fires on an effect that just appeared on the player's own character.
bool WantsEffects() noexcept;
void Effects(U64 actor, U64 handle, U64 now) noexcept;
// Any mod registered (the settings panel shows its switch).
bool Any() noexcept;
// Outside a party: shown on this screen only, like the player's own.
bool LocalWaiting() noexcept;
bool TakeLocal(Choice& choice, U64 now) noexcept;
}
