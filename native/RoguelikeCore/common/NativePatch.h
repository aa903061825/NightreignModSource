#pragma once
struct Code {std::vector<U8> b;void bytes(std::initializer_list<U8> x){b.insert(b.end(),x.begin(),x.end());}void u32(U32 x){auto p=reinterpret_cast<U8*>(&x);b.insert(b.end(),p,p+4);}void u64(UP x){auto p=reinterpret_cast<U8*>(&x);b.insert(b.end(),p,p+8);}void absolute(UP x){bytes({0xFF,0x25,0,0,0,0});u64(x);}std::size_t jcc(U8 cc){bytes({0x0F,cc});auto n=b.size();u32(0);return n;}void label(std::size_t fix,std::size_t target){auto d=static_cast<std::int32_t>(target-fix-4);memcpy(b.data()+fix,&d,4);}};
// First free 64 KiB block above the image, as before. A module mapped at the top of user space
// (nrsc.dll at 0x7FFFFC540000 in a player) has nothing above it, so then take
// the nearest block below. Either side stays within 0x60000000 of the image, inside rel32 reach.
void* NearMemory(UP base,U32 size) {
 constexpr UP block=0x10000,span=0x60000000;
 SYSTEM_INFO system{};GetSystemInfo(&system);
 const UP lowest=reinterpret_cast<UP>(system.lpMinimumApplicationAddress),highest=reinterpret_cast<UP>(system.lpMaximumApplicationAddress);
 const UP above=(base+size+block-1)&~(block-1);
 for(UP distance=0;distance<span&&above+distance<=highest-(block-1);distance+=block){auto p=VirtualAlloc(reinterpret_cast<void*>(above+distance),block,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);if(p)return p;}
 const UP below=base&~(block-1);
 for(UP distance=block;distance<=span&&distance<=below&&below-distance>=lowest;distance+=block){auto p=VirtualAlloc(reinterpret_cast<void*>(below-distance),block,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);if(p)return p;}
 return nullptr;
}
struct Patch {UP address{};std::vector<U8> before,after;};
Patch JumpPatch(UP address,const U8* before,std::size_t size,UP destination) {
 Patch patch;patch.address=address;patch.before.assign(before,before+size);patch.after.assign(size,0x90);patch.after[0]=0xE9;
 const auto delta=static_cast<std::int64_t>(destination)-static_cast<std::int64_t>(address+5);
 if(delta<INT32_MIN||delta>INT32_MAX)return {};auto rel=static_cast<std::int32_t>(delta);memcpy(patch.after.data()+1,&rel,4);return patch;
}
bool ExactGuard(UP rva,const U8* data,std::size_t length){return memcmp(reinterpret_cast<void*>(imageBase+rva),data,length)==0;}
