"""Wrap source BC1/BC3/BC7/RGBA mip bytes for the maintained TPF packer."""
from __future__ import annotations
import argparse, hashlib, json, struct, sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'EldenNR-ShaderAdapter'))
from unity_dds import wrap

def sha(p):return hashlib.sha256(Path(p).read_bytes()).hexdigest()
def save(p,v):Path(p).write_text(json.dumps(v,ensure_ascii=False,indent=2)+'\n',encoding='utf8')
def header(data,w,h,mips,dxgi,block):
    flags=0x1007|(0x20000 if mips>1 else 0)|(0x80000 if block else 8)
    top=max(1,(w+3)//4)*max(1,(h+3)//4)*block if block else w*4
    words=[124,flags,h,w,top,0,mips]+[0]*11+[32,4,0x30315844,0,0,0,0,0,0x1000|(0x400008 if mips>1 else 0),0,0,0,0]
    return b'DDS '+struct.pack('<31I',*words)+struct.pack('<5I',dxgi,3,0,1,0)+data
def run(unpacked,output,template,start_id):
    unpacked,output,template=map(lambda x:Path(x).resolve(),(unpacked,output,template))
    if output.exists():raise FileExistsError('Fresh DDS output required')
    rows=json.loads(unpacked.read_text('utf8'))['rows'];output.mkdir(parents=True);result=[]
    for index,row in enumerate(rows):
        path=Path(row['path']);data=path.read_bytes()
        if sha(path)!=row['sha256']:raise ValueError('Stale unpacked source mip payload')
        fmt,space=row['sourceFormat'],row['colorSpace'];w,h,mips=row['width'],row['height'],row['mips']
        if space not in [0,1]:raise ValueError('Unknown original Unity texture color space')
        if fmt in [28,29]:
            bc1=fmt==28;dxgi=(72 if space else 71) if bc1 else (78 if space else 77);tpf=(108 if space else 0) if bc1 else (110 if space else 5)
            dds=header(data,w,h,mips,dxgi,8 if bc1 else 16);evidence=dict(sourceToDds='Exact all-mip UnityCrunch -> original DXT block bytes',payloadPreserved=True)
        elif fmt==4:
            dxgi=29 if space else 28;tpf=105;dds=header(data,w,h,mips,dxgi,0);evidence=dict(sourceToDds='Original RGBA32 mip bytes',payloadPreserved=True)
        else:
            dds,evidence=wrap(data,w,h,mips,fmt,space);dxgi,tpf=evidence['dxgi'],evidence['tpfFormat']
        name=f's{start_id+index}_a';dst=output/(name+'.dds');dst.write_bytes(dds)
        if dst.read_bytes()[148:]!=data and fmt!=3:raise ValueError('Original mip byte roundtrip differs')
        result.append(dict(row,name=name,textureId=start_id+index,dds=dict(path=str(dst),sha256=sha(dst)),dxgi=dxgi,tpfFormat=tpf,evidence=evidence))
    defaults=[]
    for index,(name,color) in enumerate([('white',bytes([255]*4)),('black',bytes([0,0,0,255]))]):
        tid=start_id+len(rows)+index;native=f's{tid}_a';dst=output/(native+'.dds');dst.write_bytes(header(color,1,1,1,28,0))
        defaults.append(dict(default=name,name=native,textureId=tid,width=1,height=1,mips=1,colorSpace=0,wrapU=0,wrapV=0,dds=dict(path=str(dst),sha256=sha(dst)),tpfFormat=105,explicitSyntheticDeclaredDefault=True))
    receipt=dict(schema='EldenNR.UnityVfx.SourceDds.v1',state='EXACT_SOURCE_MIPS_WRAPPED',source=dict(path=str(unpacked),sha256=sha(unpacked)),textures=result,defaults=defaults,gameplay=False)
    save(output/'dds.json',receipt)
    for row in result+defaults:
        plan=dict(schema='ShaderAdapter.AddSourceDds.v1',sfxSingleton=True,templateTpf=dict(path=str(template),sha256=sha(template)),output=str(output/(row['name']+'.tpf')),textures=[dict(name=row['name'],format=row['tpfFormat'],srgb=bool(row['colorSpace']),dds=row['dds'])])
        save(output/(row['name']+'.tpf-plan.json'),plan)
    print('SOURCE_DDS_EXACT',len(result),'mip chains; defaults',len(defaults))
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--unpacked',required=True);p.add_argument('--output',required=True);p.add_argument('--template',required=True);p.add_argument('--start-id',type=int,required=True);a=p.parse_args();run(a.unpacked,a.output,a.template,a.start_id)
