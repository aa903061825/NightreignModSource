#pragma once
#include <windows.h>
#include <bcrypt.h>
#include <array>
#include <string>
#include <vector>
namespace nrseed {
inline std::wstring module_path(HMODULE module) {
    std::wstring path(32768,L'\0');
    const auto length=GetModuleFileNameW(module,path.data(),static_cast<DWORD>(path.size()));
    if(!length || length>=path.size())return {};
    path.resize(length);return path;
}
inline bool file_sha256(const std::wstring& path,const char* expected) noexcept {
    BCRYPT_ALG_HANDLE algorithm=nullptr;BCRYPT_HASH_HANDLE hash=nullptr;
    HANDLE file=INVALID_HANDLE_VALUE;bool ok=false;std::vector<UCHAR> object;
    try {do {
        if(BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)break;
        DWORD size=0,copied=0;
        if(BCryptGetProperty(algorithm,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&size),sizeof size,&copied,0)<0 || !size || size>1048576)break;
        object.resize(size);
        if(BCryptCreateHash(algorithm,&hash,object.data(),size,nullptr,0,0)<0)break;
        file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file==INVALID_HANDLE_VALUE)break;
        std::array<UCHAR,65536> bytes{};bool readable=true;
        for(;;){DWORD count=0;if(!ReadFile(file,bytes.data(),static_cast<DWORD>(bytes.size()),&count,nullptr)){readable=false;break;}if(!count)break;if(BCryptHashData(hash,bytes.data(),count,0)<0){readable=false;break;}}
        std::array<UCHAR,32> digest{};
        if(!readable || BCryptFinishHash(hash,digest.data(),static_cast<ULONG>(digest.size()),0)<0)break;
        constexpr char hex[]="0123456789abcdef";std::string actual;
        for(const auto byte:digest){actual+=hex[byte>>4];actual+=hex[byte&15];}
        ok=actual==expected;
    }while(false);}catch(...){ok=false;}
    if(hash)(void)BCryptDestroyHash(hash);
    if(algorithm)(void)BCryptCloseAlgorithmProvider(algorithm,0);
    if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);
    return ok;
}
}
