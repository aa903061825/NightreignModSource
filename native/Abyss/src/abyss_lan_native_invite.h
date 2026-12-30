// The game's own 邀请成员 (expedition table → multiplayer tab; the button Seamless tells players to use)
// asks Steam's overlay for its invite window. In LAN mode Steam is the emulator, whose overlay stays off
// (it lost the D3D12 device), so the button did nothing. Here the emulator's friends interface
// hands those calls to our 邀请队友 list instead (abyss_lan_room.inc opens it on the next frame).
// On real Steam in a launcher room (abyss_lan_board.h) the overlay would list Steam friends, not the room: same list.
// Only on a LAN launch, and only while RevenantFix's bridge says its backend is the one launched: a game
// that fell back to real Steam keeps the real overlay. [Lan] native_invite=0 leaves the calls alone.
#pragma once
#include <Windows.h>
#include <atomic>
#include <cstdint>
#include <cstring>
#include "abyss_coop_v6.h"

namespace abyss_lan_native {
using LogFn = abyss_coop::LogFn;

// steam_api64's flat wrappers are `mov rax,[rcx]; jmp [rax+slot]`: they name each slot for this SDK.
inline int SlotOffset(const unsigned char* p) {
    if (!p || p[0] != 0x48 || p[1] != 0x8B || p[2] != 0x01) return -1;
    p += 3;
    if (*p == 0x48) ++p;   // rex.w on the jump
    int off = -1;
    if (p[0] == 0xFF && p[1] == 0xA0) std::memcpy(&off, p + 2, 4);
    else if (p[0] == 0xFF && p[1] == 0x60) off = static_cast<signed char>(p[2]);
    return off >= 0 && off < 0x800 && off % 8 == 0 ? off : -1;
}
// ActivateGameOverlay names a page; these two are where a game sends players to invite friends.
inline bool InvitePage(const char* page) { return page && (_stricmp(page, "LobbyInvite") == 0 || _stricmp(page, "Friends") == 0); }

struct State {
    std::atomic<bool> wanted{true};    // [Lan] native_invite
    std::atomic<bool> active{};        // the worker: LAN is on with the emulator behind it
    std::atomic<unsigned> opens{};     // calls taken, for the render thread
    std::atomic<unsigned> logged{};
    LogFn log{};
    bool tried{};                      // worker only: hooks go in once
    void* invite{}; void* inviteConnect{}; void* overlay{}; void* overlayEnabled{};   // the emulator's own
};
inline State state;

inline bool Note() { return state.log && state.logged.fetch_add(1) < 32; }
inline bool Take(const char* call) {
    if (!state.active.load()) return false;
    state.opens.fetch_add(1);
    if (Note()) state.log("ABYSS_LAN_NATIVE_INVITE|call=%s|list=open", call);
    return true;
}
inline void __fastcall Invite(void* self, std::uint64_t lobby) {
    if (Take("invite_dialog")) return;
    reinterpret_cast<void(__fastcall*)(void*, std::uint64_t)>(state.invite)(self, lobby);
}
inline void __fastcall InviteConnect(void* self, const char* connect) {
    if (Take("invite_dialog_connect")) return;
    reinterpret_cast<void(__fastcall*)(void*, const char*)>(state.inviteConnect)(self, connect);
}
inline void __fastcall Overlay(void* self, const char* page) {
    if (InvitePage(page) && Take("overlay_invite_page")) return;
    if (state.active.load() && Note()) state.log("ABYSS_LAN_NATIVE_OVERLAY|page=%.32s|passed=1", page ? page : "");
    reinterpret_cast<void(__fastcall*)(void*, const char*)>(state.overlay)(self, page);
}
// A game may ask whether the overlay works before it offers the invite window: in LAN mode it does now.
inline bool __fastcall OverlayEnabled(void* self) {
    const bool real = reinterpret_cast<bool(__fastcall*)(void*)>(state.overlayEnabled)(self);
    if (real || !state.active.load()) return real;
    static std::atomic<bool> said{};
    if (!said.exchange(true) && Note()) state.log("ABYSS_LAN_NATIVE_OVERLAY_ENABLED|real=0|reported=1");
    return true;
}

// The four slots, named by steam_api64's flat exports (-1: not found).
struct Slots { int invite = -1, inviteConnect = -1, overlay = -1, overlayEnabled = -1; };
inline int SlotOf(HMODULE api, const char* flat) { return api ? SlotOffset(reinterpret_cast<const unsigned char*>(GetProcAddress(api, flat))) : -1; }
inline Slots SlotsFrom(HMODULE api) {
    return {SlotOf(api, "SteamAPI_ISteamFriends_ActivateGameOverlayInviteDialog"), SlotOf(api, "SteamAPI_ISteamFriends_ActivateGameOverlayInviteDialogConnectString"),
            SlotOf(api, "SteamAPI_ISteamFriends_ActivateGameOverlay"), SlotOf(api, "SteamAPI_ISteamUtils_IsOverlayEnabled")};
}
// One slot of one vtable; the entry must already point into loaded code.
inline bool Patch(void* object, int off, const char* call, void* hook, void*& original) {
    const char* reason = nullptr;
    void** slot = nullptr; void* was = nullptr; HMODULE owner{};
    if (!object || off < 0) reason = "slot";
    else {
        slot = *reinterpret_cast<void***>(object) + off / 8;
        was = *slot;
        if (was == hook) return true;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR>(was), &owner)) reason = "target";
    }
    DWORD old{};
    if (!reason && !VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) reason = "protect";
    if (reason) { if (state.log) state.log("ABYSS_LAN_NATIVE_HOOK|call=%s|ok=0|reason=%s", call, reason); return false; }
    original = was;   // before the swap: a call racing it still finds the emulator's
    InterlockedExchangePointer(slot, hook);
    VirtualProtect(slot, sizeof(void*), old, &old);
    if (state.log) state.log("ABYSS_LAN_NATIVE_HOOK|call=%s|ok=1|slot=0x%x", call, unsigned(off));
    return true;
}
inline int Install(void* friends, void* utils, const Slots& s) {
    return int(Patch(friends, s.invite, "invite_dialog", reinterpret_cast<void*>(&Invite), state.invite)) +
           int(Patch(friends, s.inviteConnect, "invite_dialog_connect", reinterpret_cast<void*>(&InviteConnect), state.inviteConnect)) +
           int(Patch(friends, s.overlay, "overlay", reinterpret_cast<void*>(&Overlay), state.overlay)) +
           int(Patch(utils, s.overlayEnabled, "overlay_enabled", reinterpret_cast<void*>(&OverlayEnabled), state.overlayEnabled));
}
// The LAN worker, every step: `lan` is the bridge's word that the emulator is the backend.
inline void Track(bool lan, void* friends, void* utils, HMODULE api, LogFn log) {
    const bool on = lan && state.wanted.load();
    if (on && !state.tried) { state.tried = true; state.log = log; Install(friends, utils, SlotsFrom(api)); }
    if (state.active.exchange(on) != on && log) log("ABYSS_LAN_NATIVE_ACTIVE|on=%u", unsigned(on));
}
// Render thread: the game asked for the invite window since the last frame.
inline bool TakeOpen() { return state.opens.exchange(0) != 0; }
}  // namespace abyss_lan_native
