// Full-PGD traffic: encoding 3 (base-dictionary
// LZ), the ACK's LZ flag, the per-peer tick budget and the backoff for
// unacknowledged whole-body chunks. Included after full_pgd_delta_checks.inc,
// inside the same anonymous namespace; uses its helpers.

void SetUpTrafficHost() {
  // Local 7 hosts A=100/B=500 at authority generation 7; 8 and 9 are members.
  g_nrsc_steam_control_state = {};
  PublishNrscLobbySnapshot(100, 7, 7);
  PublishNrscExpedition(100, 500);
  g_bhrc_native_expedition_authority = Authority(7);
  g_config.enable_nrsc_steam_control = true;
  InterlockedExchange(&g_nrsc_bridge_install_state, 2);
  static int fake_interface = 0;
  g_steam_networking_messages = &fake_interface;
  g_steam_messages_send = DeltaFakeSend;
  g_steam_messages_receive = DeltaFakeReceive;
  for (auto& peer : g_active_nrsc_peer_steam_ids) peer = 0;
  g_active_nrsc_peer_steam_ids[0] = 8;
  g_active_nrsc_peer_steam_ids[1] = 9;
  ResetDeltaFixture();
}
void TearDownTrafficHost() {
  ResetDeltaFixture();
  for (auto& peer : g_active_nrsc_peer_steam_ids) peer = 0;
  g_steam_networking_messages = nullptr;
  g_steam_messages_send = nullptr;
  g_steam_messages_receive = nullptr;
  InterlockedExchange(&g_nrsc_bridge_install_state, 0);
  g_bhrc_native_expedition_authority = {};
  g_nrsc_steam_control_state = {};
}
// Inventory-like body: one 48-byte record template repeated with small
// differences, zero gaps between groups. Compresses well, as real PGD does.
std::vector<uint8_t> RepeatingBody(uint32_t size) {
  std::vector<uint8_t> record(48);
  for (auto& byte : record) byte = static_cast<uint8_t>(DeltaRand());
  std::vector<uint8_t> body(size, 0);
  uint32_t at = 0;
  for (uint32_t n = 0; at + record.size() < size; ++n) {
    std::memcpy(body.data() + at, record.data(), record.size());
    body[at] = static_cast<uint8_t>(n);
    body[at + 1] = static_cast<uint8_t>(n >> 8);
    at += static_cast<uint32_t>(record.size()) + (n % 16 == 15 ? 256 : 0);
  }
  return body;
}
void AckFromFlagged(uint64_t peer, const BhrcFullPgdSnapshotKey& key) {
  AckFrom(peer, key, static_cast<uint16_t>(1 | kBhrcFullPgdAckFlagLz));
}
BhrcFullPgdUnackedFull* UnackedEntry(uint64_t peer, uint64_t owner) {
  for (auto& e : g_bhrc_full_pgd_unacked_full)
    if (e.valid && e.peer_steam_id == peer && e.owner_steam_id == owner) return &e;
  return nullptr;
}
bool Pending(uint64_t owner) {
  for (const auto& s : g_bhrc_full_pgd_hot_snapshots)
    if (s.valid && s.owner_steam_id == owner) return s.publish_pending;
  return false;
}
std::vector<uint8_t> LzPacketBytes(uint64_t sender, uint64_t owner, uint64_t revision,
                                   BhrcFullPgdTransferPurpose purpose, const std::vector<uint8_t>* base,
                                   uint64_t base_revision, const std::vector<uint8_t>& next,
                                   const std::vector<uint8_t>* forced = nullptr) {
  std::vector<uint8_t> encoded(next.size());
  uint32_t size = 0;
  if (forced != nullptr) {
    encoded = *forced;
    size = static_cast<uint32_t>(forced->size());
  } else {
    size = EncodeBhrcFullPgdLz(base ? base->data() : nullptr, base ? static_cast<uint32_t>(base->size()) : 0,
        next.data(), static_cast<uint32_t>(next.size()), encoded.data(), static_cast<uint32_t>(encoded.size()));
  }
  std::vector<uint8_t> bytes(offsetof(RevenantFixFullPgdDeltaPacket, payload) + size, 0);
  auto* packet = reinterpret_cast<RevenantFixFullPgdDeltaPacket*>(bytes.data());
  packet->header.magic = kRevenantFixSteamControlPacketMagic;
  packet->header.version = kRevenantFixSteamControlPacketVersion;
  packet->header.type = kRevenantFixSteamControlPacketTypeFullPgdDelta;
  packet->header.sender_steam_id = sender; packet->header.target_steam_id = 7; packet->header.lobby_id = 100;
  packet->header.flags = static_cast<uint32_t>(purpose);
  packet->owner_steam_id = owner; packet->master_lobby_id = 100; packet->expedition_lobby_id = 500;
  packet->authority_commit_seq = 7; packet->codec_version = 308; packet->snapshot_revision = revision;
  packet->total_size = static_cast<uint32_t>(next.size());
  packet->total_hash32 = BhrcFnv1a32(next.data(), static_cast<uint32_t>(next.size()));
  if (base) {
    packet->base_revision = base_revision; packet->base_size = static_cast<uint32_t>(base->size());
    packet->base_hash32 = BhrcFnv1a32(base->data(), static_cast<uint32_t>(base->size()));
  }
  packet->encoded_size = size;
  packet->encoded_hash32 = BhrcFnv1a32(encoded.data(), size);
  packet->purpose = static_cast<uint16_t>(purpose);
  packet->encoding = kBhrcFullPgdDeltaEncodingLz;
  std::memcpy(packet->payload, encoded.data(), size);
  return bytes;
}
void Deliver(uint64_t sender, const std::vector<uint8_t>& bytes) {
  HandleRevenantFixFullPgdDelta(sender, *reinterpret_cast<const RevenantFixFullPgdDeltaPacket*>(bytes.data()), bytes.size());
}

