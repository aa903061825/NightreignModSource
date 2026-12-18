#include "core.hpp"
#include "reconnect_maintenance.hpp"
#include "abyss_reconnect_abi.h"
extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_ReconnectAbyssTransportV1(abyss_reconnect::Snapshot* output) {
 using namespace revenantfix::internal;
 if(!output||output->version!=1||output->size!=sizeof(*output))return 0;
 const auto transport=SnapshotNrscSteamControlState();
 const auto authority=SnapshotNativeExpeditionAuthority();
 abyss_reconnect::Snapshot s;
 s.master=transport.current_master_lobby_id;s.savedMaster=transport.last_master_lobby_id;
 s.expedition=transport.expedition_lobby_id;s.owner=transport.owner_steam_id;
 s.self=transport.local_steam_id;s.generation=transport.generation;s.revision=transport.revision;
 // Saved A/B locates a reconnect target; it never establishes a live expedition.
 if(authority.valid&&authority.local_steam_id==s.self&&authority.master_lobby_id==s.savedMaster&&
    (!s.master||s.master==authority.master_lobby_id)){
  void* session=ReadGameGlobalPtr(kNetModeManagerPtrRva);
  const auto managerId=session?ReadU32(static_cast<uint8_t*>(session)+8,0):0;
  const auto lookup=ReadBhrcNativeManagerRegistry(session,managerId);
  const auto descriptor=ReadCommittedNativeExpeditionDescriptor();
  s.nativeLive=session&&!lookup.read_fault&&lookup.manager==authority.native_manager&&managerId==authority.manager_id&&
   lookup.manager&&ReadU32(static_cast<uint8_t*>(lookup.manager)+0x698,0)==managerId&&
   ReadU32(static_cast<uint8_t*>(lookup.manager)+0x69c,0xffffffffu)==2&&
   ReadU64(static_cast<uint8_t*>(lookup.manager)+0x870,0)==authority.lobby_id&&
   RvaOf(reinterpret_cast<const void*>(ReadU64(lookup.manager,0)))==kNativeSteamLobbyManagerVtableRva&&
   descriptor.valid&&descriptor.lobby_id==authority.lobby_id;
  if(s.nativeLive){s.expedition=authority.lobby_id;s.savedMaster=authority.master_lobby_id;s.owner=authority.owner_steam_id;}
 }
 const auto after=SnapshotNrscSteamControlState();
 if(after.generation!=transport.generation||after.revision!=transport.revision)return 0;
 *output=s;return 1;
}
