#pragma once
#include "abyss_coop.h"
namespace abyss_opening {
// Never serialized. Only the pinned 673AF0 caller, after Ticket::Take, supplies
// a serial and preWorld=true. Recovery supplies neither. Successful native
// readback may authorize another initialization generation of this SAME ticket.
struct ProcessGrantProof {
 abyss_coop::Packet packet{};abyss_coop::Id self{};std::uint64_t serial{};
 bool talisman{},seed{};
 bool Matches(const abyss_coop::Packet& p,abyss_coop::Id id,std::uint64_t ticket)const {
  return serial&&serial==ticket&&self==id&&abyss_coop::SameConfig(packet,p);
 }
};
}
