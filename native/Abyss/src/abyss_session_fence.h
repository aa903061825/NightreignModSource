// Process-local session permission. Persisted L/N values are data, never authority.
#pragma once
#include <cstdint>
namespace abyss_session_fence {
struct Owner {
 std::uintptr_t manager{},data{},player{};std::uint32_t role{};
 bool Valid()const noexcept{return manager&&data&&player&&role;}
 bool operator==(const Owner&)const=default;
};
class RemoteFence {
public:
 static constexpr std::uint64_t MaxSilentMs=2500;
 bool Observe(const Owner& current,bool readable,bool mode,std::uint32_t nextToken,
              std::uint16_t nextSequence,bool hub,bool ended,std::uint64_t now) noexcept {
  if(!current.Valid()||current.role==1){Reset();return false;}
  if(!(current==owner_)){Reset();owner_=current;}
  if(ended||(outside_&&hub)){
   blocked_=nextToken;token_=0;sequence_=0;advanced_=false;outside_=false;return false;
  }
  if(!readable||!mode||!nextToken||!nextSequence){
   if(now-lastAdvance_>MaxSilentMs){advanced_=false;token_=0;sequence_=0;}
   return false;
  }
  if(blocked_&&blocked_==nextToken)return false;
  if(nextToken!=token_){token_=nextToken;sequence_=nextSequence;lastAdvance_=now;advanced_=false;return false;}
  if(nextSequence!=sequence_){
   const auto delta=std::uint16_t(nextSequence-sequence_);
   if(delta>32767u){advanced_=false;sequence_=nextSequence;lastAdvance_=now;return false;}
   sequence_=nextSequence;lastAdvance_=now;advanced_=true;
  }
  if(now<lastAdvance_||now-lastAdvance_>MaxSilentMs){advanced_=false;return false;}
  if(advanced_&&!hub)outside_=true;
  return advanced_;
 }
 void Reset()noexcept{owner_={};token_=0;sequence_=0;lastAdvance_=0;advanced_=false;outside_=false;blocked_=0;}
 void Revoke()noexcept{blocked_=token_;token_=0;sequence_=0;advanced_=false;outside_=false;}
 bool SameOwner(const Owner& owner)const noexcept{return owner==owner_;}
 std::uint32_t Token()const noexcept{return token_;}
private:
 Owner owner_{};std::uint32_t token_{},blocked_{};std::uint16_t sequence_{};
 std::uint64_t lastAdvance_{};bool advanced_{},outside_{};
};
} // namespace abyss_session_fence
