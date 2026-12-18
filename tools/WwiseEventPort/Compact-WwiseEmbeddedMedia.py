"""Compact v135 DATA without changing any media identity or HIRC bytes.

Only identical embedded byte sequences share storage. DIDX IDs/order/lengths,
all media bytes and every non-DIDX/DATA chunk remain unchanged. This reduces
bank storage/allocation; successful playback still requires a runtime test.
"""
import argparse,hashlib,json,pathlib,struct,sys
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]/'EldenNR-ComponentReplay/adapters'))
import wwise_bank as w

def run(source,output,report):
 source,output,report=map(pathlib.Path,(source,output,report))
 if output.exists() or source.resolve()==output.resolve():raise ValueError('Use a new independent output file')
 raw=source.read_bytes();before=w.parse_bank(source);chunks=before.chunks
 if [c.tag for c in chunks].count(b'DIDX')!=1 or [c.tag for c in chunks].count(b'DATA')!=1:raise ValueError('Requires exactly one DIDX and DATA')
 header=chunks[0].payload
 if chunks[0].tag!=b'BKHD' or len(header)<20 or struct.unpack_from('<I',header)[0]!=135:raise ValueError('Only v135 banks supported')
 alignment=struct.unpack_from('<I',header,12)[0]
 if alignment!=16:raise ValueError('Unsupported embedded media alignment')
 didx=next(c.payload for c in chunks if c.tag==b'DIDX');entries=list(struct.iter_unpack('<III',didx))
 if len(entries)!=len(before.wem) or not entries:raise ValueError('Empty or duplicate media IDs')
 start=0
 for c in chunks:
  if c.tag==b'DATA':start+=8;break
  start+=8+len(c.payload)
 data=bytearray();index=bytearray();unique={};aliases=[]
 for i,old_offset,length in entries:
  media=before.wem[i];key=(len(media),hashlib.sha256(media).digest())
  if key in unique:
   offset,first_id=unique[key]
   if before.wem[first_id]!=media:raise ValueError('Digest collision')
   aliases.append({'id':i,'sameBytesAs':first_id,'length':length})
  else:
   data.extend(b'\0'*((-(start+len(data)))%alignment));offset=len(data)
   data.extend(media);unique[key]=(offset,i)
  index.extend(struct.pack('<III',i,offset,length))
 replacement={b'DIDX':bytes(index),b'DATA':bytes(data)}
 result=b''.join(c.tag+struct.pack('<I',len(replacement.get(c.tag,c.payload)))+replacement.get(c.tag,c.payload) for c in chunks)
 if len(result)>len(raw):raise ValueError('Compaction would enlarge the bank')
 after_chunks=w.parse_chunks(result)
 assert [c.tag for c in after_chunks]==[c.tag for c in chunks]
 assert [(c.tag,c.payload) for c in after_chunks if c.tag not in replacement]==[(c.tag,c.payload) for c in chunks if c.tag not in replacement]
 neworder,newmedia=w.parse_didx(bytes(index),bytes(data))
 assert neworder==before.didx_order and newmedia==before.wem
 assert all((start+o)%alignment==0 for _,o,_ in struct.iter_unpack('<III',index))
 output.parent.mkdir(parents=True,exist_ok=True);output.write_bytes(result)
 after=w.parse_bank(output)
 assert after.hirc==before.hirc and after.hirc_order==before.hirc_order and after.wem==before.wem and after.didx_order==before.didx_order
 assert source.read_bytes()==raw
 r={'status':'PASS','source':str(source),'output':str(output),'sourceSha256':w.sha256(raw),'sha256':w.sha256(result),'oldBankBytes':len(raw),'newBankBytes':len(result),'savedBytes':len(raw)-len(result),'oldDataBytes':len(before.data_payload),'newDataBytes':len(data),'mediaIds':len(entries),'uniqueStoredMedia':len(unique),'aliases':aliases,'allMediaBytesAndIdsPreserved':True,'allHircBytesAndOrderPreserved':True,'allOtherChunkBytesPreserved':True,'absoluteMediaAlignment':alignment,'sourceUnchanged':True,'gameplayVerified':False}
 report.parent.mkdir(parents=True,exist_ok=True);report.write_text(json.dumps(r,indent=2),'utf-8')
 print(json.dumps({k:v for k,v in r.items() if k!='aliases'}));return r

if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('source');p.add_argument('output');p.add_argument('report');a=p.parse_args();run(a.source,a.output,a.report)
