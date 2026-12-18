// Call the existing AssetStudio UnityCrunch transcoder for every original mip.
// crn_decomp.h is supplied explicitly by the build entry; its original license
// and implementation remain intact. No codec is reimplemented here.
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <vector>
#include "crn_decomp.h"
int wmain(int argc,wchar_t** argv){
 try{
  if(argc!=7)throw std::runtime_error("input output width height mipCount blockSize required");
  const auto width=std::stoul(argv[3]),height=std::stoul(argv[4]),mips=std::stoul(argv[5]),block=std::stoul(argv[6]);
  std::ifstream input(std::filesystem::path(argv[1]),std::ios::binary);
  std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(input)),{});
  if(!input.eof()&&input.fail())throw std::runtime_error("Input read failed");
  unitycrnd::crn_texture_info info;
  if(!unitycrnd::crnd_get_texture_info(bytes.data(),static_cast<uint32_t>(bytes.size()),&info))throw std::runtime_error("Invalid actual CRN header");
  if(info.m_width!=width||info.m_height!=height||info.m_levels!=mips||info.m_faces!=1||unitycrnd::crnd_get_bytes_per_dxt_block(info.m_format)!=block)throw std::runtime_error("Source texture metadata/CRN identity differs");
  auto ctx=unitycrnd::crnd_unpack_begin(bytes.data(),static_cast<uint32_t>(bytes.size()));
  if(!ctx)throw std::runtime_error("Original Crunch context failed");
  std::vector<uint8_t> all;
  for(uint32_t level=0;level<mips;++level){
   const auto w=std::max(1u,static_cast<uint32_t>(width)>>level),h=std::max(1u,static_cast<uint32_t>(height)>>level);
   const auto pitch=std::max(1u,(w+3)>>2)*block,size=pitch*std::max(1u,(h+3)>>2);
   std::vector<uint8_t> mip(size);void* face=mip.data();
   if(!unitycrnd::crnd_unpack_level(ctx,&face,size,pitch,level)){unitycrnd::crnd_unpack_end(ctx);throw std::runtime_error("Original Crunch mip failed");}
   all.insert(all.end(),mip.begin(),mip.end());
  }
  unitycrnd::crnd_unpack_end(ctx);
  if(std::filesystem::exists(argv[2]))throw std::runtime_error("Fresh mip output required");
  std::ofstream output(std::filesystem::path(argv[2]),std::ios::binary);output.write(reinterpret_cast<const char*>(all.data()),all.size());
  if(!output)throw std::runtime_error("Mip output failed");output.close();
  std::ifstream back(std::filesystem::path(argv[2]),std::ios::binary);std::vector<uint8_t> reopened((std::istreambuf_iterator<char>(back)),{});
  if(reopened!=all)throw std::runtime_error("Mip output byte readback differs");
  std::cout<<"UNITY_CRUNCH_ALL_MIPS "<<mips<<" "<<all.size()<<"\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
