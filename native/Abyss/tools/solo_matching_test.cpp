// Check the solo default after the entry hook is installed on a sparse, private copy of the pinned PE.
// Only read headers and contract sites. Never run the game or call its code.
#include <windows.h>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include "abyss_solo_matching.h"
#include "abyss_native_entry.h"

namespace solo = abyss_solo_matching;
static void Check(bool ok,const char* text){if(!ok)throw std::runtime_error(text);}
int main(int argc,char** argv) try {
    Check(argc==2,"usage: AbyssSoloMatchingTests <pinned game exe>");
    std::ifstream file(argv[1],std::ios::binary);
    const auto size=abyss_menu_contract::gameImageSize;
    auto* page=static_cast<unsigned char*>(VirtualAlloc(nullptr,size,MEM_RESERVE,PAGE_NOACCESS));
    Check(page!=nullptr,"fixture image reserve");
    auto commit=[&](unsigned at,size_t n){
        Check(at<=size-n&&VirtualAlloc(page+at,n,MEM_COMMIT,PAGE_EXECUTE_READWRITE),"fixture page");
    };
    auto copy=[&](unsigned rva,unsigned offset,unsigned bytes){
        commit(rva,bytes);
        Check(bool(file.seekg(offset).read(reinterpret_cast<char*>(page+rva),bytes)),"missing PE data");
    };
    copy(0,0,4096);
    auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(page);
    Check(dos->e_magic==IMAGE_DOS_SIGNATURE&&dos->e_lfanew>0&&dos->e_lfanew<1024,"PE header");
    auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(page+dos->e_lfanew);
    Check(nt->FileHeader.NumberOfSections<64&&nt->FileHeader.SizeOfOptionalHeader==sizeof(nt->OptionalHeader),"sections");
    const auto* sections=IMAGE_FIRST_SECTION(nt);
    auto copySites=[&](const auto& list){
        for(const auto& site:list){
            bool found=false;
            for(unsigned i=0;i<nt->FileHeader.NumberOfSections;++i){
                const auto& s=sections[i];
                if(site.rva>=s.VirtualAddress&&site.rva+64<=s.VirtualAddress+s.SizeOfRawData){
                    copy(site.rva,s.PointerToRawData+site.rva-s.VirtualAddress,64);
                    found=true;break;
                }
            }
            Check(found,"missing fixture signature");
        }
    };
    copySites(abyss_menu_contract::signatures);copySites(abyss_entry_contract::signatures);copySites(solo::Signatures);
    const auto base=reinterpret_cast<uintptr_t>(page);
    unsigned char root[256]{},save[0x1050]{};
    auto put=[](unsigned char* at,void* p){std::memcpy(at,&p,sizeof p);};
    commit(solo::RootRva,sizeof(void*));put(page+solo::RootRva,root);put(root+solo::BlockOffset,save);
    Check(MH_Initialize()==MH_OK,"fixture init");
    auto& mode=save[solo::ModeOffset];int was=-1;
    Check(solo::Guard(base),"clean matchmaking contract");
    page[abyss_entry_contract::getterRva]^=1;
    Check(solo::Apply(base,was)==solo::Result::Unsupported&&mode==0,"unverified list accepted");
    page[abyss_entry_contract::getterRva]^=1;
    Check(abyss_entry::runtime.Install(base),"install real list hooks");
    Check(!abyss_menu::GuardGame(base),"fixture did not replace the getter");
    Check(solo::Apply(base,was)==solo::Result::Set&&was==0&&mode==2,"solo default lost after entrance install");
    Check(solo::Apply(base,was)==solo::Result::Already&&was==2&&mode==2,"already solo");
    mode=1;Check(solo::Apply(base,was)==solo::Result::Set&&was==1&&mode==2,"duo default");
    mode=3;Check(solo::Apply(base,was)==solo::Result::Unreadable&&mode==3,"unknown mode overwritten");
    mode=0;
    for(const auto& site:solo::Signatures){
        page[site.rva]^=1;
        Check(solo::Apply(base,was)==solo::Result::Unsupported&&mode==0,"changed matchmaking signature accepted");
        page[site.rva]^=1;
    }
    Check(!solo::Guard(base+1),"foreign base accepted");
    Check(MH_Uninitialize()==MH_OK,"fixture cleanup");
    VirtualFree(page,0,MEM_RELEASE);
    std::cout<<"PASS solo matching"<<std::endl;
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<std::endl;return 1;}
