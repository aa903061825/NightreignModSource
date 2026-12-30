import hashlib, sys, json, subprocess
from pathlib import Path
P = Path(__file__).resolve().parents[4]
W = Path(__file__).resolve().parent
REG = P / 'tools/deps/HavokTypeRegistry20180100_Nightreign.xml'
sha=lambda p:hashlib.sha256(Path(p).read_bytes()).hexdigest()
load=lambda p:json.loads(Path(p).read_text("utf-8-sig"))
def write(f,v):
 f=Path(f);f.parent.mkdir(parents=True,exist_ok=True);f.write_text(json.dumps(v,ensure_ascii=False,indent=1)+'\n',encoding='utf-8')
def run(*args,log=None):
 p=subprocess.run(list(map(str,args)),stdout=subprocess.PIPE,stderr=subprocess.STDOUT,encoding='utf-8',errors='replace',cwd=W)
 if log:Path(log).write_text(p.stdout,encoding='utf-8')
 if p.returncode:raise RuntimeError((str(args[0]),p.returncode,p.stdout[-2200:]))
 return p.stdout

# The private TAE range belongs to one existing group. Match the whole first-stage CMSG family.
def plans():
 yield 801000,'SmashAttackStart_CMSG',904,541000,0,'a904_541000_hkx_AutoSet_03','a904_541000'
 yield 801001,'SmashAttackStart_CMSG_RaiderCrucibleStomp_ExactRoute_1',729,541000,0,'a729_541000_hkx_RaiderCrucibleStomp_ExactRoute','a904_541000'
 for hand,stage,offset,b in [('Right',30500,13,801002),('Both',32500,16,801007)]:
  for j,(suffix,step) in enumerate([('Start',0),('SubStart',1),('End',5),('UpStart',20),('UpEnd',25)]):
   source=stage+step
   yield b+j,'Attack'+hand+'Heavy1'+suffix+'_CMSG',888,source,offset,f'a888_{source:06}_hkx'+(('00' if hand=='Right' else '01') if step==25 else ('_AutoSet_01' if source==30520 else '_AutoSet_00')),f'a274_{source:06}'
def inputs(out):
 return {'names':out/'source/names.txt'}
def dump(source,output):
 t=P/'tools/TaeEventDump'
 run(t/'bin/Release/net8.0/TaeEventDump.exe','--json',source,output,'--template',P/'tools/deps/TAE.Template.ERNR.xml')
 doc=load(output)['documents'][0];output.unlink()
 return {a['id']:a for a in doc['animations']}
