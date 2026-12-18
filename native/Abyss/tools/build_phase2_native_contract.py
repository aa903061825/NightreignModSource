"""Generate read-only player-level and character-dialog contracts from the pinned game."""
from pathlib import Path
import argparse,hashlib,json,struct
import pefile
from capstone import Cs,CS_ARCH_X86,CS_MODE_64
from prepare_inputs import layout
from local_inputs import DEFS
from phase2_common import read_json,save_json,sha256

def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--phase',type=Path,required=True);p.add_argument('--game',type=Path,required=True);a=p.parse_args()
 source=read_json(a.phase/'native-survey/rtti.json');assert sha256(a.game)==source['sha256']=='9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a'
 raw=read_json(a.phase/'raw-base/manifest.json');schema=DEFS/'CharaInitParam.xml';field=layout(schema,int(raw['regulationVersion']))['fields']['soulLv'];assert field['offset']==0xb4 and field['type']=='u16'
 pe=pefile.PE(str(a.game),fast_load=True);base=pe.OPTIONAL_HEADER.ImageBase;dis=Cs(CS_ARCH_X86,CS_MODE_64)
 def cls(name):
  entries=[x for x in source['classes'] if x['name']==name];assert len(entries)==1 and len(entries[0]['vtables'])==1;return entries[0]['vtables'][0]
 player=cls('.?AVPlayerGameData@CS@@');hero=cls('.?AVHeroSelectDialog@CS@@');assert player['rva']==0x2be6e28
 spans=[(0x20106b,'488b055e68a003488b5808','Core local GameDataMan -> PlayerGameData at +8'),(0x20112e,'0fbf90b4000000','CharaInitParam.soulLv source, physical offset 0xb4'),(0x201139,'488bcbe8df8c00008b4368','Native level initialization passes the value to the setter and reads +0x68'),(0x209e20,'40534883ec40895168448bc2488d542420488bd9','Native level setter writes int32 at PlayerGameData +0x68')]
 guards=[]
 for rva,hexbytes,why in spans:
  actual=pe.get_data(rva,len(bytes.fromhex(hexbytes)));assert actual.hex()==hexbytes,(hex(rva),actual.hex())
  guards.append(dict(rva=rva,bytes=actual.hex(),meaning=why,instructions=[f'{i.address-base:08X} {i.mnemonic} {i.op_str}' for i in dis.disasm(actual,base+rva)]))
 heroUpdate=hero['methods'][2];heroBytes=pe.get_data(heroUpdate,16)
 guards.append(dict(rva=heroUpdate,bytes=heroBytes.hex(),meaning='HeroSelectDialog vtable[2] original callback identity',instructions=[f'{i.address-base:08X} {i.mnemonic} {i.op_str}' for i in dis.disasm(heroBytes,base+heroUpdate)]))
 data=dict(status='PASS_STATIC_NATIVE_CONTRACT',gameSha256=source['sha256'],schemaSha256=sha256(schema),gameTimestamp=pe.FILE_HEADER.TimeDateStamp,gameImageSize=pe.OPTIONAL_HEADER.SizeOfImage,managerRva=0x3c078d0,managerDataOffset=8,playerDataVtableRva=player['rva'],levelOffset=0x68,slotOffset=8,heroVtableRva=hero['rva'],heroUpdateRva=heroUpdate,heroUpdateIndex=2,guards=guards,gameLaunched=False,networkUsed=False)
 header=['// Generated from actual local PE + CharaInitParam schema. No native calls/writes.','#pragma once','#include <array>','#include <cstdint>','namespace abyss_native_contract {']
 for key in ('gameTimestamp','gameImageSize','managerRva','managerDataOffset','playerDataVtableRva','levelOffset','slotOffset','heroVtableRva','heroUpdateRva','heroUpdateIndex'):header.append(f'inline constexpr std::uint32_t {key}={data[key]}u;')
 header+=['struct Signature {std::uint32_t rva,size;std::array<unsigned char,64> bytes;};','inline constexpr Signature signatures[]={']
 for g in guards:header.append('{'+str(g['rva'])+'u,'+str(len(bytes.fromhex(g['bytes'])))+'u,{'+','.join('0x'+g['bytes'][i:i+2] for i in range(0,len(g['bytes']),2))+'}},')
 header+=['};','}'];target=Path(__file__).resolve().parents[1]/'src/gen/nr/phase2_native_contract.h';target.write_text('\n'.join(header)+'\n',encoding='utf-8');data['headerSha256']=sha256(target);save_json(a.phase/'native-contract.json',data)
 (a.phase/'level-reader.md').write_text('# 本机等级读取\n\n状态：静态原生链与只读夹具可验证，未启动游戏。\n\n使用已冻结 Core 的 LocalData 链：GameDataMan 全局 RVA 0x3C078D0 -> +8 的 PlayerGameData，读取其 +0x68 的 s32 等级。PlayerGameData 主虚表 RVA 0x2BE6E28，身份槽 +8 仅允许 0..6（0 按 Core 规则归一为本机槽 1）。没有读取房主、其他角色或共享进度旗标。\n\n证据：CharaInitParam.xml 的 soulLv 是偏移 0xB4 的 u16；本机初始化 0x20112E 读取该值，0x20113C 调用 0x209E20；该函数 0x209E26 写入 [rcx+0x68]，调用方 0x201141 回读 [rbx+0x68]。完整字节、文件哈希与反汇编见 native-contract.json。\n\n运行时只做有界内存读取；PE 时间戳/映像大小、原始指令签名、玩家虚表、槽位和 1..999 等级范围全部通过后才接受。双读管理器/数据指针/虚表/槽位/等级，任何变化返回未知，升级奖励不据此计数。未知读数不清除已知最高等级；新远征重置基线，跨级按实际增量补发，每次最多入队 8 个。\n\n等级变化与游戏内个人球落地仍待实测，入队成功不等于领取成功。\n',encoding='utf-8')
 print(json.dumps({'status':data['status'],'levelOffset':data['levelOffset'],'heroVtableRva':hero['rva'],'heroUpdateRva':heroUpdate,'header':str(target),'gameLaunched':False}))
if __name__=='__main__':main()
