#include "../src/steam_lan_route.hpp"
#include <cstdlib>
#include <map>
using namespace revenantfix::steam_lan;
namespace {
int failures = 0;
void Check(bool ok, const char* what) { if (!ok) { ++failures; std::printf("FAIL %s\n", what); } }

struct Fake { std::map<int, int> values; bool refuse = false; int writes = 0; };
bool Set(void* self, int id, int32_t value) {
  auto& f = *static_cast<Fake*>(self); ++f.writes;
  if (f.refuse) return false;
  f.values[id] = value; return true;
}
int Get(void* self, int id, int scope, intptr_t, int* type, void* data, size_t* bytes) {
  auto& f = *static_cast<Fake*>(self);
  if (scope != kScopeGlobal || *bytes < 4 || !f.values.count(id)) return -1;
  *type = kTypeInt32; *bytes = 4; std::memcpy(data, &f.values[id], 4); return 1;
}
ConnectionInfo Direct(uint32_t ip, uint16_t port) {
  ConnectionInfo i{};
  i.remote.ip[10] = i.remote.ip[11] = 0xff;
  for (int k = 0; k < 4; ++k) i.remote.ip[12 + k] = uint8_t(ip >> (24 - 8 * k));
  i.remote.port = port;
  return i;
}
constexpr uint32_t Ip(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { return a << 24 | b << 16 | c << 8 | d; }
}  // namespace

int main() {
  // Settings: written once, read back, left alone while they hold, written again when someone changes them.
  Fake f{{{kIceEnable, -1}, {kSdrPenalty, 0}}};
  Setting ice{kIceEnable, kIcePrivate};
  Check(Apply(&f, Set, Get, ice) && ice.ok && ice.written && ice.before == -1 && f.values[kIceEnable] == 2, "first write");
  Check(!Apply(&f, Set, Get, ice) && ice.ok && f.writes == 1, "unchanged value is not written again");
  f.values[kIceEnable] = 0x7fffffff;
  Check(Apply(&f, Set, Get, ice) && ice.ok && ice.before == 0x7fffffff && f.values[kIceEnable] == 2, "changed by someone else");
  Fake refusing{{{kIceEnable, -1}}, true};
  Setting no{kIceEnable, kIcePrivate};
  Check(Apply(&refusing, Set, Get, no) && !no.ok, "a refused write is reported");
  Fake empty{};
  Setting unknown{kSdrPenalty, kSdrPenaltyMs};
  Check(Apply(&empty, Set, Get, unknown) && !unknown.known && unknown.ok, "unreadable before, fine after the write");

  // Routes.
  RealTimeStatus live{}; live.ping = 41;
  Peer p; ReadSnm(3, Direct(Ip(10, 126, 126, 2), 50123), live, p);
  Check(p.snm == Route::Private && !std::strcmp(p.snm_address.value, "10.126.126.2:50123") && p.ping == 41, "virtual network address");
  p = {}; ReadSnm(3, Direct(Ip(192, 168, 1, 9), 5), live, p); Check(p.snm == Route::Private, "home network");
  p = {}; ReadSnm(3, Direct(Ip(172, 32, 0, 1), 5), live, p); Check(p.snm == Route::Public, "172.32 is public");
  p = {}; ReadSnm(3, Direct(Ip(172, 31, 0, 1), 5), live, p); Check(p.snm == Route::Private, "172.31 is private");
  p = {}; ReadSnm(3, Direct(Ip(8, 8, 8, 8), 5), live, p);
  Check(p.snm == Route::Public && !std::strcmp(p.snm_address.value, "public"), "a public address is not logged");
  ConnectionInfo relay{}; relay.flags = kInfoRelayed; relay.pop_relay = uint32_t('h') << 16 | uint32_t('k') << 8 | 'g';
  p = {}; ReadSnm(3, relay, live, p); Check(p.snm == Route::Relay && !std::strcmp(p.relay.value, "hkg"), "Valve relay");
  p = {}; ReadSnm(3, ConnectionInfo{}, live, p); Check(p.snm == Route::None, "connected without a route yet");
  p = {}; ReadSnm(1, Direct(Ip(10, 0, 0, 1), 5), live, p); Check(p.snm == Route::None && p.ping == -1, "still connecting");
  LegacyState old{}; old.active = 1; old.ip = Ip(10, 126, 126, 2); old.port = 7;
  p = {}; ReadLegacy(true, old, p); Check(p.legacy == Route::Private && !std::strcmp(p.legacy_address.value, "10.126.126.2:7"), "legacy direct");
  old.relay = 1; p = {}; ReadLegacy(true, old, p); Check(p.legacy == Route::Relay && !std::strcmp(p.legacy_address.value, "-"), "legacy relay");
  p = {}; ReadLegacy(false, old, p); Check(p.legacy == Route::None, "no legacy session");
  Peer a, b; ReadSnm(3, Direct(Ip(10, 0, 0, 1), 5), live, a); live.ping = 90; ReadSnm(3, Direct(Ip(10, 0, 0, 1), 5), live, b);
  Check(a == b, "ping alone is no change"); ReadSnm(3, relay, live, b = {}); Check(!(a == b), "a new route is a change");

  // The team room: its owner opens it once, tries again after a refusal, and a room that changes hands is opened again.
  Door d;
  Check(!DoorDue(d, 0, 0, 7, 100) && !DoorDue(d, 5, 9, 7, 100) && !DoorDue(d, 5, 0, 0, 100), "no room, not mine, not signed in");
  Check(DoorDue(d, 5, 7, 7, 100), "mine"); DoorDone(d, 5, false, 100);
  Check(d.failures == 1 && !DoorDue(d, 5, 7, 7, 5099) && DoorDue(d, 5, 7, 7, 5100), "refused: again after 5 s");
  DoorDone(d, 5, true, 5100); Check(!DoorDue(d, 5, 7, 7, 99999) && !d.failures, "open: left alone");
  Check(DoorDue(d, 6, 7, 7, 99999), "a new room"); DoorDone(d, 6, true, 99999);
  Check(!DoorDue(d, 6, 9, 7, 100000) && DoorDue(d, 6, 7, 7, 100001), "handed over and back");
  Check(!LeaseHeld(0, 0) && !LeaseHeld(0, 5) && !LeaseHeld(LeaseUntil(false, 5), 5), "a room is ordinary until the launcher says otherwise");
  Check(LeaseHeld(LeaseUntil(true, 100), 20099) && !LeaseHeld(LeaseUntil(true, 100), 20100), "and again 20 s after it last said so");
  std::printf(failures ? "%d failed\n" : "steam lan route ok\n", failures);
  return failures != 0;
}
