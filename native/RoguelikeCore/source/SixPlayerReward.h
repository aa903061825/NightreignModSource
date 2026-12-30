#pragma once
#include "SixPlayerRewardAbi.generated.h"
// This continuation changes ONLY a locally committed reward transaction. The original
// NRSC factory lock, trampoline, handle remapping and packet handling remain intact.
// Clients 4..6 do not generate kill rewards. With [0x1439A79B6] set the factory 0x5769D0 skips
// the source-authority check (0x576A4D), so every machine generates a full set for each death, and the
// host keeps one by the creator bits +0xAA (0x57D37F): only 2 bits, player 4 writes 0 and skips
// the check, 5 / 6 read as 1 / 2. Since the 0x24 widening clients pass this gate, so player 4's
// whole set got in next to the first one and its shares joined the same groups (0x57A840): 6 choices
// per orb. Host and players 2 / 3 still generate; Core's own scoped requests are not touched.
struct ClientDuplicateSlots {UP everyMachine,session,gameData;};
inline ClientDuplicateSlots LiveClientDuplicateSlots() noexcept {return {imageBase+0x39A79B6,imageBase+0x3C21EC8,imageBase+0x3C078D0};}
Code ScopedClientRewardGate(UP accepted,UP rejected,const ClientDuplicateSlots& slots) {
 Code c;c.bytes({0x41,0x52,0x41,0x53,0x49,0xBB});c.u64(reinterpret_cast<UP>(&recipientScope));
 std::vector<std::size_t> normal;
 c.bytes({0xA8,0x01});normal.push_back(c.jcc(0x84)); // Native/offline already passes.
 // NRSC mode word: 0x4 = this machine's own lobby is set up (clients have it too), 0x20 = set when an
 // expedition starts. Online without 0x4 NRSC
 // rejects every native reward; a title-path rejoin never sets
 // 0x4 and got no kill/chest orbs for the rest of the run. In an expedition 0x20 counts as 0x4.
 c.bytes({0xA8,0x24});normal.push_back(c.jcc(0x85));
 c.bytes({0x65,0x44,0x8B,0x14,0x25,0x48,0,0,0,0x45,0x3B,0x13});normal.push_back(c.jcc(0x85));
 c.bytes({0x49,0x3B,0x7B,0x08});normal.push_back(c.jcc(0x85)); // RDI: exact source player.
 c.bytes({0x41,0x3B,0x73,0x10});normal.push_back(c.jcc(0x85)); // ESI: exact reward lot.
 // Authorization was derived by the exact production/debug ingress before
 // publishing the scope. Never maintain a divergent four-lot machine whitelist.
 c.bytes({0x41,0x83,0x7B,0x04,0x01});normal.push_back(c.jcc(0x85));
 c.bytes({0x41,0x83,0x7B,0x14,0x01});normal.push_back(c.jcc(0x82));
 c.bytes({0x41,0x83,0x7B,0x14,0x06});normal.push_back(c.jcc(0x87));
 c.bytes({0x41,0x83,0x7B,0x18,0x01});normal.push_back(c.jcc(0x85));
 c.bytes({0x41,0xC7,0x43,0x18,0,0,0,0,0x41,0xC7,0x43,0x1C,1,0,0,0});
 c.bytes({0x41,0x5B,0x41,0x5A});c.absolute(accepted);
 for(auto at:normal)c.label(at,c.b.size());c.bytes({0x41,0x5B,0x41,0x5A});
 // Original 0x2650B..0x2652B decision, with only branch destinations relocated and 0x4 widened to 0x24.
 c.bytes({0xA8,0x01});auto online=c.jcc(0x85);
 c.bytes({0x83,0xFE,0xFF});auto valid=c.jcc(0x85);c.absolute(rejected);
 c.label(online,c.b.size());c.bytes({0x83,0xFE,0xFF});auto invalid=c.jcc(0x84);
 // Alone, but NRSC still in the room it left (mode 0x41 all run: no orbs from sinners, bosses, camps; FB-66202247). The game's own session
 // tells: state 0 = nobody else, 3 host, 6 client. Nobody can make a second copy then, so the players 4..6 check below does not count either.
 c.bytes({0x41,0x53,0x49,0xBB});c.u64(slots.session);c.bytes({0x4D,0x8B,0x1B,0x4D,0x85,0xDB});auto noSession=c.jcc(0x84);
 c.bytes({0x41,0x83,0x7B,0x0C,0x00});auto inSession=c.jcc(0x85);c.bytes({0x41,0x5B});c.absolute(accepted);
 c.label(noSession,c.b.size());c.label(inSession,c.b.size());c.bytes({0x41,0x5B});
 c.bytes({0x83,0xE0,0x24});auto client=c.jcc(0x84);
 std::vector<std::size_t> keep;
 c.bytes({0x41,0x52,0x41,0x53,0x49,0xBB});c.u64(reinterpret_cast<UP>(&recipientScope));
 c.bytes({0x65,0x44,0x8B,0x14,0x25,0x48,0,0,0,0x45,0x3B,0x13});keep.push_back(c.jcc(0x84)); // Core's own request on this thread.
 c.bytes({0x49,0xBB});c.u64(slots.everyMachine);c.bytes({0x41,0x80,0x3B,0x00});keep.push_back(c.jcc(0x84));
 c.bytes({0x49,0xBB});c.u64(slots.session);c.bytes({0x4D,0x8B,0x1B,0x4D,0x85,0xDB});keep.push_back(c.jcc(0x84));
 c.bytes({0x41,0x83,0x7B,0x0C,0x03});keep.push_back(c.jcc(0x84)); // Host.
 c.bytes({0x49,0xBB});c.u64(slots.gameData);c.bytes({0x4D,0x8B,0x1B,0x4D,0x85,0xDB});keep.push_back(c.jcc(0x84));
 c.bytes({0x4D,0x8B,0x5B,0x08,0x4D,0x85,0xDB});keep.push_back(c.jcc(0x84));
 c.bytes({0x41,0x83,0x7B,0x08,0x04});keep.push_back(c.jcc(0x8C)); // PGD+8 < 4
 c.bytes({0x41,0x83,0x7B,0x08,0x06});keep.push_back(c.jcc(0x8F)); // PGD+8 > 6
 c.bytes({0x49,0xBB});c.u64(reinterpret_cast<UP>(&clientDuplicateRewardSkips));c.bytes({0xF0,0x41,0xFF,0x03});
 c.bytes({0x41,0x5B,0x41,0x5A});c.absolute(rejected);
 for(auto at:keep)c.label(at,c.b.size());c.bytes({0x41,0x5B,0x41,0x5A});c.absolute(accepted);
 c.label(valid,c.b.size());c.absolute(accepted);
 c.label(invalid,c.b.size());c.label(client,c.b.size());c.absolute(rejected);return c;
}
bool SixPlayerProviderGuards(UP nrsc) noexcept {
 if(!nrsc)return true;
 const bool ok=seamless_compat::Equal(nrsc+six_abi::gateRva,six_abi::gateBytes.data(),six_abi::gateBytes.size())
  &&seamless_compat::Equal(nrsc+six_abi::remapRva,six_abi::remapBytes.data(),six_abi::remapBytes.size())
  &&seamless_compat::Resolve(imageBase+six_abi::remapSiteRva)==nrsc+six_abi::remapRva
  &&Read<UP>(nrsc+six_abi::remapResumeSlotRva)==imageBase+six_abi::remapResumeRva;
 if(!ok)Log("INSTALL_REJECT|six_player_nrsc_scope_or_remap_contract|no_permission_patch");return ok;
}