void TestFullPgdLzCodec() {
  const auto base = RepeatingBody(230000);
  std::vector<uint8_t> out(base.size()), rebuilt(base.size());
  const uint32_t zero = EncodeBhrcFullPgdDelta(nullptr, 0, base.data(), 230000, out.data(), 229999);
  uint32_t lz = EncodeBhrcFullPgdLz(nullptr, 0, base.data(), 230000, out.data(), 229999);
  Check(lz != 0 && (zero == 0 || lz < zero / 4), "lz keyframe of a repeating body is far smaller than zero-run");
  Check(DecodeBhrcFullPgdLz(nullptr, 0, out.data(), lz, rebuilt.data(), 230000) && rebuilt == base,
        "lz keyframe round trip");
  auto shifted = base;
  shifted.insert(shifted.begin() + 50000, 120, 0x33);
  std::vector<uint8_t> out2(shifted.size()), rebuilt2(shifted.size());
  const uint32_t xor_size = EncodeBhrcFullPgdDelta(base.data(), 230000, shifted.data(),
      static_cast<uint32_t>(shifted.size()), out2.data(), static_cast<uint32_t>(out2.size()));
  lz = EncodeBhrcFullPgdLz(base.data(), 230000, shifted.data(), static_cast<uint32_t>(shifted.size()),
      out2.data(), static_cast<uint32_t>(out2.size()));
  Check(lz != 0 && lz < 64 && (xor_size == 0 || xor_size > 1000), "an insertion costs a few bytes in lz, kilobytes in xor");
  Check(DecodeBhrcFullPgdLz(base.data(), 230000, out2.data(), lz, rebuilt2.data(),
            static_cast<uint32_t>(rebuilt2.size())) && rebuilt2 == shifted, "lz shifted round trip");
  Check(!DecodeBhrcFullPgdLz(base.data(), 230000, out2.data(), lz - 1, rebuilt2.data(),
            static_cast<uint32_t>(rebuilt2.size())), "truncated lz rejected");
  std::vector<uint8_t> trailing(out2.begin(), out2.begin() + lz);
  trailing.push_back(0);
  Check(!DecodeBhrcFullPgdLz(base.data(), 230000, trailing.data(), static_cast<uint32_t>(trailing.size()),
            rebuilt2.data(), static_cast<uint32_t>(rebuilt2.size())), "trailing lz bytes rejected");
  const uint8_t empty_record[] = {0, 0};
  Check(!DecodeBhrcFullPgdLz(nullptr, 0, empty_record, 2, rebuilt.data(), 4), "lz empty record rejected");
  // literal 1, match 3 from the expected source: with no base, source == destination.
  const uint8_t self_copy[] = {0x00, 0x03, 0x00};
  Check(!DecodeBhrcFullPgdLz(nullptr, 0, self_copy, sizeof(self_copy), rebuilt.data(), 3), "lz copy from the byte being written rejected");
  // 1 literal, then a 3-byte copy one back (run): rebuilds "aaaa".
  const uint8_t run[] = {0x01, 'a', 0x03, 0x02 + 1};  // code 3 = explicit, zigzag(-1) = 1
  std::vector<uint8_t> four(4);
  Check(DecodeBhrcFullPgdLz(nullptr, 0, run, sizeof(run), four.data(), 4) &&
        four == std::vector<uint8_t>{'a', 'a', 'a', 'a'}, "lz overlapping copy repeats bytes");
  const uint8_t before_window[] = {0x01, 'a', 0x03, 0x02 + 3};  // zigzag(-2): one before position 0
  Check(!DecodeBhrcFullPgdLz(nullptr, 0, before_window, sizeof(before_window), four.data(), 4), "lz source before the window rejected");
  const uint8_t past_end[] = {0x01, 'a', 0x09, 0x03};
  Check(!DecodeBhrcFullPgdLz(nullptr, 0, past_end, sizeof(past_end), four.data(), 4), "lz match past the target rejected");
  // Random edits, insertions and removals, with and without a base.
  for (int iteration = 0; iteration < 300; ++iteration) {
    auto b = DeltaRand() % 2 ? DeltaBody(432 + DeltaRand() % 20000) : RepeatingBody(432 + DeltaRand() % 20000);
    auto n = b;
    const int ops = DeltaRand() % 8;
    for (int i = 0; i < ops; ++i) {
      const uint32_t at = DeltaRand() % n.size();
      switch (DeltaRand() % 3) {
        case 0: n[at] = static_cast<uint8_t>(DeltaRand()); break;
        case 1: n.insert(n.begin() + at, 1 + DeltaRand() % 300, static_cast<uint8_t>(DeltaRand())); break;
        default: if (n.size() > 900) n.erase(n.begin() + at, n.begin() + std::min<size_t>(n.size() - 1, at + 1 + DeltaRand() % 400)); break;
      }
    }
    std::vector<uint8_t> e(n.size() * 2 + 64), r(n.size());
    for (int with_base = 0; with_base < 2; ++with_base) {
      const uint8_t* bp = with_base ? b.data() : nullptr;
      const uint32_t bs = with_base ? static_cast<uint32_t>(b.size()) : 0;
      const uint32_t size = EncodeBhrcFullPgdLz(bp, bs, n.data(), static_cast<uint32_t>(n.size()), e.data(), static_cast<uint32_t>(e.size()));
      if (size == 0 || !DecodeBhrcFullPgdLz(bp, bs, e.data(), size, r.data(), static_cast<uint32_t>(r.size())) || r != n)
        Check(false, "lz random round trip");
    }
  }
  Check(true, "lz random round trips");
}

