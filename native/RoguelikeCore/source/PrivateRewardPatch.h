#pragma once
// Preserve the ordinary type-4 route. The extra type-2 route requires the exact
// thread, packet and manager of PrivateRewardInsertHook, not merely a local slot.
Code PrivateRewardClientGate(UP normal,UP local,UP rejected) {
 Code c;c.bytes({0x41,0x52,0x41,0x53,0x49,0xBB});c.u64(reinterpret_cast<UP>(&privateInsert));
 std::vector<std::size_t> fallback;
 c.bytes({0x83,0xF8,0x02});fallback.push_back(c.jcc(0x85));
 c.bytes({0x65,0x44,0x8B,0x14,0x25,0x48,0,0,0,0x45,0x3B,0x13});fallback.push_back(c.jcc(0x85));
 c.bytes({0x49,0x3B,0x7B,0x08});fallback.push_back(c.jcc(0x85));
 c.bytes({0x4D,0x3B,0x73,0x10});fallback.push_back(c.jcc(0x85));
 c.bytes({0x41,0x5B,0x41,0x5A});c.absolute(local);
 for(auto x:fallback)c.label(x,c.b.size());
 c.bytes({0x41,0x5B,0x41,0x5A,0x83,0xF8,0x04});auto no=c.jcc(0x85);
 c.absolute(normal);c.label(no,c.b.size());c.absolute(rejected);return c;
}
bool PrivateRewardGuards() noexcept {
 return ExactGuard(private_group_abi::callRva,private_group_abi::callBytes.data(),private_group_abi::callBytes.size())
  &&ExactGuard(private_group_abi::functionRva,private_group_abi::functionBytes.data(),private_group_abi::functionBytes.size())
  &&ExactGuard(private_reward_abi::insertCallRva,private_reward_abi::insertCallBytes.data(),private_reward_abi::insertCallBytes.size())
  &&ExactGuard(private_reward_abi::clientGateRva,private_reward_abi::clientGateBytes.data(),private_reward_abi::clientGateBytes.size())
  &&ExactGuard(private_reward_abi::localInsertRva,private_reward_abi::localInsertBytes.data(),private_reward_abi::localInsertBytes.size())
  &&ExactGuard(0x6A1BA0,private_reward_abi::networkGetterBytes.data(),private_reward_abi::networkGetterBytes.size());
}
