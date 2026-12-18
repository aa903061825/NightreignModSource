// Included inside the existing fixture's namespace. Drives the real
// LobbyChatUpdate hook with nrsc's own layout (context-0x88 -> state,
// state+8 local, +0x120 master A, +0x128 owner).
unsigned member_events_forwarded = 0;
void __fastcall FakeNrscLobbyMemberEvent(void*, uint64_t*) { ++member_events_forwarded; }
void TestPeerLostLobbyScope() {
  constexpr uint64_t kMasterA = 100, kLobbyB = 500, kLocal = 7, kPeer = 9, kOther = 11;
  uint64_t state[0x140 / 8]{};
  state[1] = kLocal; state[0x120 / 8] = kMasterA; state[0x128 / 8] = kLocal;
  uint64_t context_block[0x100 / 8]{};
  void* const context = reinterpret_cast<uint8_t*>(context_block) + 0x90;
  context_block[(0x90 - 0x88) / 8] = reinterpret_cast<uint64_t>(state);
  const auto saved = g_nrsc_lobby_member_event;
  g_nrsc_lobby_member_event = FakeNrscLobbyMemberEvent;
  g_nrsc_steam_control_state = {};
  PublishNrscLobbySnapshot(kMasterA, kLocal, kLocal);
  const auto fire = [&](uint64_t lobby, uint64_t who, uint32_t flags) {
    uint64_t data[4]{lobby, who, who, flags};
    HookNrscLobbyMemberEvent(context, data);
  };
  SetNrscPeerActive(kPeer, true, "fixture");
  SetNrscPeerActive(kOther, true, "fixture");
  g_bhrc_host_admission_attempts[0] = {};
  g_bhrc_host_admission_attempts[0].valid = true;
  g_bhrc_host_admission_attempts[0].steam_id = kPeer;

  fire(kLobbyB, kPeer, 2);
  Check(IsNrscPeerActive(kPeer), "leaving the expedition lobby keeps the A peer active");
  Check(!g_bhrc_host_admission_attempts[0].valid, "expedition lobby leave still drops that member's admission");
  fire(kLobbyB, kOther, 4);
  Check(IsNrscPeerActive(kOther), "expedition lobby disconnect keeps the A peer active");
  fire(kLobbyB, kPeer, 1);
  Check(IsNrscPeerActive(kPeer), "next expedition starts with the peer still active");
  fire(kLobbyB, kLocal, 2);
  Check(member_events_forwarded == 4, "every event still reaches nrsc");

  fire(kMasterA, kPeer, 2);
  Check(!IsNrscPeerActive(kPeer) && IsNrscPeerActive(kOther), "leaving A clears exactly that peer");
  for (const uint32_t flags : {4u, 8u, 16u}) {
    SetNrscPeerActive(kPeer, true, "fixture");
    fire(kMasterA, kPeer, flags);
    Check(!IsNrscPeerActive(kPeer), "A disconnect, kick and ban clear the peer");
  }
  SetNrscPeerActive(kPeer, true, "fixture");
  state[0x120 / 8] = 0;
  fire(0, kPeer, 2);
  fire(kMasterA, kPeer, 2);
  Check(IsNrscPeerActive(kPeer), "no tracked A means nrsc itself ignores the event");

  SetNrscPeerActive(kPeer, false, "fixture");
  SetNrscPeerActive(kOther, false, "fixture");
  g_nrsc_lobby_member_event = saved;
  g_nrsc_steam_control_state = {};
  PublishNrscMemberContext(nullptr);
}
