"""Read-only pinned PE survey for phase-2 player/menu consumers. No process access."""
from pathlib import Path
import argparse, hashlib, json, re, struct
import pefile
from capstone import Cs, CS_ARCH_X86, CS_MODE_64

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--game',type=Path,required=True);ap.add_argument('--out',type=Path,required=True)
    a=ap.parse_args();raw=a.game.read_bytes();digest=hashlib.sha256(raw).hexdigest()
    if digest!='9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a':raise ValueError('Pinned game identity differs')
    pe=pefile.PE(data=raw,fast_load=False);base=pe.OPTIONAL_HEADER.ImageBase
    sections={s.Name.rstrip(b'\0').decode():s for s in reversed(pe.sections)};data=sections['.data'];rd=sections['.rdata'];text=sections['.text']
    db=data.get_data();rb=rd.get_data();tb=text.get_data();dis=Cs(CS_ARCH_X86,CS_MODE_64)
    a.out.mkdir(parents=True,exist_ok=True)
    def decode(rva,n):return [f'{i.address-base:08X} {i.mnemonic} {i.op_str}' for i in dis.disasm(pe.get_data(rva,n),base+rva)]
    classes=[]
    for m in re.finditer(rb'\.\?AV[^\x00]{1,180}\x00',db):
        name=m.group()[:-1].decode('ascii','replace')
        if not re.search(r'HeroSelect|Chara.*Select|Character.*Select|LevelUp|PlayerGameData|GameDataMan|Matching.*Dialog',name,re.I):continue
        td=data.VirtualAddress+m.start()-16;vts=[]
        needle=struct.pack('<I',td)
        for ref in re.finditer(re.escape(needle),rb):
            o=ref.start()-12
            if o<0 or o+24>len(rb):continue
            sig,off,cd,typ,chd,selfr=struct.unpack_from('<6I',rb,o)
            if sig!=1 or off!=0 or selfr!=rd.VirtualAddress+o:continue
            va=struct.pack('<Q',base+selfr)
            for vr in re.finditer(re.escape(va),rb):
                vt=rd.VirtualAddress+vr.start()+8;methods=[]
                for j in range(64):
                    f=struct.unpack('<Q',pe.get_data(vt+j*8,8))[0]-base
                    if not(text.VirtualAddress<=f<text.VirtualAddress+text.Misc_VirtualSize):break
                    methods.append(f)
                if methods:vts.append({'rva':vt,'methods':methods})
        classes.append({'name':name,'typeDescriptorRva':td,'vtables':vts})
    (a.out/'rtti.json').write_text(json.dumps({'game':str(a.game),'sha256':digest,'classes':classes},ensure_ascii=False,indent=2),encoding='utf-8')
    refs=[]
    for m in re.finditer(rb'\x48[\x8b\x8d][\x05\x0d\x15\x1d\x25\x2d\x35\x3d]',tb):
        o=m.start()
        if o+7>len(tb):continue
        rva=text.VirtualAddress+o;target=rva+7+struct.unpack_from('<i',tb,o+3)[0]
        if target==0x3c078d0:refs.append(rva)
    functions=[]
    for ent in getattr(pe,'DIRECTORY_ENTRY_EXCEPTION',[]):
        b,e=ent.struct.BeginAddress,ent.struct.EndAddress
        matched=[r for r in refs if b<=r<e]
        if matched:functions.append({'begin':b,'end':e,'references':matched})
    (a.out/'local-data-consumers.json').write_text(json.dumps(functions,indent=2),encoding='utf-8')
    with (a.out/'local-data-consumers.asm').open('w',encoding='utf-8') as f:
        for fn in functions:
            f.write(f'\n; FUNCTION {fn["begin"]:08X}..{fn["end"]:08X}\n')
            for ref in fn['references']:f.write('\n'.join(decode(ref,min(200,fn['end']-ref)))+'\n')
    with (a.out/'dialog-methods.asm').open('w',encoding='utf-8') as f:
        for c in classes:
            if not re.search(r'HeroSelect|Chara.*Select|Character.*Select|LevelUp',c['name'],re.I):continue
            for vt in c['vtables']:
                f.write('\n; '+c['name']+'\n')
                for idx,method in enumerate(vt['methods']):
                    fn=next((x for x in getattr(pe,'DIRECTORY_ENTRY_EXCEPTION',[]) if x.struct.BeginAddress==method),None)
                    n=min(fn.struct.EndAddress-method if fn else 128,1600)
                    f.write(f'; VT INDEX {idx} RVA {method:08X}\n'+'\n'.join(decode(method,n))+'\n')
    print(json.dumps({'status':'SURVEY','rttiClasses':len(classes),'dataConsumers':len(functions),'out':str(a.out),'gameLaunched':False,'networkUsed':False}))
if __name__=='__main__':main()
