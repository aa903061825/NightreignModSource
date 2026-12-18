// Full-PGD delta publication. Included inside the
// anonymous namespace of reconnect_maintenance_tests.cpp; uses its Check().

struct DeltaCapture {
  uint64_t target = 0;
  std::vector<uint8_t> bytes;
};
std::vector<DeltaCapture> delta_captures;
int __cdecl DeltaFakeSend(void*, const SteamNetworkingIdentityLite* identity,
                          const void* data, uint32_t size, int, int) {
  DeltaCapture capture{};
  std::memcpy(&capture.target, identity->data, sizeof(capture.target));
  capture.bytes.assign(static_cast<const uint8_t*>(data),
                       static_cast<const uint8_t*>(data) + size);
  delta_captures.push_back(std::move(capture));
  return 1;
}
int __cdecl DeltaFakeReceive(void*, int, SteamNetworkingMessageLite**, int) { return 0; }

uint64_t delta_rng = 0x9e3779b97f4a7c15ull;
uint32_t DeltaRand() {
  delta_rng ^= delta_rng << 13; delta_rng ^= delta_rng >> 7; delta_rng ^= delta_rng << 17;
  return static_cast<uint32_t>(delta_rng);
}
// PGD-like body: long zero stretches with records of data in between.
std::vector<uint8_t> DeltaBody(uint32_t size) {
  std::vector<uint8_t> body(size, 0);
  for (uint32_t at = 0; at < size;) {
    const uint32_t record = 4 + DeltaRand() % 60;
    for (uint32_t i = 0; i < record && at + i < size; ++i) body[at + i] = static_cast<uint8_t>(DeltaRand());
    at += record + DeltaRand() % 400;
  }
  return body;
}
bool DeltaRoundTrip(const std::vector<uint8_t>& base, const std::vector<uint8_t>& next, uint32_t* out_size = nullptr) {
  std::vector<uint8_t> encoded(next.size() + 64);
  const uint32_t size = EncodeBhrcFullPgdDelta(base.empty() ? nullptr : base.data(), static_cast<uint32_t>(base.size()),
      next.data(), static_cast<uint32_t>(next.size()), encoded.data(), static_cast<uint32_t>(encoded.size()));
  if (out_size != nullptr) *out_size = size;
  if (size == 0) return false;
  std::vector<uint8_t> rebuilt(next.size(), 0xcc);
  return DecodeBhrcFullPgdDelta(base.empty() ? nullptr : base.data(), static_cast<uint32_t>(base.size()),
             encoded.data(), size, rebuilt.data(), static_cast<uint32_t>(rebuilt.size())) && rebuilt == next;
}

