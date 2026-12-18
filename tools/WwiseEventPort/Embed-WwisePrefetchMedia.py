"""Promote explicitly selected v135 Vorbis prefetch tracks to embedded media.

Uses the maintained typed codec and bank writer. Only declared consumer sources
and media change; waveform, playlist, parent, bus and playback controls remain.
"""
from __future__ import annotations
import argparse
import copy
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys

TOOL = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOL.parent / 'EldenNR-ComponentReplay'))
from adapters.wwise_bank import (parse_bank, parse_hirc, build_hirc_payload,
                                build_didx_and_data, serialize_bank)
from wwise_runtime_graph import body

def digest(data): return hashlib.sha256(data).hexdigest()
def read(path): return json.loads(Path(path).read_text(encoding='utf-8-sig'))
def save(path, value): Path(path).write_text(json.dumps(value, indent=2)+'\n', encoding='utf-8')
def canon(value):
    if isinstance(value, dict):
        return {k:canon(v) for k,v in value.items() if k not in ('size','first_child_index')}
    if isinstance(value, list): return [canon(v) for v in value]
    return value

def compose(config, output, report):
    c=read(config)
    target,output,report,work=map(Path,(c['input'],output,report,c['work']))
    codec=Path(c['codec'])
    if output.exists() or report.exists() or work.exists():
        raise ValueError('Output, report and codec work must be new')
    original=target.read_bytes()
    if digest(original)!=c['inputSha256']: raise ValueError('Target preimage changed')
    bank=parse_bank(target)
    consumers=c['consumers']
    if not consumers or len(consumers)!=len(set(consumers)):
        raise ValueError('Consumers must be nonempty and unique')
    full={}
    for record in c['media']:
        mid=int(record['id']); data=Path(record['path']).read_bytes()
        if mid in full or mid not in bank.wem: raise ValueError('Duplicate or absent prefetch media')
        if digest(data)!=record['sha256']: raise ValueError('Full media preimage changed')
        if len(data)<=len(bank.wem[mid]) or not data.startswith(bank.wem[mid]):
            raise ValueError('Full stream must extend the exact bank prefetch bytes')
        if data[:4]!=b'RIFF' or data[8:12]!=b'WAVE' or struct.unpack_from('<I',data,4)[0]+8!=len(data):
            raise ValueError('Full stream must be a complete RIFF WAVE')
        full[mid]=data
    if not full: raise ValueError('No declared media')
    before_hirc={i:n.raw for i,n in bank.hirc.items()}
    before_media=dict(bank.wem)
    work.mkdir(parents=True)
    def codec_run(command, src, dst):
        r=subprocess.run([str(codec),command,str(src.resolve()),str(dst.resolve())],
                         capture_output=True,text=True,timeout=60)
        if r.returncode: raise ValueError(r.stdout+r.stderr)
    modified={}; used=set(); proof=[]
    for cid in consumers:
        if cid not in bank.hirc: raise ValueError('Missing consumer')
        rawfile=work/(str(cid)+'-before.hirc'); rawfile.write_bytes(bank.hirc[cid].raw)
        decoded=rawfile.with_suffix('.json'); codec_run('decode-node',rawfile,decoded)
        node=read(decoded); expected=copy.deepcopy(node); kind,value=body(node)
        if kind not in ('Sound','MusicTrack'): raise ValueError('Only Sound/MusicTrack sources supported')
        sources=[value['bank_source_data']] if kind=='Sound' else value['sources']
        count=0
        for source in sources:
            info=source['media_information']; mid=info['source_id']
            if mid not in full: continue
            if source['source_type']!='PrefetchStreaming' or source['plugin']!='VORBIS':
                raise ValueError('Selected source must be prefetch Vorbis')
            if info['in_memory_media_size']!=len(before_media[mid]):
                raise ValueError('Prefetch source size does not match bank media')
            source['source_type']='Embedded'; info['in_memory_media_size']=len(full[mid])
            used.add(mid); count+=1
        if not count: raise ValueError('Declared consumer does not use declared media')
        typed=work/(str(cid)+'.json'); encoded=work/(str(cid)+'.hirc')
        save(typed,node); codec_run('encode-node',typed,encoded)
        reread=work/(str(cid)+'-readback.json'); codec_run('decode-node',encoded,reread)
        if canon(read(reread))!=canon(node): raise ValueError('Typed consumer readback differs')
        # Restore precisely the two adapted source fields and prove every other
        # field including cues, loops, track trim and parent is unchanged.
        inverse=copy.deepcopy(node); _,iv=body(inverse); _,bv=body(expected)
        left=[iv['bank_source_data']] if kind=='Sound' else iv['sources']
        right=[bv['bank_source_data']] if kind=='Sound' else bv['sources']
        for a,b in zip(left,right):
            a['source_type']=b['source_type']
            a['media_information']['in_memory_media_size']=b['media_information']['in_memory_media_size']
        if canon(inverse)!=canon(expected): raise ValueError('Unselected typed fields changed')
        modified[cid]=encoded.read_bytes()
        proof.append(dict(id=cid,kind=kind,changedSources=count,allOtherFieldsExact=True,
                          payload=str(encoded.resolve()),sha256=digest(modified[cid])))
    if used!=set(full): raise ValueError('Declared media not fully consumed')
    for cid,raw in modified.items(): bank.hirc[cid]=parse_hirc(struct.pack('<I',1)+raw)[1][cid]
    bank.wem.update(full)
    retained_order=[i for i in bank.didx_order if i not in full]
    retained_media={i:d for i,d in before_media.items() if i not in full}
    didx,data=build_didx_and_data(bank.didx_order,bank.wem,bank.data_payload,retained_order,retained_media)
    result=serialize_bank(bank,build_hirc_payload(bank.hirc_order,bank.hirc),didx,data)
    output.parent.mkdir(parents=True,exist_ok=True); output.write_bytes(result)
    after=parse_bank(output)
    if set(after.hirc)!=set(before_hirc) or after.hirc_order!=bank.hirc_order:
        raise ValueError('Node identities/order changed')
    if any(after.hirc[i].raw!=raw for i,raw in before_hirc.items() if i not in modified):
        raise ValueError('Unselected node changed')
    if any(after.wem[i]!=(full[i] if i in full else data) for i,data in before_media.items()):
        raise ValueError('Media readback differs')
    before_chunks=[(x.tag,x.payload) for x in parse_bank(target).chunks if x.tag not in (b'HIRC',b'DIDX',b'DATA')]
    if [(x.tag,x.payload) for x in after.chunks if x.tag not in (b'HIRC',b'DIDX',b'DATA')]!=before_chunks:
        raise ValueError('Unselected bank metadata changed')
    if target.read_bytes()!=original: raise ValueError('Source bank changed')
    r=dict(status='PASS_SCOPED_EMBEDDED_MEDIA',input=str(target.resolve()),inputSha256=digest(original),
           output=str(output.resolve()),sha256=digest(result),consumers=proof,
           media=[dict(id=i,beforeBytes=len(before_media[i]),afterBytes=len(d),waveformSha256=digest(d)) for i,d in full.items()],
           unselectedNodesMediaMetadataAndOrderExact=True,gameplayVerified=False)
    report.parent.mkdir(parents=True,exist_ok=True); save(report,r)
    print(f'PASS: {len(modified)} typed consumers, {len(full)} complete embedded Vorbis waveforms')
    return r

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--config',required=True);p.add_argument('--output',required=True);p.add_argument('--report',required=True)
    a=p.parse_args();compose(a.config,a.output,a.report)
