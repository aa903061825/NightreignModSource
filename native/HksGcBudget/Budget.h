#pragma once
#include "../common/havok-capacity/Capacity.h"
namespace HksGcBudget {
constexpr size_t CodeRva=0xd46488, LargeRva=0xd46489, SmallRva=0xd4648f;
constexpr uint32_t OldLarge=2000, OldSmall=200, NewLarge=4000, NewSmall=400;
enum class Result {Applied,AlreadyPatched,Hash,Image,Code,Late,Capacity,Protect,Restore};
const char* Name(Result result);
Result Apply(unsigned char* base,size_t size,const char* hash);
}
