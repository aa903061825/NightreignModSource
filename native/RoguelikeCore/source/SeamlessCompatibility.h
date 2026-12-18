#pragma once
// Coexistence with any nrsc.dll that keeps the detour bytes below. No detour removal.
// The nrsc file hash is logged for diagnosis only; the byte guards decide installation.
#include <bcrypt.h>
#include "SeamlessAbi.generated.h"
#pragma comment(lib,"bcrypt.lib")
namespace seamless_compat {
bool Bytes(UP a,U8* out,std::size_t n) noexcept {__try{if(!a)return false;memcpy(out,reinterpret_cast<const void*>(a),n);return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
bool Equal(UP a,const U8* expected,std::size_t n) noexcept {std::array<U8,128>b{};return n<=b.size()&&Bytes(a,b.data(),n)&&memcmp(b.data(),expected,n)==0;}
UP Resolve(UP a) noexcept {
 std::array<UP,4> seen{};
 for(unsigned i=0;i<seen.size();++i){if(!a)return 0;for(unsigned j=0;j<i;++j)if(seen[j]==a)return 0;seen[i]=a;
  U8 b[14]{};if(!Bytes(a,b,sizeof b))return 0;
  if(b[0]==0xE9){std::int32_t delta;memcpy(&delta,b+1,4);a=a+5+delta;continue;}
  if(b[0]==0xFF&&b[1]==0x25){std::int32_t delta;memcpy(&delta,b+2,4);UP target{};if(!Bytes(a+6+delta,reinterpret_cast<U8*>(&target),8))return 0;a=target;continue;}
  return a;
 }return 0;
}
bool FileSha256(const wchar_t* path,std::array<U8,32>& digest) noexcept {
 HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,nullptr);if(file==INVALID_HANDLE_VALUE)return false;
 BCRYPT_ALG_HANDLE alg{};BCRYPT_HASH_HANDLE hash{};bool ok=BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0;
 if(ok)ok=BCryptCreateHash(alg,&hash,nullptr,0,nullptr,0,0)>=0;
 U8 buffer[65536];DWORD n{};while(ok){if(!ReadFile(file,buffer,sizeof buffer,&n,nullptr)){ok=false;break;}if(!n)break;ok=BCryptHashData(hash,buffer,n,0)>=0;}
 if(ok)ok=BCryptFinishHash(hash,digest.data(),static_cast<ULONG>(digest.size()),0)>=0;
 if(hash)BCryptDestroyHash(hash);if(alg)BCryptCloseAlgorithmProvider(alg,0);CloseHandle(file);return ok;
}
U32 ImageSize(UP at) noexcept {
 auto lfanew=Read<std::int32_t>(at+0x3c);if(!at||Read<std::uint16_t>(at)!=IMAGE_DOS_SIGNATURE||lfanew<=0||lfanew>0x10000)return 0;
 const auto nt=at+lfanew;if(Read<U32>(nt)!=IMAGE_NT_SIGNATURE||Read<std::uint16_t>(nt+4)!=IMAGE_FILE_MACHINE_AMD64)return 0;
 return Read<U32>(nt+0x50);
}
// Any loaded x64 nrsc image; its detours are judged by BoundsProvider/RewardFactory/SixPlayerProviderGuards.
UP SeamlessModule() noexcept {
 const auto module=GetModuleHandleW(L"nrsc.dll");if(!module)return 0;const UP at=reinterpret_cast<UP>(module);
 if(!ImageSize(at))return 0;
 const auto nt=at+Read<std::int32_t>(at+0x3c);std::array<U8,32> digest{};wchar_t path[32768];
 const bool hashed=GetModuleFileNameW(module,path,32768)&&FileSha256(path,digest);std::array<char,65> hex{};
 if(hashed)for(std::size_t i=0;i<digest.size();++i)sprintf_s(hex.data()+2*i,hex.size()-2*i,"%02x",digest[i]);else strcpy_s(hex.data(),hex.size(),"unreadable");
 Log("SEAMLESS_IDENTITY|nrsc_sha256=%s|reference_243eec92=%u|timestamp=%08X|image_size=%X|log_only",hex.data(),unsigned(hashed&&digest==seamless_abi::moduleSha256),Read<U32>(nt+8),Read<U32>(nt+0x50));
 return at;
}
bool BoundsProvider(UP nrsc) noexcept {
 // The provider owns only MOV ECX / its own detour. We own the untouched 10-byte continuation.
 if(!Equal(imageBase+abi::recipientFinalizeRva,abi::recipientFinalizeBytes.data(),abi::recipientFinalizeBytes.size()))return false;
 if(Equal(imageBase+abi::recipientBoundsRva,abi::recipientBoundsBytes.data(),5))return true;
 if(!nrsc||Resolve(imageBase+abi::recipientBoundsRva)!=nrsc+seamless_abi::boundsRva)return false;
 if(!Equal(nrsc+seamless_abi::boundsRva,seamless_abi::boundsBytes.data(),seamless_abi::boundsBytes.size()))return false;
 UP resume{};if(!Bytes(nrsc+seamless_abi::boundsResumeSlotRva,reinterpret_cast<U8*>(&resume),8))return false;
 return resume==imageBase+abi::recipientFinalizeRva;
}
bool RewardFactory(UP nrsc) noexcept {
 const UP entry=imageBase+abi::rewardFactoryRva;
 if(Equal(entry,abi::rewardFactoryBytes.data(),abi::rewardFactoryBytes.size()))return true;
 if(!nrsc||Read<U8>(entry)!=0xE9||!Equal(entry+5,abi::rewardFactoryBytes.data()+5,abi::rewardFactoryBytes.size()-5))return false;
 U8 stub[28]{};const UP target=Resolve(entry);if(!target||!Bytes(target,stub,sizeof stub))return false;
 const U8 moveContext[]={0x66,0x48,0x0F,0x6E,0xE8,0x49,0xBB};
 if(stub[0]!=0x48||stub[1]!=0xB8||memcmp(stub+10,moveContext,sizeof moveContext)||stub[25]!=0x41||stub[26]!=0xFF||stub[27]!=0xE3)return false;
 UP context{},callback{};memcpy(&context,stub+2,8);memcpy(&callback,stub+17,8);
 return context&&callback==nrsc+seamless_abi::factoryCallbackRva&&Equal(callback,seamless_abi::factoryCallbackBytes.data(),seamless_abi::factoryCallbackBytes.size());
}
void Mismatch(const char* name,UP rva,const U8* expected,std::size_t n) noexcept {
 std::array<U8,80>b{};std::array<char,161> got{},want{};n=std::min(n,b.size());const bool read=Bytes(imageBase+rva,b.data(),n);
 for(std::size_t i=0;i<n;++i){sprintf_s(got.data()+2*i,got.size()-2*i,"%02X",b[i]);sprintf_s(want.data()+2*i,want.size()-2*i,"%02X",expected[i]);}
 Log("INSTALL_REJECT|guard=%s|rva=%llX|readable=%u|expected=%s|actual=%s",name,static_cast<unsigned long long>(rva),unsigned(read),want.data(),got.data());
}
bool AllGuards() noexcept {
 bool ok=true;
 #define CHECK_ABI(name) if(!Equal(imageBase+abi::name##Rva,abi::name##Bytes.data(),abi::name##Bytes.size())){Mismatch(#name,abi::name##Rva,abi::name##Bytes.data(),abi::name##Bytes.size());ok=false;}
 CHECK_ABI(inventoryAdd);CHECK_ABI(inventoryChange);CHECK_ABI(recipientFinalize);CHECK_ABI(menuOpen);CHECK_ABI(menuStatus);CHECK_ABI(menuSuccess);CHECK_ABI(inventoryCount);CHECK_ABI(inventoryList);CHECK_ABI(itemQuantityChange);CHECK_ABI(menuUpdate);CHECK_ABI(menuClose);
 #undef CHECK_ABI
 const UP nrsc=SeamlessModule();if(GetModuleHandleW(L"nrsc.dll")&&!nrsc){Log("INSTALL_REJECT|nrsc_module_identity|not_x64_image");ok=false;}
 if(!BoundsProvider(nrsc)){Mismatch("recipientBoundsProvider",abi::recipientBoundsRva,abi::recipientBoundsBytes.data(),abi::recipientBoundsBytes.size());ok=false;}
 if(!RewardFactory(nrsc)){Mismatch("rewardFactoryProvider",abi::rewardFactoryRva,abi::rewardFactoryBytes.data(),abi::rewardFactoryBytes.size());ok=false;}
 if(ok)Log("COMPATIBILITY_PASS|provider=%s|upstream_factory_and_bounds_detours_preserved|continuation=576A83|inventory_helper_guard_ends_at_ret",nrsc?"nrsc_detour_bytes":"native");return ok;
}
}
