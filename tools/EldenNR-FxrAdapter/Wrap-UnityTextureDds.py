"""Wrap pinned native Unity BC7/RGB24 textures for the existing NR TPF writer.

BC7 data and every original mip remain byte-exact. RGB24 receives an explicit
opaque alpha channel without changing RGB bytes, dimensions, rows or mip count.
The source serialized color-space field controls the DXGI header.
"""
import argparse,hashlib,json,pathlib,struct

def sha(data):return hashlib.sha256(data).hexdigest()
def check(v,t):
 if not v:raise ValueError(t)
def pin(p):
 b=pathlib.Path(p['path']).read_bytes();check(sha(b)==p['sha256'],'Stale source '+p['path']);return b
def main():
 ap=argparse.ArgumentParser();ap.add_argument('--request',required=True);r=json.loads(pathlib.Path(ap.parse_args().request).read_text(encoding='utf-8-sig'))
 check(r['schema']=='ShaderAdapter.UnityTextureDds.v1','Wrong schema');out=pathlib.Path(r['output']);check(not out.exists(),'Fresh output required');items=r['textures']
 check(items and len({x['name'] for x in items})==len(items),'Unique explicit texture names required');prepared=[]
 for x in items:
  check(pathlib.Path(x['name']).name==x['name'] and x['name'].startswith('s') and x['name'].endswith('_a'),'Private SFX texture leaf identity required')
  metadata=pin(x['metadata']);f=json.loads(metadata);payload=pin(x['payload']);w=f['m_Width'];h=f['m_Height'];mips=f['m_MipCount'];fmt=f['m_TextureFormat'];space=f['m_ColorSpace'];check(f['m_Name']==x['sourceName'] and fmt in [3,25] and space in [0,1],'Actual source texture identity/format/color space required')
  check(0<w<=16384 and 0<h<=16384 and 1<=mips<=15 and f['m_MipsStripped']==0 and f['m_ImageCount']==1 and f['m_TextureDimension']==2,'Bounded unstripped single 2D texture required')
  srgb=space==1;expected=sum((max(1,(max(1,w>>i)+3)//4)*max(1,(max(1,h>>i)+3)//4)*16 if fmt==25 else max(1,w>>i)*max(1,h>>i)*3) for i in range(mips));check(len(payload)==expected,'Full source native mip payload extent differs')
  if fmt==25:
   data=payload;dxgi=99 if srgb else 98;tpf=112 if srgb else 102;pitch=max(1,(w+3)//4)*max(1,(h+3)//4)*16;flags=0x81007
  else:
   rgba=bytearray(len(payload)//3*4)
   for i in range(len(payload)//3):rgba[i*4:i*4+3]=payload[i*3:i*3+3];rgba[i*4+3]=255
   data=bytes(rgba);check(b''.join(data[i:i+3] for i in range(0,len(data),4))==payload,'RGB24 expansion changed source RGB');dxgi=29 if srgb else 28;tpf=105;pitch=w*4;flags=0x100f
  if mips>1:flags|=0x20000
  header=b'DDS '+struct.pack('<7I',124,flags,h,w,pitch,0,mips)+bytes(44)+struct.pack('<8I',32,4,int.from_bytes(b'DX10','little'),0,0,0,0,0)+struct.pack('<5I',0x1000|(0x400008 if mips>1 else 0),0,0,0,0)+struct.pack('<5I',dxgi,3,0,1,0)
  check(len(header)==148,'DDS header span');dds=header+data;path=out/(x['name']+'.dds');prepared.append((path,dds,dict(name=x['name'],sourceName=x['sourceName'],metadata=x['metadata'],payload=x['payload'],width=w,height=h,mips=mips,unityFormat=fmt,unityColorSpace=space,dxgiFormat=dxgi,format=tpf,srgb=srgb,sourceMipPayloadByteExact=fmt==25,sourceRgb24Exact=fmt==3,path=str(path),sha256=sha(dds),boundary='Native source texture wrapper; UV orientation and shader sampling stay caller-owned')))
 for x in items:pin(x['metadata']);pin(x['payload'])
 out.mkdir(parents=True)
 for p,b,_ in prepared:p.write_bytes(b);check(p.read_bytes()==b,'DDS disk readback differs')
 (out/'readback.json').write_text(json.dumps(dict(status='UNITY_SOURCE_DDS_NATIVE_PIXEL_READBACK_PASS',textures=[z for _,_,z in prepared],noPixelReencoding=True,gameplay='NOT_RUN'),indent=2),encoding='utf8');print('UNITY_SOURCE_DDS_NATIVE_PIXEL_READBACK_PASS',len(prepared))
if __name__=='__main__':main()