void TestFullPgdDeltaCodec() {
  // Every pattern of up to 10 bytes over a few base patterns.
  for (uint32_t length = 1; length <= 10; ++length) {
    for (uint32_t pattern = 0; pattern < (1u << length); ++pattern) {
      std::vector<uint8_t> base(length), next(length);
      for (uint32_t i = 0; i < length; ++i) {
        base[i] = static_cast<uint8_t>(i * 37 + 1);
        next[i] = (pattern >> i) & 1 ? static_cast<uint8_t>(base[i] ^ (0x10 + i)) : base[i];
      }
      if (!DeltaRoundTrip(base, next)) Check(false, "codec exhaustive xor round trip");
      if (!DeltaRoundTrip({}, next)) Check(false, "codec exhaustive plain round trip");
    }
  }
  Check(true, "codec exhaustive patterns");

  const auto base = DeltaBody(230000);
  uint32_t size = 0;
  Check(DeltaRoundTrip(base, base, &size) && size <= 8, "identical revision is a few bytes");
  auto next = base;
  for (int i = 0; i < 40; ++i) next[DeltaRand() % next.size()] ^= static_cast<uint8_t>(1 + DeltaRand() % 255);
  Check(DeltaRoundTrip(base, next, &size) && size < 40 * 10, "scattered changes cost a few bytes each");
  uint32_t plain = 0;
  Check(DeltaRoundTrip({}, next, &plain) && plain < next.size(), "zero-run keyframe smaller than the body");
  auto grown = next;
  grown.insert(grown.begin() + 1000, 96, 0x5a);
  Check(DeltaRoundTrip(next, grown), "grown body round trip against shorter base");
  auto shrunk = next;
  shrunk.resize(shrunk.size() - 777);
  Check(DeltaRoundTrip(next, shrunk), "shrunk body round trip against longer base");
  for (int iteration = 0; iteration < 200; ++iteration) {
    auto b = DeltaBody(432 + DeltaRand() % 20000);
    auto n = b;
    const int edits = DeltaRand() % 30;
    for (int i = 0; i < edits; ++i) n[DeltaRand() % n.size()] = static_cast<uint8_t>(DeltaRand());
    if (DeltaRand() % 4 == 0) n.resize(432 + DeltaRand() % 20000, static_cast<uint8_t>(DeltaRand()));
    if (!DeltaRoundTrip(b, n) || !DeltaRoundTrip({}, n)) Check(false, "codec random round trip");
  }
  Check(true, "codec random round trips");

  std::vector<uint8_t> noise(5000);
  for (auto& byte : noise) byte = static_cast<uint8_t>(DeltaRand() | 1);
  std::vector<uint8_t> out(noise.size() - 1);
  Check(EncodeBhrcFullPgdDelta(nullptr, 0, noise.data(), 5000, out.data(), 4999) == 0, "incompressible body refuses (sent as chunks)");

  std::vector<uint8_t> encoded(next.size());
  const uint32_t good = EncodeBhrcFullPgdDelta(base.data(), static_cast<uint32_t>(base.size()), next.data(),
      static_cast<uint32_t>(next.size()), encoded.data(), static_cast<uint32_t>(encoded.size()));
  std::vector<uint8_t> rebuilt(next.size());
  Check(!DecodeBhrcFullPgdDelta(base.data(), static_cast<uint32_t>(base.size()), encoded.data(), good - 1, rebuilt.data(), static_cast<uint32_t>(rebuilt.size())), "truncated delta rejected");
  encoded[good] = 0;
  Check(!DecodeBhrcFullPgdDelta(base.data(), static_cast<uint32_t>(base.size()), encoded.data(), good + 1, rebuilt.data(), static_cast<uint32_t>(rebuilt.size())), "trailing bytes rejected");
  Check(!DecodeBhrcFullPgdDelta(base.data(), static_cast<uint32_t>(base.size()), encoded.data(), good, rebuilt.data(), static_cast<uint32_t>(rebuilt.size()) - 1), "wrong target size rejected");
  const uint8_t empty_record[] = {0, 0};
  Check(!DecodeBhrcFullPgdDelta(nullptr, 0, empty_record, 2, rebuilt.data(), 4), "empty record rejected");
  const uint8_t overlong[] = {0x80, 0x80, 0x80, 0x80, 0x80, 0x01, 0x00};
  Check(!DecodeBhrcFullPgdDelta(nullptr, 0, overlong, sizeof(overlong), rebuilt.data(), 4), "overlong varint rejected");
  const uint8_t past_end[] = {0x05, 0x00};
  Check(!DecodeBhrcFullPgdDelta(nullptr, 0, past_end, sizeof(past_end), rebuilt.data(), 4), "zero run past the end rejected");
}

