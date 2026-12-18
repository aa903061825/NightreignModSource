#!/usr/bin/env python3
"""Sort an embedded-media DIDX by uint32 ID without rewriting any other bytes."""
import argparse,pathlib,struct,json,hashlib
def run(source,output,report):
 source=pathlib.Path(source);output=pathlib.Path(output)
 if source.resolve()==output.resolve():raise ValueError('Use a separate output path')
 raw=source.read_bytes();parts=[];i=0;index=None
 while i<len(raw):
  if i+8>len(raw):raise ValueError('Truncated section header')
  tag,n=struct.unpack_from('<4sI',raw,i)
  if i+8+n>len(raw):raise ValueError('Truncated section payload')
  parts.append([tag,raw[i+8:i+8+n]])
  if tag==b'DIDX':
   if index is not None:raise ValueError('Multiple media indexes')
   index=len(parts)-1
  i+=8+n
 if index is None:raise ValueError('No embedded media index')
 data=next((v for k,v in parts if k==b'DATA'),None)
 blob=parts[index][1]
 if len(blob)%12:raise ValueError('Malformed DIDX size')
 entries=list(struct.iter_unpack('<III',blob));ids=[e[0] for e in entries]
 if len(set(ids))!=len(ids):raise ValueError('Duplicate media IDs')
 if data is None or any(o+n>len(data) for _,o,n in entries):raise ValueError('Out-of-range media')
 ordered=sorted(entries,key=lambda e:e[0]);parts[index][1]=b''.join(struct.pack('<III',*e) for e in ordered)
 result=b''.join(k+struct.pack('<I',len(v))+v for k,v in parts)
 output.parent.mkdir(parents=True,exist_ok=True);output.write_bytes(result)
 rb=output.read_bytes();assert rb==result and len(raw)==len(rb)
 offset=sum(8+len(v) for _,v in parts[:index])+8
 assert raw[:offset]==rb[:offset] and raw[offset+len(blob):]==rb[offset+len(blob):]
 actual=list(struct.iter_unpack('<III',rb[offset:offset+len(blob)]));assert actual==ordered and sorted(entries)==actual
 r={'status':'PASS','source':str(source),'output':str(output),'mediaCount':len(ids),'wasSorted':ids==sorted(ids),'nowSorted':True,'indexEntriesPreserved':True,'allNonIndexBytesPreserved':True,'sourceSha256':hashlib.sha256(raw).hexdigest(),'sha256':hashlib.sha256(rb).hexdigest(),'gameplayVerified':False}
 pathlib.Path(report).write_text(json.dumps(r,indent=2),encoding='utf-8');print(json.dumps(r))
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('source');p.add_argument('output');p.add_argument('report');a=p.parse_args();run(a.source,a.output,a.report)
