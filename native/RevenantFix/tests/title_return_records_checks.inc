// Drives the production title-return loader and room-change persistence on a
#include "../src/reconnect_record_store.hpp"
namespace title_return {
constexpr uint64_t kSelf = 0x0110000100000a01ull;
constexpr uint64_t kHost = 0x0110000100000a02ull;
constexpr uint64_t kMate = 0x0110000100000a03ull;
constexpr uint64_t kRoomA = 0x0186000010000001ull;
constexpr uint64_t kRunB = 0x0186000010000002ull;

std::string Hex(uint64_t v) {
  char b[32]; sprintf_s(b, "0x%016llx", static_cast<unsigned long long>(v)); return b;
}
std::string Record(uint64_t id, uint64_t lobby, uint32_t role, uint32_t generation = 1025) {
  char name[40]; sprintf_s(name, "[Record_%016llx]\r\n", static_cast<unsigned long long>(id));
  return name + ("steamId=" + Hex(id)) + "\r\nlobbyId=" + Hex(lobby) + "\r\nrecordKey=" + Hex(id) +
      "\r\nrecordRole=" + Hex(role) + "\r\nrecordHash32=" + Hex(0x1234) + "\r\ngeneration=" + Hex(generation) + "\r\n";
}
// A player's file after meeting `strangers` other teammates, then leaving kRunB.
std::string State(int strangers, uint64_t stored_b = kRunB, uint32_t generation = 1025) {
  std::string t = "[Transport]\r\nmasterLobbyId=" + Hex(kRoomA) + "\r\nexpeditionLobbyId=" + Hex(stored_b) +
      "\r\nownerSteamId=" + Hex(kHost) + "\r\nlocalSteamId=" + Hex(kSelf) +
      "\r\n[Reconnect]\r\nrecordKey=" + Hex(kSelf) + "\r\nplayerIndex=-1\r\ngameDataId=13\r\nrecordD4Id=2\r\nrecordHash32=" +
      Hex(0x7ce2404d) + "\r\ngeneration=" + Hex(generation) + "\r\nhostSteamId=" + Hex(kHost) + "\r\nlobbyId=" + Hex(kRunB) +
      "\r\nmasterLobbyId=" + Hex(kRoomA) + "\r\nrecordRole=" + Hex(kBhrcRecordRoleSelf) + "\r\n";
  t += Record(kSelf, kRunB, kBhrcRecordRoleSelf, generation);
  for (int i = 0; i < strangers; ++i) {
    t += Record(0x0110000200000000ull + i * 7919ull, 0x0186000020000000ull + i, kBhrcRecordRoleRemote);
  }
  t += Record(kHost, kRunB, kBhrcRecordRoleRemote) + Record(kMate, kRunB, kBhrcRecordRoleRemote);
  return t + "[NativeDescriptor]\r\npayload=00ff\r\n";
}
void Put(const std::filesystem::path& p, const std::string& t) {
  std::ofstream f(p, std::ios::binary | std::ios::trunc); f << t; f.close();
  Check(f.good(), "state fixture written");
  WritePrivateProfileStringW(nullptr, nullptr, nullptr, p.c_str());
}
size_t Records(const std::string& t) {
  size_t n = 0;
  for (size_t at = 0; (at = t.find("[Record_", at)) != std::string::npos; ++at) ++n;
  return n;
}
bool Load(uint32_t* count, uint64_t* hosts, const char** why) {
  PersistedReconnectIdentity id{};
#ifdef TITLE_RETURN_OLD_LOADER  // negative control: build this file on the base
  const bool ok = LoadBhrcStartupReconnectCandidate(&id, hosts, kBhrcStartupHostCandidateCapacity, count);
  *why = "old";
#else
  const bool ok = LoadBhrcStartupReconnectCandidate(&id, hosts, kBhrcStartupHostCandidateCapacity, count, why);
#endif
  if (ok) {
    Check(id.master_lobby_id == kRoomA && id.lobby_id == kRunB && id.host_steam_id == kHost &&
        id.record_key == kSelf && id.generation == 1025 && id.record_hash32 == 0x7ce2404d,
        "title return keeps the exact run");
  }
  return ok;
}
void Test(const std::filesystem::path& dir) {
  const auto path = dir / L"RevenantFixReconnect.ini";
  uint64_t hosts[kBhrcStartupHostCandidateCapacity]{};
  uint32_t count = 0;
  const char* why = nullptr;
  g_nrsc_steam_control_state = {};
  PublishNrscLobbySnapshot(0, 0, kSelf);
  for (const int strangers : {0, 300, 335, 336, 337, 338, 345, 2000, 5000}) {
    Put(path, State(strangers));
    const DWORD begin = GetTickCount();
    const bool ok = Load(&count, hosts, &why);
    const DWORD spent = GetTickCount() - begin;
    std::printf("title return: records=%d found=%d candidates=%u ms=%lu\n",
        strangers + 3, ok ? 1 : 0, count, spent);
    std::fflush(stdout);
    Check(ok, "title return found no matter how many teammates were met");
    Check(count == 2 && hosts[0] == kHost && hosts[1] == kMate, "only that run's teammates are asked, host first");
    Check(spent < 1000, "title gate does not stall");
  }
#ifndef TITLE_RETURN_OLD_LOADER
  // The teammate list is optional; everything that identifies the run is not.
  std::string text = State(0);
  text.resize(text.find("[Record_"));
  Put(path, text);
  Check(Load(&count, hosts, &why) && count == 1 && hosts[0] == kHost, "host alone is enough");
  Put(path, State(3, 0));
  Check(!Load(&count, hosts, &why) && !std::strcmp(why, "no_reconnect_candidate cause=no_previous_run"),
      "ended run refused with its cause");
  Put(path, State(3, kRunB, 0));
  Check(!Load(&count, hosts, &why) && !std::strcmp(why, "no_reconnect_candidate cause=own_record"),
      "unusable own record refused with its cause");

  // Entering another room drops the old teammates and nothing else.
  Put(path, State(2000));
  PublishNrscLobbySnapshot(kRoomA, kHost, kSelf);
  PublishNrscExpedition(kRoomA, kRunB);
  PersistNrscSteamControlState("title_return_same_room");
  Check(Records(Text(path)) == 2003 && Load(&count, hosts, &why), "same room prunes nothing");
  PublishNrscLobbySnapshot(0, 0, kSelf);
  PersistNrscSteamControlState("title_return_left_room");
  Check(Records(Text(path)) == 2003 && Load(&count, hosts, &why) && count == 2, "leaving the room keeps the way back");
  PublishNrscLobbySnapshot(0x777, kMate, kSelf);
  PersistNrscSteamControlState("title_return_new_room");
  const std::string after = Text(path);
  Check(Records(after) == 1 && after.find("[Record_0110000100000a01]") != std::string::npos,
      "new room keeps only the own record");
  Check(after.find("[NativeDescriptor]\r\npayload=00ff\r\n") != std::string::npos &&
      after.find("[Reconnect]\r\nrecordKey=" + Hex(kSelf)) != std::string::npos, "other sections stay byte for byte");
  Check(ReadIniU64(path.c_str(), L"Transport", L"masterLobbyId", 0) == 0x777 &&
      ReadIniU64(path.c_str(), L"Transport", L"expeditionLobbyId", 9) == 0 &&
      ReadIniU64(path.c_str(), L"Reconnect", L"generation", 0) == 1025, "profile API reads the replaced file");
  Check(!std::filesystem::exists(path.wstring() + L".tmp"), "no temporary left");
  Check(!Load(&count, hosts, &why), "the old run is not offered from another room");

  // The next run in that room is remembered, with records written by Win32.
  PublishNrscExpedition(0x777, 0x888);
  PersistNrscSteamControlState("title_return_new_run");
  constexpr wchar_t kNew[] = L"Record_0110000100000099";
  WriteIniU64Hex(path.c_str(), kNew, L"steamId", 0x0110000100000099ull);
  WriteIniU64Hex(path.c_str(), kNew, L"recordKey", 0x0110000100000099ull);
  WriteIniU64Hex(path.c_str(), kNew, L"lobbyId", 0x888);
  WriteIniU64Hex(path.c_str(), kNew, L"recordRole", kBhrcRecordRoleRemote);
  PersistedReconnectIdentity id{};
  Check(LoadBhrcStartupReconnectCandidate(&id, hosts, kBhrcStartupHostCandidateCapacity, &count, &why) &&
      id.lobby_id == 0x888 && count == 2 && hosts[0] == kMate && hosts[1] == 0x0110000100000099ull,
      "next run is remembered");

  std::wstring longest = path.wstring();
  longest.resize(MAX_PATH - 1, L'x');
  Check(!reconnect_records::ReplaceStateText(longest.c_str(), "x"), "longest path fails cleanly");

  // A locked file cannot be replaced: nothing is lost and the return still works.
  Put(path, State(400));
  const HANDLE lock = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
      OPEN_EXISTING, 0, nullptr);
  Check(lock != INVALID_HANDLE_VALUE, "state file held open without delete sharing");
  PublishNrscLobbySnapshot(0x999, kMate, kSelf);
  PersistNrscSteamControlState("title_return_locked");
  CloseHandle(lock);
  Check(Records(Text(path)) == 403 && !std::filesystem::exists(path.wstring() + L".tmp"), "failed replace changes nothing");
#endif
}
}  // namespace title_return