void ResetDeltaFixture() {
  for (auto& s : g_bhrc_full_pgd_hot_snapshots) std::memset(&s, 0, sizeof(s));
  for (auto& b : g_bhrc_full_pgd_delta_bases) { if (b.payload) HeapFree(GetProcessHeap(), 0, b.payload); b = {}; }
  for (auto& r : g_bhrc_full_pgd_peer_receipts) r = {};
  for (auto& r : g_bhrc_full_pgd_peer_sent) r = {};
  for (auto& r : g_bhrc_full_pgd_unacked_full) r = {};
  g_bhrc_full_pgd_delta_stats = {};
  delta_captures.clear();
}
// As if the unacknowledged-chunk backoff had run out.
void ForgetUnackedFull() { for (auto& r : g_bhrc_full_pgd_unacked_full) r = {}; }
BhrcFullPgdSnapshotKey StoreDeltaBody(uint64_t owner, uint64_t revision, const std::vector<uint8_t>& body, bool pending) {
  BhrcFullPgdSnapshotKey key{};
  StoreBhrcFullPgdHotSnapshot(owner, 100, 500, 7, 308, revision, body.data(), static_cast<uint32_t>(body.size()),
      BhrcFnv1a32(body.data(), static_cast<uint32_t>(body.size())), pending, "delta_test", &key);
  return key;
}
uint16_t CapturedType(const DeltaCapture& capture) {
  return reinterpret_cast<const RevenantFixSteamControlPacket*>(capture.bytes.data())->type;
}
const RevenantFixFullPgdDeltaPacket& CapturedDelta(const DeltaCapture& capture) {
  return *reinterpret_cast<const RevenantFixFullPgdDeltaPacket*>(capture.bytes.data());
}
const RevenantFixFullPgdAckPacket& CapturedAck(const DeltaCapture& capture) {
  return *reinterpret_cast<const RevenantFixFullPgdAckPacket*>(capture.bytes.data());
}
void AckFrom(uint64_t peer, const BhrcFullPgdSnapshotKey& key, uint16_t reason = 0) {
  RevenantFixFullPgdAckPacket ack{};
  ack.header.type = kRevenantFixSteamControlPacketTypeFullPgdAck;
  ack.header.sender_steam_id = peer; ack.header.target_steam_id = 7; ack.header.lobby_id = 100;
  ack.owner_steam_id = key.owner_steam_id; ack.master_lobby_id = 100; ack.expedition_lobby_id = 500;
  ack.authority_commit_seq = 7; ack.codec_version = key.codec_version; ack.snapshot_revision = key.snapshot_revision;
  ack.payload_size = key.payload_size; ack.payload_hash32 = key.payload_hash32;
  ack.purpose = static_cast<uint16_t>(BhrcFullPgdTransferPurpose::AuthorityRelay);
  ack.reason = reason != 0 ? reason : (key.snapshot_revision != 0 ? 1 : 2);
  HandleRevenantFixFullPgdAck(peer, ack);
}
bool DecodesTo(const RevenantFixFullPgdDeltaPacket& packet, const std::vector<uint8_t>* base, const std::vector<uint8_t>& expected) {
  std::vector<uint8_t> rebuilt(packet.total_size);
  const auto decode = packet.encoding == kBhrcFullPgdDeltaEncodingLz ? DecodeBhrcFullPgdLz : DecodeBhrcFullPgdDelta;
  return packet.total_size == expected.size() &&
      decode(base ? base->data() : nullptr, base ? static_cast<uint32_t>(base->size()) : 0,
          packet.payload, packet.encoded_size, rebuilt.data(), packet.total_size) &&
      rebuilt == expected && BhrcFnv1a32(rebuilt.data(), packet.total_size) == packet.total_hash32;
}
std::vector<uint8_t> DeltaPacketBytes(uint64_t sender, uint64_t owner, uint64_t revision, BhrcFullPgdTransferPurpose purpose,
                                      const std::vector<uint8_t>* base, uint64_t base_revision, const std::vector<uint8_t>& next) {
  std::vector<uint8_t> encoded(next.size());
  const uint32_t size = EncodeBhrcFullPgdDelta(base ? base->data() : nullptr, base ? static_cast<uint32_t>(base->size()) : 0,
      next.data(), static_cast<uint32_t>(next.size()), encoded.data(), static_cast<uint32_t>(encoded.size()));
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
  packet->encoding = base ? kBhrcFullPgdDeltaEncodingXorBase : kBhrcFullPgdDeltaEncodingZeroRun;
  std::memcpy(packet->payload, encoded.data(), size);
  return bytes;
}
uint64_t HotRevision(uint64_t owner) {
  for (const auto& s : g_bhrc_full_pgd_hot_snapshots)
    if (s.valid && s.owner_steam_id == owner && s.expedition_lobby_id == 500 && s.authority_commit_seq == 7) return s.snapshot_revision;
  return 0;
}

