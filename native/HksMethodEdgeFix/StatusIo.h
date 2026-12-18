#pragma once
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <bcrypt.h>
#include <cstring>
#include <stdexcept>
#pragma comment(lib,"bcrypt.lib")
namespace status_io {
namespace fs=std::filesystem;
inline std::string Q(const std::string& s) {
    std::ostringstream o;o<<'"';for(unsigned char c:s){if(c=='"'||c=='\\')o<<'\\'<<c;else if(c<32){char b[7];sprintf_s(b,"\\u%04x",c);o<<b;}else o<<c;}o<<'"';return o.str();
}
inline std::string Now(){SYSTEMTIME t{};GetSystemTime(&t);char s[40];sprintf_s(s,"%04u-%02u-%02uT%02u:%02u:%02u.%03uZ",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,t.wMilliseconds);return s;}
inline bool Write(const fs::path& p,const std::string& s) {
    auto tmp=p;tmp+=L".tmp";{std::ofstream f(tmp,std::ios::binary|std::ios::trunc);f<<s;f.flush();if(!f)return false;}
    return MoveFileExW(tmp.c_str(),p.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=FALSE;
}
inline std::string Bytes(const void* p,size_t n){const char* h="0123456789abcdef";auto b=static_cast<const BYTE*>(p);std::string r;r.reserve(n*2);for(size_t i=0;i<n;i++){r+=h[b[i]>>4];r+=h[b[i]&15];}return r;}
inline std::string Sha256(const fs::path& p) {
    BCRYPT_ALG_HANDLE alg=nullptr;BCRYPT_HASH_HANDLE hash=nullptr;DWORD n=0,len=0;
    if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)return {};
    if(BCryptGetProperty(alg,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&len),sizeof(len),&n,0)<0){BCryptCloseAlgorithmProvider(alg,0);return {};}
    std::vector<BYTE> object(len),buf(1024*1024);BYTE digest[32]{};
    if(BCryptCreateHash(alg,&hash,object.data(),len,nullptr,0,0)<0){BCryptCloseAlgorithmProvider(alg,0);return {};}
    std::ifstream f(p,std::ios::binary);bool ok=bool(f);while(ok && f){f.read(reinterpret_cast<char*>(buf.data()),buf.size());auto count=f.gcount();if(count>0 && BCryptHashData(hash,buf.data(),ULONG(count),0)<0)ok=false;}
    if(f.bad())ok=false;if(ok)ok=BCryptFinishHash(hash,digest,32,0)>=0;BCryptDestroyHash(hash);BCryptCloseAlgorithmProvider(alg,0);return ok?Bytes(digest,32):std::string{};
}
inline std::wstring Env(const wchar_t* name){DWORD n=GetEnvironmentVariableW(name,nullptr,0);if(!n)return {};std::wstring r(n,L'\0');DWORD got=GetEnvironmentVariableW(name,r.data(),n);if(!got||got>=n)return {};r.resize(got);return r;}
inline std::wstring SelfPath(HMODULE m=nullptr){std::wstring r(32768,L'\0');DWORD n=GetModuleFileNameW(m,r.data(),DWORD(r.size()));if(!n||n>=r.size())return {};r.resize(n);return r;}
}
