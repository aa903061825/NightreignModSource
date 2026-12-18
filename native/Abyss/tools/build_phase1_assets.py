"""Offline author AWPK/font preparation. Uses installed Windows fontsub.dll, no downloads.
The authored source assets are read-only. Outputs go to Work/runtime-assets.
"""
from __future__ import annotations
import argparse,ctypes as C,hashlib,json,re,struct,sys,subprocess
from pathlib import Path


def digest(data:bytes)->str:return hashlib.sha256(data).hexdigest()

def cmap_lookup(data:bytes,code:int)->int:
    count=struct.unpack_from('>H',data,4)[0];table=None
    for i in range(count):
        tag,_,offset,size=struct.unpack_from('>4sIII',data,12+i*16)
        if tag==b'cmap':table=offset;break
    if table is None:raise ValueError('Font has no cmap')
    records=struct.unpack_from('>H',data,table+2)[0]
    for i in range(records):
        platform,encoding,relative=struct.unpack_from('>HHI',data,table+4+i*8)
        if not(platform==0 or platform==3 and encoding in (1,10)):continue
        at=table+relative;fmt=struct.unpack_from('>H',data,at)[0]
        if fmt==12:
            n=struct.unpack_from('>I',data,at+12)[0];lo,hi=0,n
            while lo<hi:
                mid=(lo+hi)//2;start,end,glyph=struct.unpack_from('>III',data,at+16+mid*12)
                if code<start:hi=mid
                elif code>end:lo=mid+1
                else:return glyph+code-start
        elif fmt==4 and code<=65535:
            n=struct.unpack_from('>H',data,at+6)[0]//2
            ends=at+14;starts=ends+2*n+2;deltas=starts+2*n;ranges=deltas+2*n
            for j in range(n):
                end=struct.unpack_from('>H',data,ends+j*2)[0]
                if code>end:continue
                start=struct.unpack_from('>H',data,starts+j*2)[0]
                if code<start:break
                delta=struct.unpack_from('>h',data,deltas+j*2)[0];off=struct.unpack_from('>H',data,ranges+j*2)[0]
                glyph=(code+delta)&65535 if off==0 else struct.unpack_from('>H',data,ranges+j*2+off+2*(code-start))[0]
                if off and glyph:glyph=(glyph+delta)&65535
                if glyph:return glyph
                break
    return 0

def literal_characters(root:Path)->set[int]:
    codes=set(range(32,127))
    # Include every maintained C++ directory, including the Core companion and
    # offline tools. Third-party libraries are not this UI's authored strings.
    files = {p for directory in ('src','core','tools') for p in (root/directory).rglob('*')}
    for p in sorted(files):
        if p.suffix not in ('.cpp','.h','.inc'):continue
        text=p.read_text(encoding='utf-8-sig')
        # Tokenization retains strings while ignoring both comment forms.
        pattern=r'//[^\n]*|/\*[\s\S]*?\*/|"(?:\\.|[^"\\])*"'
        for m in re.finditer(pattern,text):
            token=m.group()
            if not token.startswith('"'):continue
            token=re.sub(r'\\u([0-9a-fA-F]{4})',lambda x:chr(int(x[1],16)),token[1:-1])
            codes.update(ord(c) for c in token if ord(c)>=32)
    return codes