void TestFullPgdDeltaProtocol() {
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
  const auto relay = BhrcFullPgdTransferPurpose::AuthorityRelay;

  // Publisher side.
  const auto body1 = DeltaBody(230000);
  const auto key1 = StoreDeltaBody(7, 1, body1, true);
  Check(SendBhrcFullPgdPublication(8, key1, relay, "test") && delta_captures.size() == 1, "first publication sent");
  Check(CapturedType(delta_captures[0]) == kRevenantFixSteamControlPacketTypeFullPgdChunk &&
        reinterpret_cast<const RevenantFixFullPgdChunkPacket*>(delta_captures[0].bytes.data())->reserved == kBhrcFullPgdChunkFlagAckRequested,
        "unconfirmed peer gets chunks asking for confirmation");
  AckFrom(8, key1);
  delta_captures.clear();
  Check(SendBhrcFullPgdPublication(8, key1, relay, "test") && delta_captures.empty(), "confirmed revision not sent again");

  auto body2 = body1;
  for (int i = 0; i < 25; ++i) body2[DeltaRand() % body2.size()] ^= 0x41;
  const auto key2 = StoreDeltaBody(7, 2, body2, true);
  Check(key2.snapshot_revision == 2, "second revision stored");
  Check(SendBhrcFullPgdPublication(8, key2, relay, "test") && delta_captures.size() == 1 &&
        CapturedType(delta_captures[0]) == kRevenantFixSteamControlPacketTypeFullPgdDelta, "confirmed peer gets a delta");
  {
    const auto& delta = CapturedDelta(delta_captures[0]);
    Check(delta.encoding == kBhrcFullPgdDeltaEncodingXorBase && delta.base_revision == 1 &&
          delta_captures[0].bytes.size() < 1024, "delta against the confirmed revision is small");
    Check(DecodesTo(delta, &body1, body2), "delta rebuilds the new revision");
  }
  delta_captures.clear();
  Check(SendBhrcFullPgdPublication(9, key2, relay, "test") && delta_captures.size() == 1 &&
        CapturedType(delta_captures[0]) == kRevenantFixSteamControlPacketTypeFullPgdChunk, "older build keeps getting chunks");

  BhrcFullPgdSnapshotKey reset = key2; reset.snapshot_revision = 0; reset.payload_size = 0; reset.payload_hash32 = 0; reset.codec_version = 0;
  for (auto& s : g_bhrc_full_pgd_hot_snapshots) if (s.valid && s.owner_steam_id == 7) s.publish_pending = false;
  AckFrom(8, reset, 3);
  bool refused_pending = false;
  for (const auto& s : g_bhrc_full_pgd_hot_snapshots) if (s.valid && s.owner_steam_id == 7) refused_pending = s.publish_pending;
  Check(!refused_pending, "a refused store does not trigger an early resend");
  delta_captures.clear();
  Check(SendBhrcFullPgdPublication(8, key2, relay, "test") && delta_captures.size() == 1 &&
        CapturedType(delta_captures[0]) == kRevenantFixSteamControlPacketTypeFullPgdDelta &&
        CapturedDelta(delta_captures[0]).encoding == kBhrcFullPgdDeltaEncodingZeroRun,
        "after a refusal the next publication is a keyframe, not skipped");
  AckFrom(8, key2);
  AckFrom(8, reset);
  bool pending = false;
  for (const auto& s : g_bhrc_full_pgd_hot_snapshots) if (s.valid && s.owner_steam_id == 7) pending = s.publish_pending;
  Check(pending, "reset marks the snapshot for publication again");
  delta_captures.clear();
  Check(SendBhrcFullPgdPublication(8, key2, relay, "test") && delta_captures.size() == 1 &&
        CapturedType(delta_captures[0]) == kRevenantFixSteamControlPacketTypeFullPgdDelta &&
        CapturedDelta(delta_captures[0]).encoding == kBhrcFullPgdDeltaEncodingZeroRun &&
        DecodesTo(CapturedDelta(delta_captures[0]), nullptr, body2), "after a reset the peer gets a baseless keyframe");

  AckFrom(8, key2);
  auto body3 = body2;
  body3.insert(body3.begin() + 50000, 120, 0x33);
  const auto key3 = StoreDeltaBody(7, 3, body3, true);
  delta_captures.clear();
  Check(SendBhrcFullPgdPublication(8, key3, relay, "test") && delta_captures.size() == 1, "size change sent");
  {
    const auto& delta = CapturedDelta(delta_captures[0]);
    Check(CapturedType(delta_captures[0]) == kRevenantFixSteamControlPacketTypeFullPgdDelta &&
          (delta.encoding == kBhrcFullPgdDeltaEncodingZeroRun ? DecodesTo(delta, nullptr, body3) : DecodesTo(delta, &body2, body3)),
          "size change rebuilds either way");
  }
  // Bases kept: revisions 2 and 3 only. A peer last sent and confirmed 1 gets a keyframe.
  AckFrom(8, key1);
  for (auto& r : g_bhrc_full_pgd_peer_sent) if (r.valid && r.peer_steam_id == 8) r.key = key1;
  auto body4 = body3; body4[10] ^= 1;
  const auto key4 = StoreDeltaBody(7, 4, body4, true);
  delta_captures.clear();
  Check(SendBhrcFullPgdPublication(8, key4, relay, "test") &&
        CapturedDelta(delta_captures[0]).encoding == kBhrcFullPgdDeltaEncodingZeroRun, "evicted base falls back to a keyframe");
  uint32_t bases = 0;
  for (const auto& b : g_bhrc_full_pgd_delta_bases) if (b.valid && b.key.owner_steam_id == 7) ++bases;
  Check(bases == kBhrcFullPgdDeltaBasesPerOwner, "two bases per owner kept");

  ClearBhrcFullPgdDeltaStateForPeer(8, "test");
  delta_captures.clear();
  Check(SendBhrcFullPgdPublication(8, key4, relay, "test") &&
        CapturedType(delta_captures[0]) == kRevenantFixSteamControlPacketTypeFullPgdChunk, "rejoined peer starts from chunks again");

  // The publication loop: 8 confirmed, 9 did not; both finish the revision
  // (9's chunk backoff from the earlier send has run out).
  AckFrom(8, key4);
  ForgetUnackedFull();
  auto body5 = body4; body5[99] ^= 2;
  const auto key5 = StoreDeltaBody(7, 5, body5, true);
  delta_captures.clear();
  AdvanceBhrcFullPgdSnapshotPublication();
  uint16_t to8 = 0, to9 = 0;
  for (const auto& c : delta_captures) (c.target == 8 ? to8 : to9) = CapturedType(c);
  Check(to8 == kRevenantFixSteamControlPacketTypeFullPgdDelta && to9 == kRevenantFixSteamControlPacketTypeFullPgdChunk, "loop sends delta and chunk side by side");
  for (const auto& s : g_bhrc_full_pgd_hot_snapshots) if (s.valid && s.owner_steam_id == 7) pending = s.publish_pending;
  Check(!pending, "loop completes the revision");

  // Field : the ACK trails, so base on the revision sent last.
  auto body6 = body5; body6[777] ^= 4;
  const auto key6 = StoreDeltaBody(7, 6, body6, true);
  delta_captures.clear();
  Check(SendBhrcFullPgdPublication(8, key6, relay, "test") && delta_captures.size() == 1 &&
        CapturedType(delta_captures[0]) == kRevenantFixSteamControlPacketTypeFullPgdDelta &&
        CapturedDelta(delta_captures[0]).encoding == kBhrcFullPgdDeltaEncodingXorBase &&
        CapturedDelta(delta_captures[0]).base_revision == 5 && DecodesTo(CapturedDelta(delta_captures[0]), &body5, body6),
        "delta bases on the revision sent last, before its ACK is back");
  AckFrom(8, key5);
  auto body7 = body6; body7[778] ^= 8;
  const auto key7 = StoreDeltaBody(7, 7, body7, true);
  delta_captures.clear();
  Check(SendBhrcFullPgdPublication(8, key7, relay, "test") &&
        CapturedDelta(delta_captures[0]).base_revision == 6, "a late ACK does not pull the base back");
  BhrcFullPgdSnapshotKey reset7 = key7; reset7.snapshot_revision = 0; reset7.payload_size = 0; reset7.payload_hash32 = 0; reset7.codec_version = 0;
  AckFrom(8, reset7);
  delta_captures.clear();
  Check(SendBhrcFullPgdPublication(8, key7, relay, "test") &&
        CapturedDelta(delta_captures[0]).encoding == kBhrcFullPgdDeltaEncodingZeroRun, "a reset forgets what was sent");
  auto body8 = body7; body8[779] ^= 16;
  const auto key8 = StoreDeltaBody(7, 8, body8, true);
  delta_captures.clear();
  Check(SendBhrcFullPgdPublication(8, key8, relay, "test") &&
        CapturedDelta(delta_captures[0]).encoding == kBhrcFullPgdDeltaEncodingXorBase &&
        CapturedDelta(delta_captures[0]).base_revision == 7, "after a keyframe the next delta bases on it at once");
  delta_captures.clear();
  ForgetUnackedFull();
  Check(SendBhrcFullPgdPublication(9, key8, relay, "test") &&
        CapturedType(delta_captures[0]) == kRevenantFixSteamControlPacketTypeFullPgdChunk, "a peer that never confirmed still gets chunks");

  // Receiver side: 7 (host) receives member 9's own publication.
  const auto member1 = DeltaBody(226000);
  StoreDeltaBody(9, 5, member1, false);
  auto member2 = member1; member2[1234] ^= 0x7f; member2[200000] ^= 0x10;
  auto bytes = DeltaPacketBytes(9, 9, 6, BhrcFullPgdTransferPurpose::OwnerPublish, &member1, 5, member2);
  delta_captures.clear();
  HandleRevenantFixFullPgdDelta(9, *reinterpret_cast<const RevenantFixFullPgdDeltaPacket*>(bytes.data()), bytes.size());
  Check(HotRevision(9) == 6, "host applies the member's delta");
  bool relay_pending = false;
  for (const auto& s : g_bhrc_full_pgd_hot_snapshots) if (s.valid && s.owner_steam_id == 9) relay_pending = s.publish_pending;
  Check(relay_pending, "applied publication is queued for relay");
  Check(delta_captures.size() == 1 && delta_captures[0].target == 9 &&
        CapturedType(delta_captures[0]) == kRevenantFixSteamControlPacketTypeFullPgdAck &&
        CapturedAck(delta_captures[0]).snapshot_revision == 6, "applied delta confirmed to the sender");

  auto member3 = member2; member3[5] ^= 3;
  bytes = DeltaPacketBytes(9, 9, 7, BhrcFullPgdTransferPurpose::OwnerPublish, &member1, 5, member3);
  delta_captures.clear();
  HandleRevenantFixFullPgdDelta(9, *reinterpret_cast<const RevenantFixFullPgdDeltaPacket*>(bytes.data()), bytes.size());
  Check(HotRevision(9) == 6 && delta_captures.size() == 1 && CapturedAck(delta_captures[0]).snapshot_revision == 0,
        "delta on a base the receiver no longer holds answers with a reset");

  bytes = DeltaPacketBytes(9, 9, 7, BhrcFullPgdTransferPurpose::OwnerPublish, nullptr, 0, member3);
  bytes.back() ^= 0xff;
  delta_captures.clear();
  HandleRevenantFixFullPgdDelta(9, *reinterpret_cast<const RevenantFixFullPgdDeltaPacket*>(bytes.data()), bytes.size());
  Check(HotRevision(9) == 6 && delta_captures.empty(), "corrupted delta dropped without effect");
  bytes.back() ^= 0xff;
  HandleRevenantFixFullPgdDelta(9, *reinterpret_cast<const RevenantFixFullPgdDeltaPacket*>(bytes.data()), bytes.size() - 1);
  Check(HotRevision(9) == 6, "short delta message dropped");
  HandleRevenantFixFullPgdDelta(9, *reinterpret_cast<const RevenantFixFullPgdDeltaPacket*>(bytes.data()), bytes.size());
  Check(HotRevision(9) == 7, "baseless keyframe applied");
  bytes = DeltaPacketBytes(8, 9, 8, BhrcFullPgdTransferPurpose::OwnerPublish, nullptr, 0, member3);
  HandleRevenantFixFullPgdDelta(8, *reinterpret_cast<const RevenantFixFullPgdDeltaPacket*>(bytes.data()), bytes.size());
  Check(HotRevision(9) == 7, "someone else's body cannot be published by another member");
  bytes = DeltaPacketBytes(9, 9, 8, relay, nullptr, 0, member3);
  delta_captures.clear();
  HandleRevenantFixFullPgdDelta(9, *reinterpret_cast<const RevenantFixFullPgdDeltaPacket*>(bytes.data()), bytes.size());
  Check(HotRevision(9) == 7 && delta_captures.empty(), "host refuses relays like it does for chunks");

  // Chunks: confirmed only when the sender asked (old senders never get type 22).
  auto chunk = std::make_unique<RevenantFixFullPgdChunkPacket>();
  auto member4 = member3; member4[77] ^= 9;
  chunk->header.type = kRevenantFixSteamControlPacketTypeFullPgdChunk;
  chunk->header.sender_steam_id = 9; chunk->header.target_steam_id = 7; chunk->header.lobby_id = 100;
  chunk->header.flags = static_cast<uint32_t>(BhrcFullPgdTransferPurpose::OwnerPublish);
  chunk->owner_steam_id = 9; chunk->master_lobby_id = 100; chunk->expedition_lobby_id = 500; chunk->authority_commit_seq = 7;
  chunk->codec_version = 308; chunk->snapshot_revision = 8;
  chunk->total_size = static_cast<uint32_t>(member4.size());
  chunk->total_hash32 = BhrcFnv1a32(member4.data(), chunk->total_size);
  chunk->chunk_index = 0; chunk->chunk_count = 1; chunk->chunk_size = chunk->total_size;
  chunk->chunk_hash32 = chunk->total_hash32;
  chunk->purpose = static_cast<uint16_t>(BhrcFullPgdTransferPurpose::OwnerPublish);
  std::memcpy(chunk->payload, member4.data(), member4.size());
  delta_captures.clear();
  HandleRevenantFixFullPgdChunk(9, *chunk);
  Check(HotRevision(9) == 8 && delta_captures.empty(), "chunk from an older build stored without confirmation");
  auto member5 = member4; member5[78] ^= 9;
  chunk->snapshot_revision = 9;
  chunk->total_hash32 = BhrcFnv1a32(member5.data(), chunk->total_size);
  chunk->chunk_hash32 = chunk->total_hash32;
  std::memcpy(chunk->payload, member5.data(), member5.size());
  chunk->reserved = kBhrcFullPgdChunkFlagAckRequested;
  HandleRevenantFixFullPgdChunk(9, *chunk);
  Check(HotRevision(9) == 9 && delta_captures.size() == 1 && CapturedAck(delta_captures[0]).snapshot_revision == 9,
        "chunk asking for confirmation gets one");

  ResetDeltaFixture();
  for (auto& peer : g_active_nrsc_peer_steam_ids) peer = 0;
  g_steam_networking_messages = nullptr;
  g_steam_messages_send = nullptr;
  g_steam_messages_receive = nullptr;
  InterlockedExchange(&g_nrsc_bridge_install_state, 0);
  g_bhrc_native_expedition_authority = {};
  g_nrsc_steam_control_state = {};
}
