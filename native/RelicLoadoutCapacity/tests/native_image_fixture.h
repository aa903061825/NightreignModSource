// Shared private PE fixture extracted from deep_night_test.cpp.
// Applies PE DIR64 relocations only when explicitly requested. No LoadLibrary,
// imports, TLS callbacks, game entry point or process attachment is performed.
#pragma once
#include <Windows.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>
namespace abyss_fixture {
struct Image {
    unsigned char* bytes{};size_t size{};std::uint64_t preferredBase{};size_t relocationCount{};
    explicit Image(const std::wstring& path,bool relocate=false,std::uintptr_t allocation=0){
        std::ifstream file(std::filesystem::path(path),std::ios::binary);
        std::vector<unsigned char> raw((std::istreambuf_iterator<char>(file)),{});
        if(raw.size()<sizeof(IMAGE_DOS_HEADER))throw std::runtime_error("image input missing");
        auto dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(raw.data());
        if(dos->e_magic!=IMAGE_DOS_SIGNATURE||dos->e_lfanew<=0||size_t(dos->e_lfanew)+sizeof(IMAGE_NT_HEADERS64)>raw.size())throw std::runtime_error("invalid DOS header");
        auto nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(raw.data()+dos->e_lfanew);
        if(nt->Signature!=IMAGE_NT_SIGNATURE||nt->FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64||nt->OptionalHeader.SizeOfImage>512*1024*1024)throw std::runtime_error("invalid PE header");
        size=nt->OptionalHeader.SizeOfImage;
        bytes=static_cast<unsigned char*>(VirtualAlloc(reinterpret_cast<void*>(allocation),size,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
        if(!bytes)throw std::runtime_error("private image allocation failed");
        if(nt->OptionalHeader.SizeOfHeaders>raw.size())throw std::runtime_error("invalid header size");
        std::memcpy(bytes,raw.data(),nt->OptionalHeader.SizeOfHeaders);
        auto section=IMAGE_FIRST_SECTION(nt);
        for(unsigned i=0;i<nt->FileHeader.NumberOfSections;++i){
            const auto& s=section[i];
            if(size_t(s.PointerToRawData)+s.SizeOfRawData>raw.size()||size_t(s.VirtualAddress)+s.SizeOfRawData>size)throw std::runtime_error("section bounds");
            if(s.SizeOfRawData)std::memcpy(bytes+s.VirtualAddress,raw.data()+s.PointerToRawData,s.SizeOfRawData);
        }
        preferredBase=nt->OptionalHeader.ImageBase;
        if(relocate){
            const auto& dir=nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
            if(!dir.Size||size_t(dir.VirtualAddress)+dir.Size>size)throw std::runtime_error("relocation directory bounds");
            for(size_t at=dir.VirtualAddress;at<size_t(dir.VirtualAddress)+dir.Size;){
                if(at+sizeof(IMAGE_BASE_RELOCATION)>size_t(dir.VirtualAddress)+dir.Size)throw std::runtime_error("relocation block bounds");
                const auto* block=reinterpret_cast<const IMAGE_BASE_RELOCATION*>(bytes+at);
                if(block->SizeOfBlock<sizeof(*block)||(block->SizeOfBlock-sizeof(*block))%2||at+block->SizeOfBlock>size_t(dir.VirtualAddress)+dir.Size)throw std::runtime_error("invalid relocation block");
                const auto* entries=reinterpret_cast<const WORD*>(bytes+at+sizeof(*block));
                for(size_t i=0;i<(block->SizeOfBlock-sizeof(*block))/2;++i){
                    const auto kind=entries[i]>>12;if(kind==IMAGE_REL_BASED_ABSOLUTE)continue;
                    const size_t target=size_t(block->VirtualAddress)+(entries[i]&0xfff);
                    if(kind!=IMAGE_REL_BASED_DIR64||target+8>size)throw std::runtime_error("unexpected relocation type/bounds");
                    std::uint64_t value=0;std::memcpy(&value,bytes+target,8);value+=base()-preferredBase;std::memcpy(bytes+target,&value,8);++relocationCount;
                }
                at+=block->SizeOfBlock;
            }
        }
        for(unsigned i=0;i<nt->FileHeader.NumberOfSections;++i){
            const auto& s=section[i];if(s.Characteristics&IMAGE_SCN_MEM_EXECUTE){
                DWORD old{};const size_t length=std::max<size_t>(s.Misc.VirtualSize,s.SizeOfRawData);
                if(size_t(s.VirtualAddress)+length>size||!VirtualProtect(bytes+s.VirtualAddress,length,PAGE_EXECUTE_READ,&old))throw std::runtime_error("fixture text protection");
            }
        }
    }
    ~Image(){if(bytes)VirtualFree(bytes,0,MEM_RELEASE);}
    Image(const Image&)=delete;
    std::uintptr_t base()const{return reinterpret_cast<std::uintptr_t>(bytes);}
    void Write(size_t offset,const void* data,size_t n){
        if(offset>size||n>size-offset)throw std::runtime_error("fixture write bounds");
        DWORD old{},unused{};if(!VirtualProtect(bytes+offset,n,PAGE_EXECUTE_READWRITE,&old))throw std::runtime_error("fixture write protect");
        std::memcpy(bytes+offset,data,n);FlushInstructionCache(GetCurrentProcess(),bytes+offset,n);
        if(!VirtualProtect(bytes+offset,n,old,&unused))throw std::runtime_error("fixture restore protect");
    }
};
}
