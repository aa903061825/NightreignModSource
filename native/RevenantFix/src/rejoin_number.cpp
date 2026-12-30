#include "core.hpp"

namespace revenantfix::internal {

// the host".

// A teammate who joins again mid-run tells every guest his player number with
// game message 0x27 (FUN_140ddde80). The guest writes it to the session row
// (row+D4), but to the player data (PGD+8) only when the identity -> number
// table at session+168 agrees. That table is filled at departure and holds
// three entries (FUN_1404d3390: count >= 3 returns), so in a party of 4..6
// some members are never in it. For them PGD+8 keeps the -1 that the leave
// wrote (1FDDAD), the character is built from it (3E484D, 3E592F) and gets the
// id 0x3FFFF: not the player group, no slot. Hits sent to that id reach nobody
// on the owner's machine (51F229), and hits include revives. The host numbers
// the row and the player data together (DF5F54, DF5F6C), so it never had this.

// The number is already range checked (DDDF5D), not in use (DDDFA6) and
// written to the row (DDE004) at this point, so the row is the authority.

namespace {
constexpr size_t kRejoinNumberHookSlot = 193;
constexpr uintptr_t kNumberCheckCallRva = 0xdde05b;
constexpr uintptr_t kNumberCheckRva = 0xdf0a90;  // bool(session, key*, number)
using NumberCheckFn = uint8_t(__fastcall*)(void*, const uint64_t*, int32_t);
}  // namespace

bool RejoinNumberMatchesRow(const uint8_t* row, int32_t number) {
  return row != nullptr && number >= 1 && number <= 0x270d &&
      ReadU8(row + 0xe1, 1) == 0 &&     // a teammate, not this player
      ReadU8(row + 0xe5, 0xff) == 0 &&  // not being removed
      ReadI32(row + 0xd4, -1) == number;
}

uint8_t __fastcall HookRejoinNumberCheck(void* session, const uint64_t* key, int32_t number) {
  const uint64_t peer = key != nullptr ? *key : 0;
  const uint8_t native =
      reinterpret_cast<NumberCheckFn>(g_game_base + kNumberCheckRva)(session, key, number);
  if (native != 0) return native;
  const bool accept = RejoinNumberMatchesRow(FindSessionRecordByKey(session, peer), number);
  Log("BHRC rejoin_number peer=%016llx number=%d phase=%d accepted=%d",
      static_cast<unsigned long long>(peer), number,
      ReadI32(static_cast<const uint8_t*>(session) + 0x10, -1), accept ? 1 : 0);
  return accept ? 1 : 0;
}

bool InstallRejoinNumberHook() {
  // call df0a90 / test al,al / je dde0cf / mov eax,[rbp+18] / mov [rbx+8],eax
  constexpr uint8_t site[] = {0xe8, 0x30, 0x2a, 0x01, 0x00, 0x84, 0xc0, 0x74, 0x6b,
                              0x8b, 0x45, 0x18, 0x89, 0x43, 0x08};
  uint8_t actual[sizeof(site)]{};
  const bool match = g_game_base != 0 &&
      ReadCodeBytes(reinterpret_cast<void*>(g_game_base + kNumberCheckCallRva), actual,
                    sizeof(actual)) &&
      std::memcmp(actual, site, sizeof(site)) == 0;
  const bool ok = match &&
      InstallBhrcCallRelay(kRejoinNumberHookSlot, kNumberCheckCallRva, kNumberCheckRva,
                           reinterpret_cast<void*>(HookRejoinNumberCheck), "RF/rejoin_number");
  if (ok) Log("BHRC rejoin_number install result=ready");
  else LogWarn("BHRC rejoin_number install result=%s", match ? "relay_failed" : "signature_mismatch");
  return ok;
}

}  // namespace revenantfix::internal
