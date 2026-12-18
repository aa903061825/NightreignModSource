#!/usr/bin/env python3
"""Repair explicitly selected embedded Wwise Sound codec/size contracts.

The byte-identical media is authoritative. Only supported, self-consistent PCM16
RIFF payloads and native Wwise Vorbis headers are accepted. Source JSON is hash
locked and selected original HIRC objects must survive a binary roundtrip before
any changes are applied. Other HIRC objects and every non-HIRC chunk are retained.
Optional ordering is confined to an explicit private node set. No runtime IDs are
allocated, no source waveform is transcoded, and no in-game audibility is claimed.
"""
from __future__ import annotations
import argparse,array,copy,hashlib,json,math,pathlib,shutil,struct,subprocess,sys,wave
T=pathlib.Path(__file__).resolve().parent
sys.path.insert(0,str(T.parent/'EldenNR-ComponentReplay'))
from adapters.wwise_bank import parse_bank,serialize_bank,build_hirc_payload
from wwise_node_delta import index_nodes
from wwise_runtime_graph import body,inspect_graph,order_nodes

def read(p):return json.loads(pathlib.Path(p).read_text(encoding='utf-8-sig'))
def sha(p):return hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest()
def save(p,d):pathlib.Path(p).parent.mkdir(parents=True,exist_ok=True);pathlib.Path(p).write_text(json.dumps(d,ensure_ascii=False,indent=2),encoding='utf-8')
def run(args,log):
 with pathlib.Path(log).open('w',encoding='utf-8') as f:
  q=subprocess.run([str(a) for a in args],stdout=f,stderr=subprocess.STDOUT,timeout=300)
 if q.returncode:raise ValueError('Codec tool failed; see '+str(log))

def media_contract(data:bytes,wav_path=None):
 if len(data)<44 or data[:4]!=b'RIFF' or data[8:12]!=b'WAVE' or struct.unpack_from('<I',data,4)[0]+8!=len(data):raise ValueError('Invalid exact RIFF/WAVE extent')
 chunks={};p=12
 while p<len(data):
  if p+8>len(data):raise ValueError('Truncated RIFF chunk')
  tag=data[p:p+4];size=struct.unpack_from('<I',data,p+4)[0];p+=8
  if p+size>len(data) or tag in chunks:raise ValueError('Invalid or duplicate RIFF chunk')
  chunks[tag]=data[p:p+size];p+=size+(size&1)
 if p not in [len(data),len(data)+1] or b'fmt ' not in chunks or b'data' not in chunks:raise ValueError('Missing RIFF audio payload')
 fmt=chunks[b'fmt '];audio=chunks[b'data'];tag,ch,rate,byte_rate,align,bits=struct.unpack_from('<HHIIHH',fmt)
 result={'formatTag':tag,'channels':ch,'sampleRate':rate,'mediaBytes':len(data),'encodedAudioBytes':len(audio),'mediaSha256':hashlib.sha256(data).hexdigest()}
 if not audio or not 1<=ch<=8 or not 8000<=rate<=192000:raise ValueError('Invalid channel/rate/audio extent')
 if tag in (1,0xfffe) and bits==16 and align==ch*2 and byte_rate==rate*align and len(audio)%align==0:
  # Wwise PCM uses its six-byte extensible tail, not the Windows 22-byte GUID.
  if tag==0xfffe and not ((len(fmt)==24 and struct.unpack_from('<H',fmt,16)[0]==6) or (len(fmt)>=40 and struct.unpack_from('<H',fmt,16)[0]>=22 and fmt[24:40]==bytes.fromhex('0100000000001000800000aa00389b71'))):raise ValueError('Unrecognized extensible PCM contract')
  samples=array.array('h');samples.frombytes(audio)
  if sys.byteorder!='little':samples.byteswap()
  peak=max(abs(v) for v in samples);rms=math.sqrt(sum(v*v for v in samples)/len(samples));frames=len(audio)//align
  if not peak:raise ValueError('All-zero selected PCM waveform')
  result.update(plugin='PCM',decoded=True,decodedFrames=frames,durationSeconds=frames/rate,peak=peak,rms=rms,decodedPcmSha256=hashlib.sha256(audio).hexdigest())
  if wav_path is not None:
   with wave.open(str(wav_path),'wb') as f:f.setnchannels(ch);f.setsampwidth(2);f.setframerate(rate);f.writeframes(audio)
   with wave.open(str(wav_path),'rb') as f:
    if f.readframes(f.getnframes())!=audio:raise ValueError('PCM preview readback mismatch')
  return result
 if tag==0xffff and bits==0:
  result.update(plugin='VORBIS',decoded=False,validation='NATIVE_WWISE_VORBIS_RIFF_FORMAT_AND_BYTE_EXTENT_ONLY');return result
 raise ValueError('Unsupported or inconsistent media codec: '+str(result))