def subset_font(source:Path,target:Path,codes:set[int])->dict:
    raw=source.read_bytes();missing=sorted(c for c in codes if not cmap_lookup(raw,c))
    if missing:raise ValueError(f'{source.name} lacks required characters: '+''.join(chr(c) for c in missing))
    if max(codes)>65535:raise ValueError('Native subset input needs an explicit supplementary-plane glyph-list extension')
    api=C.CDLL('fontsub.dll');crt=C.CDLL('msvcrt.dll')
    crt.malloc.argtypes=[C.c_size_t];crt.malloc.restype=C.c_void_p
    crt.realloc.argtypes=[C.c_void_p,C.c_size_t];crt.realloc.restype=C.c_void_p
    crt.free.argtypes=[C.c_void_p];crt.free.restype=None
    create=api.CreateFontPackage
    create.argtypes=[C.c_void_p,C.c_ulong,C.POINTER(C.c_void_p),C.POINTER(C.c_ulong),C.POINTER(C.c_ulong),
                     C.c_ushort,C.c_ushort,C.c_ushort,C.c_ushort,C.c_ushort,C.c_ushort,
                     C.POINTER(C.c_ushort),C.c_ushort,C.c_void_p,C.c_void_p,C.c_void_p,C.c_void_p]
    create.restype=C.c_ulong
    source_buffer=C.create_string_buffer(raw);output=C.c_void_p();allocated=C.c_ulong();written=C.c_ulong()
    keep=(C.c_ushort*len(codes))(*sorted(codes))
    # Windows SDK fontsub.h: SUBSET=1, TTF, character list, straight subset, MS Unicode cmap.
    status=create(source_buffer,len(raw),C.byref(output),C.byref(allocated),C.byref(written),1,0,0,0,3,1,keep,len(codes),
                  C.cast(crt.malloc,C.c_void_p),C.cast(crt.realloc,C.c_void_p),C.cast(crt.free,C.c_void_p),None)
    try:
        if status:raise RuntimeError(f'CreateFontPackage failed with official code {status}')
        if not output.value or written.value<128 or written.value>allocated.value:raise RuntimeError('Invalid native subset output')
        subset=C.string_at(output,written.value)
    finally:
        if output.value:crt.free(output)
    missing_output=sorted(c for c in codes if not cmap_lookup(subset,c))
    if missing_output:raise RuntimeError('Subset lost requested glyphs: '+str(missing_output))
    target.parent.mkdir(parents=True,exist_ok=True);target.write_bytes(subset)
    return {'source':str(source),'sourceSha256':digest(raw),'sourceBytes':len(raw),'output':str(target),
            'outputSha256':digest(subset),'outputBytes':len(subset),'charactersChecked':len(codes),
            'missingGlyphs':[],'subsetter':'Windows fontsub.dll CreateFontPackage (installed SDK contract)'}

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--author-pak',type=Path,required=True);ap.add_argument('--work',type=Path,required=True)
    ap.add_argument('--approved-ui',type=Path,help='Approved current 02_当前素材 directory; append only the named final UI PNGs')
    a=ap.parse_args()
    root=Path(__file__).resolve().parents[1];work=a.work.resolve();out=work/'runtime-assets';out.mkdir(parents=True,exist_ok=True)
    from abyss_assets import read_archive
    sys.path.insert(0,str(root/'tools'));import build_assets
    # Reuse the author's atlas inventory/EXTRA list and exact AWPK serializer.
    archive,rows=read_archive(a.author_pak.resolve(strict=True));by_name={row['name']:row for row in rows}
    wanted=([row['name'] for row in rows] if a.approved_ui else
            [name for _,names in build_assets.WANT.items() for name,_ in names]+[name for name,_ in build_assets.EXTRA])
    images=[]
    from PIL import Image
    proof=[]
    for name in wanted:
        if name not in by_name:raise ValueError('Author archive lacks '+name)
        row=by_name[name];blob=archive[row['offset']:row['offset']+row['length']]
        images.append((name,Image.frombytes('RGBA',(row['width'],row['height']),blob)))
        proof.append({'name':name,'rgbaSha256':digest(blob),'width':row['width'],'height':row['height']})
    if a.approved_ui:
        approved=a.approved_ui.resolve(strict=True)
        selected={
            "ETERNAL_BACKGROUND":"背景与栏位/abyss_background_candidate.png",
            "ETERNAL_TITLE_VEIL":"背景与栏位/title_veil_candidate.png",
            "ETERNAL_ROW":"背景与栏位/MENU_In_bg_31_candidate.png",
            "ETERNAL_ROW_CURSOR":"背景与栏位/MENU_In_Cursor_19_candidate.png",
            "ETERNAL_DIALOG":"轻雾页签与确认/dialog_panel_candidate.png",
            "ETERNAL_BUTTON_NORMAL":"轻雾页签与确认/dialog_button_normal.png",
            "ETERNAL_BUTTON_FOCUS":"轻雾页签与确认/dialog_button_focus.png",
            "ETERNAL_BUTTON_HOVER":"轻雾页签与确认/dialog_button_hover.png",
            "ETERNAL_BUTTON_PRESSED":"轻雾页签与确认/dialog_button_pressed.png",
            "ETERNAL_LIGHT_WASH":"轻雾页签与确认/light_wash.png",
            "ETERNAL_SIDE":"出击暗流/side-continuation-layer.png",
            "RANK_ETERNAL_X":"积分标识/rank-X-compact-B-centered.png",
        }
        for name,relative in selected.items():
            if name in by_name:raise ValueError('Approved sprite already in predecessor archive: '+name)
            source=(approved/relative).resolve(strict=True)
            if not source.is_relative_to(approved):raise ValueError('Approved asset path escaped its root')
            source_bytes=source.read_bytes()
            with Image.open(source) as opened:
                image=opened.convert('RGBA')
            if name=='ETERNAL_BACKGROUND' and image.size!=(1920,1080):raise ValueError('Approved background dimensions changed')
            if name=='RANK_ETERNAL_X' and image.size!=(224,224):raise ValueError('Approved centered rank dimensions changed')
            blob=image.tobytes();images.append((name,image))
            proof.append({'name':name,'rgbaSha256':digest(blob),'width':image.width,'height':image.height,
                          'approvedSource':str(source),'approvedSourceSha256':digest(source_bytes)})
    header=12+len(images)*60;table=bytearray();pixels=bytearray();offset=header
    for name,image in images:
        blob=image.tobytes();table+=struct.pack('<48sIII',name.encode(),image.width,image.height,offset);pixels+=blob;offset+=len(blob)
    destination=out/'abyss_ui.pak';destination.write_bytes(b'AWPK'+struct.pack('<II',1,len(images))+table+pixels)
    decoded,check_rows=read_archive(destination)
    for row,expected in zip(check_rows,proof):
        assert row['name']==expected['name'] and row['rgbaSha256']==expected['rgbaSha256']
    codes=literal_characters(root)
    fonts=[subset_font(root/'assets/fonts'/name,out/'fonts'/name,codes) for name in ('NotoSerifSC-Regular.ttf','NotoSerifSC-SemiBold.ttf')]
    (out/'fonts/OFL.txt').write_bytes((root/'assets/fonts/OFL.txt').read_bytes())
    report={'status':'PASS','sourceArchive':str(a.author_pak),'sourceArchiveSha256':digest(archive),
            'outputArchive':str(destination),'outputArchiveSha256':digest(decoded),'sprites':proof,'fonts':fonts,
            'approvedUiRoot':str(a.approved_ui) if a.approved_ui else None,
            'originalSpritesByteIdentical':all(check_rows[i]['rgbaSha256']==row['rgbaSha256'] for i,row in enumerate(proof[:len(wanted)])),
            'requiredCodepoints':sorted(codes),'missingSprites':[],'missingGlyphs':[],'networkUsed':False}
    (work/'asset-font-validation.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
    print(json.dumps({'status':'PASS','sprites':len(proof),'pakBytes':len(decoded),'fontBytes':[f['outputBytes'] for f in fonts],
                     'charactersChecked':len(codes),'missingGlyphs':[]},ensure_ascii=False))
if __name__=='__main__':main()
