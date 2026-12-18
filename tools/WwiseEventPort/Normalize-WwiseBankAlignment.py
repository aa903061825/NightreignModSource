#!/usr/bin/env python3
"""Repair v135 Wwise absolute media alignment using only BKHD zero padding.

All media offsets must already share a residue modulo the declared alignment.
No HIRC, DIDX, DATA, media bytes, or other section payload is rewritten.
"""
import argparse,hashlib,json,pathlib,struct,sys
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]/'EldenNR-ComponentReplay/adapters'))
import wwise_bank as w

def inspect(raw):
 chunks=w.parse_chunks(raw)
 if len([c for c in chunks if c.tag==b'BKHD'])!=1 or chunks[0].tag!=b'BKHD':raise ValueError('Requires one leading BKHD')
 if len([c for c in chunks if c.tag==b'DIDX'])!=1 or len([c for c in chunks if c.tag==b'DATA'])!=1:raise ValueError('Requires one DIDX and DATA')
 header=chunks[0].payload
 if len(header)<20 or struct.unpack_from('<I',header)[0]!=135:raise ValueError('Only typed v135 BKHD layout is supported')
 alignment=struct.unpack_from('<I',header,12)[0]
 if alignment!=16 or any(header[20:]):raise ValueError('Requires native alignment 16 and zero header padding')
 offset=0;data_start=None
 for c in chunks:
  if c.tag==b'DATA':data_start=offset+8;data=c.payload
  offset+=8+len(c.payload)
 blob=next(c.payload for c in chunks if c.tag==b'DIDX')
 if len(blob)%12:raise ValueError('Malformed media index')
 entries=list(struct.iter_unpack('<III',blob))
 if not entries or len({e[0] for e in entries})!=len(entries):raise ValueError('Empty or duplicate media index')
 if any(o+n>len(data) for _,o,n in entries):raise ValueError('Media exceeds DATA')
 residues={(data_start+o)%alignment for _,o,n in entries}
 if len(residues)!=1:raise ValueError('Mixed alignment needs explicit media-layout repair; header padding cannot repair it')
 return chunks,data_start,alignment,residues.pop(),len(entries)

def run(source,output,report):
 source,output,report=map(pathlib.Path,(source,output,report))
 if source.resolve()==output.resolve():raise ValueError('Use a separate output')
 raw=source.read_bytes();chunks,start,alignment,residue,count=inspect(raw);pad=(-residue)%alignment
 payloads=[(c.tag,c.payload) for c in chunks]
 chunks[0]=w.Chunk(b'BKHD',chunks[0].payload+b'\0'*pad)
 result=b''.join(c.tag+struct.pack('<I',len(c.payload))+c.payload for c in chunks)
 # Validate the complete candidate in memory before committing it.
 check,new_start,_,new_residue,new_count=inspect(result)
 assert new_residue==0 and new_count==count
 assert [(c.tag,c.payload) for c in check[1:]]==payloads[1:]
 assert check[0].payload[:len(payloads[0][1])]==payloads[0][1]
 output.parent.mkdir(parents=True,exist_ok=True);output.write_bytes(result)
 assert output.read_bytes()==result and source.read_bytes()==raw
 # Fresh binary parse proves node/media identities and full chunk traversal.
 before,after=w.parse_bank(source),w.parse_bank(output)
 assert before.hirc==after.hirc and before.wem==after.wem and before.didx_order==after.didx_order
 r={'status':'PASS','source':str(source),'output':str(output),'sourceSha256':hashlib.sha256(raw).hexdigest(),'sha256':hashlib.sha256(result).hexdigest(),'alignment':alignment,'mediaCount':count,'oldDataStart':start,'newDataStart':new_start,'addedHeaderZeroBytes':pad,'oldUnalignedMediaCount':count if residue else 0,'newUnalignedMediaCount':0,'allNonHeaderChunksByteIdentical':True,'allHircNodesAndMediaByteIdentical':True,'gameplayVerified':False}
 report.parent.mkdir(parents=True,exist_ok=True);report.write_text(json.dumps(r,indent=2),encoding='utf-8');print(json.dumps(r));return r

if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('source');p.add_argument('output');p.add_argument('report');a=p.parse_args();run(a.source,a.output,a.report)
