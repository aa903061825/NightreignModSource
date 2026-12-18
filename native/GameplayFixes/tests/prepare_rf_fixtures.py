from pathlib import Path
import hashlib,json,sys,pefile
directory=Path(sys.argv[2]).resolve()
out=Path(sys.argv[1]);out.mkdir(parents=True,exist_ok=True)
records=[]
fixtures=[('public','c9906d76'),('source','9e268ae9'),('new-reconnect','3d1e3219df69f555b1a046b4e946e2b77a3565bfdea1ac2936d14ef7237633ab')]
fixtures.append(('current-new-reconnect','4835f0587e20a6e4fd9d42b188de892ae4c2fa593e6f6f3e33c3e121db534a87'))
for name,prefix in fixtures:
    p=directory/name/'RevenantFix.dll'
    raw=p.read_bytes();sha=hashlib.sha256(raw).hexdigest()
    if not sha.startswith(prefix):raise RuntimeError('RF fixture identity changed')
    pe=pefile.PE(data=raw);text=next(s for s in pe.sections if s.Name.rstrip(b'\0')==b'.text')
    relocations=[{'rva':e.rva,'type':e.type} for block in getattr(pe,'DIRECTORY_ENTRY_BASERELOC',[]) for e in block.entries if e.type and text.VirtualAddress<=e.rva<text.VirtualAddress+text.SizeOfRawData]
    if relocations:raise RuntimeError('Loaded text needs relocation normalization; refusing changed contract')
    records.append({'fixture':name,'path':str(p),'fileSha256':sha,'timestamp':pe.FILE_HEADER.TimeDateStamp,'imageSize':pe.OPTIONAL_HEADER.SizeOfImage,'textRva':text.VirtualAddress,'textSize':text.SizeOfRawData,'textVirtualSize':text.Misc_VirtualSize,'textSha256':hashlib.sha256(text.get_data()).hexdigest(),'textRelocations':relocations})
    if name in ('source','new-reconnect','current-new-reconnect'):
        changed=bytearray(raw);changed[text.PointerToRawData+16]^=1
        target=out/('mutated' if name=='source' else 'mutated-current' if name=='current-new-reconnect' else 'mutated-new')/'RevenantFix.dll';target.parent.mkdir(parents=True,exist_ok=True);target.write_bytes(changed)
        records.append({'fixture':target.parent.name,'path':str(target),'baseSha256':sha,'changedFileOffset':text.PointerToRawData+16,'changedByteCount':1,'fileSha256':hashlib.sha256(changed).hexdigest()})
(out/'rf-fixture-identities.json').write_text(json.dumps(records,indent=2)+'\n',encoding='utf-8')
print(f'RF_FIXTURES_PREPARED genuine={len(fixtures)} textMutation={len(fixtures)-1} textRelocations=0')