void TestFullPgdTrafficProtocol() {
  SetUpTrafficHost();
  const auto relay = BhrcFullPgdTransferPurpose::AuthorityRelay;

  // What this build answers: code 1 and 3 carry the LZ flag, code 2 stays bare.
  const auto member1 = DeltaBody(226000);
  StoreDeltaBody(9, 5, member1, false);
  auto member2 = member1; member2[1234] ^= 0x7f;
  auto bytes = DeltaPacketBytes(9, 9, 6, BhrcFullPgdTransferPurpose::OwnerPublish, &member1, 5, member2);
  Deliver(9, bytes);
  Check(HotRevision(9) == 6 && delta_captures.size() == 1 &&
        CapturedAck(delta_captures[0]).reason == (1 | kBhrcFullPgdAckFlagLz), "applied ACK announces encoding 3");
  bytes = DeltaPacketBytes(9, 9, 7, BhrcFullPgdTransferPurpose::OwnerPublish, &member1, 5, member2);
  delta_captures.clear();
  Deliver(9, bytes);
  Check(delta_captures.size() == 1 && CapturedAck(delta_captures[0]).reason == 2, "base-missing reset stays bare 2 for older senders");

  // Receiving encoding 3: with a base, without one, and broken.
  auto member3 = member2; member3.insert(member3.begin() + 90000, 200, 0x44);
  bytes = LzPacketBytes(9, 9, 7, BhrcFullPgdTransferPurpose::OwnerPublish, &member2, 6, member3);
  delta_captures.clear();
  Deliver(9, bytes);
  Check(HotRevision(9) == 7 && delta_captures.size() == 1 && CapturedAck(delta_captures[0]).snapshot_revision == 7 &&
        bytes.size() - offsetof(RevenantFixFullPgdDeltaPacket, payload) < 64, "host applies an lz delta (a 200-byte insertion)");
  bool relay_pending = Pending(9);
  Check(relay_pending, "applied lz publication is queued for relay");
  auto member4 = RepeatingBody(180000);
  bytes = LzPacketBytes(9, 9, 8, BhrcFullPgdTransferPurpose::OwnerPublish, nullptr, 0, member4);
  delta_captures.clear();
  Deliver(9, bytes);
  Check(HotRevision(9) == 8 && delta_captures.size() == 1, "host applies a baseless lz keyframe");
  bytes = LzPacketBytes(9, 9, 9, BhrcFullPgdTransferPurpose::OwnerPublish, &member2, 6, member4);
  delta_captures.clear();
  Deliver(9, bytes);
  Check(HotRevision(9) == 8 && delta_captures.size() == 1 && CapturedAck(delta_captures[0]).reason == 2,
        "lz delta on a base the receiver no longer holds answers with a reset");
  const std::vector<uint8_t> broken = {0x00, 0x00};
  bytes = LzPacketBytes(9, 9, 9, BhrcFullPgdTransferPurpose::OwnerPublish, nullptr, 0, member4, &broken);
  delta_captures.clear();
  Deliver(9, bytes);
  Check(HotRevision(9) == 8 && delta_captures.size() == 1 &&
        CapturedAck(delta_captures[0]).reason == (3 | kBhrcFullPgdAckFlagLz), "undecodable lz answers with a refusal");
  bytes = LzPacketBytes(9, 9, 9, BhrcFullPgdTransferPurpose::OwnerPublish, nullptr, 0, member4);
  bytes.back() ^= 0xff;
  delta_captures.clear();
  Deliver(9, bytes);
  Check(HotRevision(9) == 8 && delta_captures.empty(), "corrupted lz message dropped without effect");

  // Sending: 8 announces encoding 3, 9 is an older build (bare code 1).
  ResetDeltaFixture();
  const auto body1 = RepeatingBody(230000);
  const auto key1 = StoreDeltaBody(7, 1, body1, true);
  Check(SendBhrcFullPgdPublication(8, key1, relay, "test") && SendBhrcFullPgdPublication(9, key1, relay, "test") &&
        delta_captures.size() == 2, "first publications are chunks");
  AckFromFlagged(8, key1);
  AckFrom(9, key1);
  auto body2 = body1; body2.insert(body2.begin() + 50000, 120, 0x33);
  const auto key2 = StoreDeltaBody(7, 2, body2, true);
  delta_captures.clear();
  uint32_t sent_bytes = 0;
  Check(SendBhrcFullPgdPublication(8, key2, relay, "test", &sent_bytes) && delta_captures.size() == 1 &&
        CapturedDelta(delta_captures[0]).encoding == kBhrcFullPgdDeltaEncodingLz &&
        CapturedDelta(delta_captures[0]).base_revision == 1 && DecodesTo(CapturedDelta(delta_captures[0]), &body1, body2) &&
        CapturedDelta(delta_captures[0]).encoded_size < 64 && sent_bytes == delta_captures[0].bytes.size(),
        "flagged peer gets the shifted body as a small lz delta");
  delta_captures.clear();
  Check(SendBhrcFullPgdPublication(9, key2, relay, "test") && delta_captures.size() == 1 &&
        CapturedDelta(delta_captures[0]).encoding != kBhrcFullPgdDeltaEncodingLz &&
        DecodesTo(CapturedDelta(delta_captures[0]), CapturedDelta(delta_captures[0]).encoding == kBhrcFullPgdDeltaEncodingXorBase ? &body1 : nullptr, body2),
        "older build never gets encoding 3");
  AckFromFlagged(8, key2);
  auto body3 = body2; body3[777] ^= 1; body3[99999] ^= 2;
  const auto key3 = StoreDeltaBody(7, 3, body3, true);
  delta_captures.clear();
  Check(SendBhrcFullPgdPublication(8, key3, relay, "test") &&
        CapturedDelta(delta_captures[0]).encoding == kBhrcFullPgdDeltaEncodingXorBase, "small scattered change stays xor");
  // A reset (bare 2) keeps the flag; the keyframe is lz without a base.
  BhrcFullPgdSnapshotKey reset = key3; reset.snapshot_revision = 0; reset.payload_size = 0; reset.payload_hash32 = 0; reset.codec_version = 0;
  AckFrom(8, reset);
  delta_captures.clear();
  Check(SendBhrcFullPgdPublication(8, key3, relay, "test") && delta_captures.size() == 1 &&
        CapturedDelta(delta_captures[0]).encoding == kBhrcFullPgdDeltaEncodingLz &&
        CapturedDelta(delta_captures[0]).base_revision == 0 && DecodesTo(CapturedDelta(delta_captures[0]), nullptr, body3),
        "after a reset a flagged peer gets an lz keyframe");
  ClearBhrcFullPgdDeltaStateForPeer(8, "test");
  delta_captures.clear();
  Check(SendBhrcFullPgdPublication(8, key3, relay, "test") &&
        CapturedType(delta_captures[0]) == kRevenantFixSteamControlPacketTypeFullPgdChunk, "cleared peer starts from chunks, flag forgotten");

  // Backoff for whole-body chunks nobody acknowledges.
  ResetDeltaFixture();
  const auto keyA = StoreDeltaBody(7, 1, body1, true);
  Check(SendBhrcFullPgdPublication(9, keyA, relay, "test") && delta_captures.size() == 1, "first chunk goes out");
  delta_captures.clear();
  Check(!SendBhrcFullPgdPublication(9, keyA, relay, "test") && delta_captures.empty() &&
        g_bhrc_full_pgd_delta_stats.deferred_backoff == 1, "second chunk without an ACK waits");
  UnackedEntry(9, 7)->last_tick_ms -= 4001;
  Check(SendBhrcFullPgdPublication(9, keyA, relay, "test") && delta_captures.size() == 1, "after 4 s it goes again");
  delta_captures.clear();
  UnackedEntry(9, 7)->last_tick_ms -= 4001;
  Check(!SendBhrcFullPgdPublication(9, keyA, relay, "test") && delta_captures.empty(), "then the wait doubles");
  UnackedEntry(9, 7)->last_tick_ms -= 4000;
  Check(SendBhrcFullPgdPublication(9, keyA, relay, "test") && delta_captures.size() == 1, "after 8 s it goes again");
  UnackedEntry(9, 7)->count = 12;
  UnackedEntry(9, 7)->last_tick_ms -= 30001;
  delta_captures.clear();
  Check(SendBhrcFullPgdPublication(9, keyA, relay, "test") && delta_captures.size() == 1, "the wait is capped at 30 s");
  const auto other = StoreDeltaBody(11, 1, DeltaBody(5000), true);
  delta_captures.clear();
  Check(SendBhrcFullPgdPublication(9, other, relay, "test") && delta_captures.size() == 1, "another owner's chunk is not held back");
  AckFrom(9, keyA);
  Check(UnackedEntry(9, 7) == nullptr && UnackedEntry(9, 11) != nullptr, "an ACK clears the backoff for that owner");

  // Tick budget: three bodies over the budget, two peers that never confirmed.
  ResetDeltaFixture();
  const uint64_t owners[3] = {7, 10, 11};
  BhrcFullPgdSnapshotKey keys[3]{};
  std::vector<uint8_t> bodies[3];
  for (int i = 0; i < 3; ++i) {
    bodies[i] = DeltaBody(60000);
    keys[i] = StoreDeltaBody(owners[i], 1, bodies[i], true);
  }
  std::vector<std::pair<uint64_t, uint64_t>> seen;  // (target, owner)
  for (int tick = 0; tick < 3; ++tick) {
    delta_captures.clear();
    AdvanceBhrcFullPgdSnapshotPublication();
    Check(delta_captures.size() == 2, "one body per peer per tick over the budget");
    for (const auto& c : delta_captures)
      seen.emplace_back(c.target, reinterpret_cast<const RevenantFixFullPgdChunkPacket*>(c.bytes.data())->owner_steam_id);
  }
  std::sort(seen.begin(), seen.end());
  Check(std::unique(seen.begin(), seen.end()) == seen.end() && seen.size() == 6, "every body reaches every peer once over three ticks");
  Check(!Pending(7) && !Pending(10) && !Pending(11), "all revisions complete");
  Check(g_bhrc_full_pgd_delta_stats.deferred_budget == 6, "deferrals counted (2 bodies x 2 peers, then 1 x 2)");
  // Small deltas all fit in one tick.
  for (int i = 0; i < 3; ++i) { AckFrom(8, keys[i]); AckFrom(9, keys[i]); }
  for (int i = 0; i < 3; ++i) {
    bodies[i][100] ^= 1;
    keys[i] = StoreDeltaBody(owners[i], 2, bodies[i], true);
  }
  delta_captures.clear();
  AdvanceBhrcFullPgdSnapshotPublication();
  Check(delta_captures.size() == 6 && !Pending(7) && !Pending(10) && !Pending(11), "small deltas all go in one tick");

  TearDownTrafficHost();
}
