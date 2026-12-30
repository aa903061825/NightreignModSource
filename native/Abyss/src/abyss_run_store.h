#pragma once
#include "abyss_coop_protocol.h"
#include <Windows.h>
#include <filesystem>
#include <fstream>
#include <unordered_map>
namespace abyss_coop {
// All writes are task-save sidecars. No normal game save is opened here.
class RunStore {
 std::filesystem::path root_;
 static bool Durable(const std::filesystem::path& path,const std::string& text,bool exclusive){
  HANDLE f=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,exclusive?CREATE_NEW:CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
  if(f==INVALID_HANDLE_VALUE)return false;DWORD written=0;
  const bool okay=WriteFile(f,text.data(),DWORD(text.size()),&written,nullptr)&&written==text.size()&&FlushFileBuffers(f);
  CloseHandle(f);return okay;
 }
 std::filesystem::path Key(const Packet& p,Id self,const wchar_t* suffix)const{
  return root_/(std::to_wstring(p.master)+L"-"+std::to_wstring(p.run)+L"-"+std::to_wstring(p.token)+L"-"+std::to_wstring(self)+suffix);
 }
public:
 void Configure(const std::filesystem::path& root){root_=root;std::error_code e;std::filesystem::create_directories(root_,e);if(e)root_.clear();}
 bool Ready()const{return !root_.empty();}
 bool SaveConfig(const Packet& p,Id self){
  if(!Ready()||!self||!p.master)return false;
  auto path=root_/(L"session-"+std::to_wstring(self)+L"-"+std::to_wstring(p.master)+L".dat");
  auto temp=path;temp+=L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
  // Second line: the late members of this proposal, so a late member's restart still finds itself.
  if(!Durable(temp,Encode(p)+"\n"+EncodeLate(p),false))return false;
  return MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=FALSE;
 }
 bool LoadConfig(Id self,Id master,Packet& p){
  if(!Ready())return false;std::ifstream f(root_/(L"session-"+std::to_wstring(self)+L"-"+std::to_wstring(master)+L".dat"));
  std::string text,late;std::getline(f,text);std::getline(f,late);
  if(!Decode(text,p))return false;AttachLate(late,p);return p.master==master&&p.Member(self);
 }
 // Durable write-ahead claim precedes each native Add. An existing or corrupt
 // claim is never retried. Thus a crash after claim and before Add is ambiguous
 // and suppressed; absence of a claim proves this player can receive a补发.
 bool Claim(const Packet& p,Id self,unsigned item){
  if(!Ready()||!self||!p.run||!p.token)return false;
  const auto suffix=item==1?L"-talisman.claim":L"-seed.claim";
  return Durable(Key(p,self,suffix),Encode(p),true);
 }
 bool Claimed(const Packet& p,Id self,unsigned item)const{if(!Ready())return false;std::error_code e;const bool found=std::filesystem::exists(Key(p,self,item==1?L"-talisman.claim":L"-seed.claim"),e);return found||bool(e);}
 bool Commit(const Packet& p,Id self,unsigned item){return Ready()&&Durable(Key(p,self,item==1?L"-talisman.delivered":L"-seed.delivered"),Encode(p),true);}
 bool Settle(const Packet& p,Id self,std::uint64_t before,std::uint64_t after){return Ready()&&Durable(Key(p,self,L"-settled.dat"),std::to_string(before)+" "+std::to_string(after),true);}
 bool Settled(const Packet& p,Id self,std::uint64_t& before,std::uint64_t& after){if(!Ready())return false;std::ifstream f(Key(p,self,L"-settled.dat"));return bool(f>>before>>after);}
 unsigned reads=0;   // files opened by RecoverPoints
 bool RecoverPoints(Id self,std::uint64_t current,std::uint64_t& recovered){
  recovered=current;if(!Ready()||!self)return false;const auto suffix=L"-"+std::to_wstring(self)+L"-settled.dat";
  // this runs every 5 s at the roundtable. Settle writes a file once (CREATE_NEW), so one that was read whole and
  // pays nothing here (other points, or a loss) is not opened again while its time and size stay; a payment is always read from disk.
  struct Seen{std::filesystem::file_time_type time;std::uintmax_t size;std::uint64_t before,after;};
  static thread_local std::unordered_map<std::wstring,Seen> seen;
  std::error_code e;for(unsigned pass=0;pass<64;++pass){bool advanced=false;
   for(const auto& entry:std::filesystem::directory_iterator(root_,e)){if(e)break;
    const auto name=entry.path().filename().wstring();if(!name.ends_with(suffix))continue;
    std::error_code bad;const auto time=entry.last_write_time(bad);const auto size=bad?0:entry.file_size(bad);const bool known=!bad&&size;
    if(known)if(const auto hit=seen.find(entry.path().native());hit!=seen.end()&&hit->second.time==time&&hit->second.size==size&&(hit->second.before!=recovered||hit->second.after<=recovered))continue;
    ++reads;std::uint64_t before{},after{};std::ifstream f(entry.path());if(!(f>>before>>after))continue;
    if(seen.size()>=65536)seen.clear();
    if(known)seen.insert_or_assign(entry.path().native(),Seen{time,size,before,after});
    if(before==recovered&&after>before){recovered=after;advanced=true;break;}}
   if(!advanced)break;
  }return recovered!=current;
 }
};
inline RunStore runStore;
}
