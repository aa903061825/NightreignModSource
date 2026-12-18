#pragma once
// Reuse Reeds' existing inclusion flag and run-persistent ability effect.
// No new flag, save field, weapon-possession heuristic or network state.
namespace reeds_once {
inline constexpr U32 Flag=19008831u, Effect=9778630u;
template<class HasEffect,class Legacy> U32 Inclusion(bool valid,HasEffect has,Legacy legacy) {
 // Unknown/non-recipient consumers keep their original event semantics.
 // A known recipient must not borrow the host's legacy availability flag.
 return valid?(has(Effect)?0u:1u):legacy();
}
template<class Queue> bool Pending(const Queue& queue,unsigned head,unsigned count,UP owner,U32 slot) {
 for(unsigned n=0;n<count;++n){const auto& q=queue[(head+n)%queue.size()];
  if(q.passive&&q.ability==Effect&&q.ownerData==owner&&q.recipient==slot)return true;
 }
 return false;
}
}
