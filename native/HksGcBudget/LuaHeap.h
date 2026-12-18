#pragma once
#include "../common/havok-capacity/Capacity.h"
// AI Lua 5.0 heap: the fixed "LUA" heap capacity and the free-before-error defect in its
// grow/resize routines. Exact 1.3.3.0 image only (same hash/image guards as Budget.cpp).
namespace LuaHeap {
constexpr size_t NameTableRva=0x39d9b50, BudgetTableRva=0x39d9c40, LuaIndex=18, Profiles=4, ProfileStride=30;
constexpr size_t HeapRva=0x39d7da8;   // Dantelion heap embedded in the LUA backing allocator 0x39d7d80
constexpr size_t CreateRva=0xf607ae;  // lookup "LUA" -> VirtualAlloc -> heap init 0x2198e30
constexpr size_t GrowRva=0x22d074c, GrowBranchRva=0x22d0767;     // 74 19 -> 74 2b
constexpr size_t ResizeRva=0x22d083e, ResizeBranchRva=0x22d0842; // 74 15 -> 74 27
constexpr size_t ResizeStubRva=0x7081702;
constexpr unsigned char GrowOld=0x19, GrowNew=0x2b, ResizeOld=0x15, ResizeNew=0x27;
constexpr uint64_t OriginalBytes=20ull*1024*1024, ExpandedBytes=64ull*1024*1024;
enum class Result {Applied,AlreadyPatched,Hash,Image,Code,Name,Late,Budget,Protect,Restore};
const char* Name(Result result);
// Before heap creation: LUA budget 20 -> 64 MiB in all four memory profiles.
Result ApplyCapacity(unsigned char* base,size_t size,const char* hash);
// Null allocation in grow 0x22d06b0 / resize 0x22d07e0 raises the existing Lua memory error
// without first releasing the caller's old array (the caller keeps that pointer and frees it later).
Result ApplyFreeGuard(unsigned char* base,size_t size,const char* hash);
struct Sample {bool valid=false;uint64_t total=0,used=0,live=0;int largestFreeLog2=-1;};
Sample Read(const unsigned char* base); // unlocked read of heap counters; caller guards with SEH
}