def main():
 a=argparse.ArgumentParser();a.add_argument('--config',required=True);a.add_argument('--output',required=True);a.add_argument('--report',required=True);args=a.parse_args();c=read(args.config)
 inp=pathlib.Path(c['input']);decoded=pathlib.Path(c['decodedJson']);out=pathlib.Path(args.output);work=pathlib.Path(c['work']);codec=pathlib.Path(c['codecTool'])
 if out.exists() or work.exists():raise ValueError('Output and work must be new')
 if sha(inp)!=c['inputSha256'] or sha(decoded)!=c['decodedSha256']:raise ValueError('Changed hash-locked input')
 doc=read(decoded);idx=index_nodes(doc);b=parse_bank(inp);ids=list(map(int,c['selectedSoundIds']));mutable=set(map(int,c.get('privateOrderingIds',ids)))
 if len(ids)!=len(set(ids)) or not set(ids)<=mutable or not mutable<=set(b.hirc):raise ValueError('Invalid selected/private ID set')
 for i in ids:
  if i not in idx or body(idx[i])[0]!='Sound':raise ValueError('Selected identity is not a Sound')
 work.mkdir(parents=True);original={i:copy.deepcopy(idx[i]) for i in ids};updated=copy.deepcopy(original);evidence=[];media={}
 for i in ids:
  kind,v=body(updated[i]);source=v['bank_source_data'];info=source['media_information']
  if source['source_type']!='Embedded':raise ValueError('Streamed/prefetch sources are not supported')
  mid=int(info['source_id'])
  if mid not in b.wem:raise ValueError('Missing embedded media '+str(mid))
  media[mid]=b.wem[mid];e=media_contract(media[mid],work/(str(mid)+'.wav'));e.update(soundId=i,sourceId=mid,beforePlugin=source['plugin'],beforeInMemorySize=info['in_memory_media_size'])
  if e['plugin']!='PCM':raise ValueError('Only proven PCM payloads may change metadata in this repair')
  source['plugin']=e['plugin'];info['in_memory_media_size']=len(media[mid]);evidence.append(e)
 header=copy.deepcopy(next(s for s in doc['sections'] if 'BKHD' in s['body']))
 for label,nodes in [('before',original),('after',updated)]:
  d=work/label;d.mkdir();save(d/'soundbank.json',{'sections':[header,{'magic':[72,73,82,67],'size':0,'body':{'HIRC':{'object_count':len(ids),'objects':[nodes[i] for i in ids]}}}]})
  for mid,data in media.items():(d/(str(mid)+'.wem')).write_bytes(data)
  run([codec,d],work/(label+'-encode.log'))
 before=parse_bank(work/'before.created.bnk');after=parse_bank(work/'after.created.bnk')
 if set(before.hirc)!=set(ids) or set(after.hirc)!=set(ids):raise ValueError('Unexpected roundtrip node closure')
 if any(before.hirc[i].raw!=b.hirc[i].raw for i in ids):raise ValueError('Original selected JSON does not match exact binary input')
 combined=dict(idx);combined.update(updated);g=inspect_graph(combined,mutable,c.get('consumers',[]))
 if g['errors']:raise ValueError('Invalid selected runtime graph: '+str(g['errors']))
 # Preserve every non-private node's order and position relative to its peers.
 private_old=[i for i in b.hirc_order if i in mutable];private_new=iter(order_nodes(private_old,g['dependencies']));order=[next(private_new) if i in mutable else i for i in b.hirc_order];positions={i:k for k,i in enumerate(order)}
 if any(positions[x]>=positions[y] for x,y in g['dependencies']):raise ValueError('Ordering would require an undeclared external node move')
 nodes=dict(b.hirc);nodes.update(after.hirc);out.parent.mkdir(parents=True,exist_ok=True);out.write_bytes(serialize_bank(b,build_hirc_payload(order,nodes),next(s.payload for s in b.chunks if s.tag==b'DIDX'),b.data_payload))
 rb=parse_bank(out)
 if set(rb.hirc)!=set(b.hirc) or rb.wem!=b.wem:raise ValueError('Node/media identity changed')
 if any(rb.hirc[i].raw!=n.raw for i,n in b.hirc.items() if i not in ids):raise ValueError('Unselected HIRC bytes changed')
 if [(x.tag,x.payload) for x in rb.chunks if x.tag!=b'HIRC']!=[(x.tag,x.payload) for x in b.chunks if x.tag!=b'HIRC']:raise ValueError('Non-HIRC chunk changed')
 if sha(inp)!=c['inputSha256'] or sha(decoded)!=c['decodedSha256']:raise ValueError('Protected input changed')
 save(args.report,{'schema':'EldenNR.WwiseEmbeddedSoundContract.v1','status':'PASS','input':str(inp),'inputSha256':sha(inp),'output':str(out),'outputSha256':sha(out),'selectedSoundIds':ids,'waveforms':evidence,'allMediaBytesUnchanged':True,'allUnselectedHircBytesUnchanged':True,'allNonHircChunksUnchanged':True,'orderingPrivateIdCount':len(mutable),'orderingChanged':order!=b.hirc_order,'orderingViolations':0,'roundtripSourceIdentityVerified':True,'gameplayVerified':False})
 print('PASS selected PCM Sounds='+str(len(ids))+' all media/raw native objects preserved')
if __name__=='__main__':main()
