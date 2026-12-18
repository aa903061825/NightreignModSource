#pragma once
#include <cstdint>
#include <cstddef>
// Versioned, caller-driven gameplay services. No loader, worker, poller, catalog,
// UI or test command lives in this contract. Requests run on the existing game
// update callback, retain the caller's world identity and are never replayed.
namespace eldennr_services {
using U32=std::uint32_t;using U64=std::uint64_t;using Ptr=std::uintptr_t;
inline constexpr U32 Revision=1;
inline constexpr U64 Capabilities=0x1f; // update observer, local choices, receipts, effect-owner identity, removal notice
inline constexpr U32 GameTimestamp=0x69E0DC2A,GameImageSize=0x07C5D600;
enum StateFlags:U32 {Installed=1,Ready=2,Busy=4,Faulted=8};
enum ChoiceFlags:U32 {Selectable=1,Render=2};
struct Frame {U32 size{sizeof(Frame)},revision{Revision};Ptr image{},player{},data{};U64 tick{};U32 slot{},flags{};};
using TickFn=void(__cdecl*)(const Frame*);
using RewriteFn=int(__cdecl*)(Ptr manager,Ptr packet);
struct Consumer {U32 size{sizeof(Consumer)},revision{Revision};TickFn tick{};};
struct ChoiceRequest {U32 size{sizeof(ChoiceRequest)},revision{Revision};Ptr player{},data{};U32 slot{},map{},lot{},packetLot{},expectedCount{},flags{};RewriteFn rewrite{};};
struct ChoiceReceipt {U32 size{sizeof(ChoiceReceipt)},revision{Revision};U32 completed{},created{},rejected{},rendered{};Ptr root{},manager{};};
struct Api {
 U32 size{sizeof(Api)},revision{Revision};U64 capabilities{Capabilities};
 U32(__cdecl* snapshot)(Frame*);
 U32(__cdecl* bind)(const Consumer*);
 U32(__cdecl* createChoice)(const ChoiceRequest*,ChoiceReceipt*);
 U32(__cdecl* unbind)(TickFn);
 Ptr effectApplyTarget{}; // read-only canonical gameplay hook identity
 // An F6 command removed this ability on purpose: the Core's own root/permission
 // recovery must not restore it. Local player only; returns 0 when rejected.
 U32(__cdecl* abilityRemoved)(Ptr player,U32 effect);
};
using OpenFn=const Api*(__cdecl*)(U32 size,U32 revision);
static_assert(sizeof(Frame)==48&&sizeof(Consumer)==16&&sizeof(ChoiceRequest)==56&&sizeof(ChoiceReceipt)==40&&sizeof(Api)==64);
}
