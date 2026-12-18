#include "RevenantCompatibility.h"
#include <bcrypt.h>
#include <cstdint>
#include <cstring>
namespace revenant_compat {
namespace {
struct Build {const char* name;DWORD timestamp,imageSize,textRva,textSize,textVirtualSize;const char* textSha256;bool publicLeaf;};
constexpr Build builds[]={
    {"public-c9906d76",1790144448u,15626240u,4096u,487936u,487858u,
        "e4c4bc64b386a35207e71e7d3f811750ca697f029a9bf4869bc3212b8395f457",true},
    {"source-9e268ae9",1791005757u,15630336u,4096u,492032u,491634u,
        "b7b155f8dc6fa3878ed14f70a8cebb36011ece5fde80ad815f28fbdf45853c67",false},
    {"new-reconnect-4835f058",1791948184u,15659008u,4096u,514560u,514286u,
        "2cb143074b75baffccbdfaf39f25805814fe8fb0d4f411f68422a5fe7b089852",false},
    {"new-reconnect-7b48ad9e",1792383873u,15667200u,4096u,523776u,523342u,
        "6154382d08e2de2e43886a8489a241faebdb7ad872de125997b50ecec08aa06a",false},
    {"new-reconnect-3d1e3219",1791430770u,15646720u,4096u,510464u,510306u,
        "edb9c4d89308bf0d6be2f44b6c9f57c521ae7208dad29ee66813cef28ff82a55",false}
};
bool Read(std::uintptr_t at,void* buffer,SIZE_T length) noexcept {
    SIZE_T got{};
    return at>=0x10000&&length&&ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(at),buffer,length,&got)&&got==length;
}
bool HashText(std::uintptr_t at,DWORD length,const char* expected) noexcept {
    // Both accepted PE files have zero .text relocations. Their loaded raw-size
    // code sections therefore have exactly the file bytes, even under ASLR.
    if(!length||length>1024u*1024u)return false;
    auto* bytes=static_cast<PUCHAR>(HeapAlloc(GetProcessHeap(),0,length));
    if(!bytes)return false;
    BCRYPT_ALG_HANDLE algorithm{};unsigned char hash[32]{};bool ok=false;
    if(Read(at,bytes,length)&&BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0){
        if(BCryptHash(algorithm,nullptr,0,bytes,length,hash,sizeof(hash))>=0){
            char hex[65]{};constexpr char digits[]="0123456789abcdef";
            for(unsigned i=0;i<32;++i){hex[2*i]=digits[hash[i]>>4];hex[2*i+1]=digits[hash[i]&15];}
            ok=std::strcmp(hex,expected)==0;
        }
    }
    if(algorithm)BCryptCloseAlgorithmProvider(algorithm,0);
    HeapFree(GetProcessHeap(),0,bytes);
    return ok;
}
}
const char* IdentifySupportedBuild(HMODULE module) noexcept {
    const auto base=reinterpret_cast<std::uintptr_t>(module);
    IMAGE_DOS_HEADER dos{};IMAGE_NT_HEADERS64 nt{};
    if(!Read(base,&dos,sizeof(dos))||dos.e_magic!=IMAGE_DOS_SIGNATURE||dos.e_lfanew<=0||dos.e_lfanew>4096)return nullptr;
    const auto ntAt=base+static_cast<unsigned>(dos.e_lfanew);
    if(!Read(ntAt,&nt,sizeof(nt))||nt.Signature!=IMAGE_NT_SIGNATURE||nt.FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64||
       nt.OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC||nt.FileHeader.SizeOfOptionalHeader!=sizeof(IMAGE_OPTIONAL_HEADER64)||
       !nt.FileHeader.NumberOfSections||nt.FileHeader.NumberOfSections>96)return nullptr;
    const Build* matched=nullptr;
    for(const auto& build:builds)if(nt.FileHeader.TimeDateStamp==build.timestamp&&nt.OptionalHeader.SizeOfImage==build.imageSize){matched=&build;break;}
    if(!matched)return nullptr;
    IMAGE_SECTION_HEADER text{};unsigned textCount=0;
    const auto sections=ntAt+sizeof(DWORD)+sizeof(IMAGE_FILE_HEADER)+nt.FileHeader.SizeOfOptionalHeader;
    for(unsigned i=0;i<nt.FileHeader.NumberOfSections;++i){
        IMAGE_SECTION_HEADER section{};
        if(!Read(sections+i*sizeof(section),&section,sizeof(section)))return nullptr;
        constexpr char name[8]={'.','t','e','x','t',0,0,0};
        if(!std::memcmp(section.Name,name,8)){text=section;++textCount;}
    }
    if(textCount!=1||text.VirtualAddress!=matched->textRva||text.SizeOfRawData!=matched->textSize||text.Misc.VirtualSize!=matched->textVirtualSize||
       static_cast<std::uint64_t>(text.VirtualAddress)+text.SizeOfRawData>nt.OptionalHeader.SizeOfImage||
       !(text.Characteristics&IMAGE_SCN_MEM_EXECUTE))return nullptr;
    if(matched->publicLeaf){
        unsigned char leaf[3]{};constexpr unsigned char expected[]={0x31,0xc0,0xc3};
        if(!Read(base+0x63490,leaf,sizeof(leaf))||std::memcmp(leaf,expected,sizeof(leaf)))return nullptr;
    }
    return HashText(base+text.VirtualAddress,text.SizeOfRawData,matched->textSha256)?matched->name:nullptr;
}
}
