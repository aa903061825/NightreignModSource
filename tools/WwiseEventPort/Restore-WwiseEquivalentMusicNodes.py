"""Restore native MusicSwitchContainer serialization only when typed semantics match.

Ignores only first_child_index storage positions when comparing decoded trees.
All nonselected HIRC objects and every other chunk remain byte-identical.
This is an explicit encoding diagnostic, not proof of in-game audibility.
"""
from pathlib import Path
import argparse,hashlib,json,shutil,struct,subprocess,sys
ROOT=Path(__file__).resolve().parent
sys.path.insert(0,str(ROOT.parent/'EldenNR-ComponentReplay/adapters'))
import wwise_bank as w
def canon(v):
 if isinstance(v,dict):return {k:canon(x) for k,x in v.items() if k!='first_child_index'}
 if isinstance(v,list):return [canon(x) for x in v]
 return v
def decode(p):
 subprocess.run([str(ROOT/'bin/bnk2json.exe'),str(p)],check=True,stdout=subprocess.DEVNULL)
 j=json.loads((p.with_suffix('')/'soundbank.json').read_text('utf-8'))
 def oid(value):
  if 'Hash' in value:return int(value['Hash'])
  h=2166136261
  for b in value['String'].lower().encode('utf-8'):h=((h*16777619)&0xffffffff)^b
  return h
 return {oid(o['id']):o for s in j['sections'] if 'HIRC' in s['body'] for o in s['body']['HIRC']['objects']}
def run(target,native,output,work):
 target,native,output,work=map(Path,(target,native,output,work))
 if output.exists() or work.exists() or output.resolve() in [target.resolve(),native.resolve()]:raise ValueError('Use new isolated output and work paths')
 work.mkdir(parents=True)
 for p,name in [(target,'target'),(native,'native')]:shutil.copy2(p,work/(name+'.bnk'))
 current=w.parse_bank(target);original=w.parse_bank(native)
 ct=decode(work/'target.bnk');nt=decode(work/'native.bnk')
 assert set(ct)==set(current.hirc) and set(nt)==set(original.hirc)
 before=target.read_bytes();source=native.read_bytes();changes=[];skipped=[];objects=dict(current.hirc)
 for id,node in current.hirc.items():
  if node.object_type!=12 or id not in original.hirc or node.raw==original.hirc[id].raw:continue
  if original.hirc[id].object_type!=12 or canon(ct[id])!=canon(nt[id]):
   skipped.append(id);continue
  # Only representation changes are authorized; length must also match.
  if len(node.raw)!=len(original.hirc[id].raw):raise ValueError(f'Equivalent node {id} differs in binary size')
  changes.append({'id':id,'beforeSha256':w.sha256(node.raw),'afterSha256':w.sha256(original.hirc[id].raw)})
  objects[id]=original.hirc[id]
 if not changes:raise ValueError('No equivalent music nodes require restoration')
 chunks=w.parse_chunks(before);oldh=next(c for c in chunks if c.tag==b'HIRC')
 assert oldh.payload==w.build_hirc_payload(current.hirc_order,current.hirc)
 newh=w.build_hirc_payload(current.hirc_order,objects)
 data=b''.join(c.tag+struct.pack('<I',len(newh if c.tag==b'HIRC' else c.payload))+(newh if c.tag==b'HIRC' else c.payload) for c in chunks)
 output.parent.mkdir(parents=True,exist_ok=True);output.write_bytes(data)
 after=w.parse_bank(output);assert after.hirc_order==current.hirc_order and after.wem==current.wem
 assert [(c.tag,c.payload) for c in after.chunks if c.tag!=b'HIRC']==[(c.tag,c.payload) for c in current.chunks if c.tag!=b'HIRC']
 assert after.hirc==objects and len(data)==len(before)
 assert target.read_bytes()==before and native.read_bytes()==source
 shutil.copy2(output,work/'output.bnk');ot=decode(work/'output.bnk');assert canon(ot)==canon(ct)
 report={'status':'PASS','target':str(target),'native':str(native),'output':str(output),'sourceSha256':w.sha256(before),'sha256':w.sha256(data),'restoredNodes':changes,'preservedChangedMusicNodes':skipped,'typedSemanticsPreserved':True,'allOtherHircBytesPreserved':True,'allOtherChunksPreserved':True,'gameplayVerified':False}
 (work/'report.json').write_text(json.dumps(report,indent=2),'utf-8');print(json.dumps(report));return report
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('--target',required=True);p.add_argument('--native',required=True);p.add_argument('--output',required=True);p.add_argument('--work',required=True);a=p.parse_args();run(a.target,a.native,a.output,a.work)
