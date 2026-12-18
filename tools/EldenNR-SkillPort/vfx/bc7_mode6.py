"""Task-local BC7 mode-6 encoder with full DDS/DX10 mip chain and independent decode checks.
Specification: https://learn.microsoft.com/en-us/windows/win32/direct3d11/bc7-format
Only mode 6 is used; this is deliberately not a general high-quality texture compressor.
The probe atlases predominantly encode constant RGB and varying alpha, which fit this mode.
"""
from pathlib import Path
import math, struct, json
import numpy as np
from PIL import Image
import texture2ddecoder
WTS=np.array([0,4,9,13,17,21,26,30,34,38,43,47,51,55,60,64],dtype=np.int32)
def quantize(v):
    v=np.clip(v,0,255)
    q0=np.clip(np.rint(v/2),0,127).astype(np.int32);q1=np.clip(np.rint((v-1)/2),0,127).astype(np.int32)
    p=(np.sum((2*q1+1-v)**2,axis=1)<np.sum((2*q0-v)**2,axis=1)).astype(np.int32)
    # Preserve truly transparent/opaque endpoints instead of introducing alpha=1 halos.
    # RGB is consumed by Magic_Dagger; alpha is unused. Do not force odd
    # endpoint parity merely to keep alpha=255: that turns RGB black into 1.
    p=np.where(v[:,3]<=0.01,0,p)
    q=np.where(p[:,None]==0,q0,q1)
    return q*2+p[:,None],q,p

def encode_blocks(rgba):
    h,w,_=rgba.shape
    a=np.pad(rgba,((0,(-h)%4),(0,(-w)%4),(0,0)),mode='edge')
    hh,ww,_=a.shape
    x=a.reshape(hh//4,4,ww//4,4,4).transpose(0,2,1,3,4).reshape(-1,16,4).astype(np.float32)
    n=len(x); rows=np.arange(n)
    # 4D PCA principal direction in RGBA space (avoids arbitrary tie-breaking on constant/clamped channels!)
    mean=x.mean(axis=1,keepdims=True)
    xc=x-mean
    cov=np.einsum('nki,nkj->nij',xc,xc)
    v=np.ones((n,4),dtype=np.float32)
    # Initialize power iteration with the highest-variance column of cov
    diag=np.diagonal(cov,axis1=1,axis2=2)
    best_c=np.argmax(diag,axis=1)
    v=cov[rows,best_c,:]
    vn=np.linalg.norm(v,axis=1,keepdims=True)
    v=np.where(vn>1e-6,v/np.maximum(vn,1e-6),np.array([0.,0.,0.,1.],dtype=np.float32))
    for _ in range(6):
        v2=np.einsum('nij,nj->ni',cov,v)
        vn=np.linalg.norm(v2,axis=1,keepdims=True)
        v=np.where(vn>1e-6,v2/np.maximum(vn,1e-6),v)
    proj=np.einsum('nki,ni->nk',xc,v)
    e0=x[rows,np.argmin(proj,axis=1)].copy()
    e1=x[rows,np.argmax(proj,axis=1)].copy()
    best_sse=np.full(n,np.inf,dtype=np.float32)
    best_q0=np.zeros((n,4),dtype=np.int32);best_q1=np.zeros((n,4),dtype=np.int32)
    best_p0=np.zeros(n,dtype=np.int32);best_p1=np.zeros(n,dtype=np.int32)
    best_idx=np.zeros((n,16),dtype=np.int32)
    for iteration in range(4):
        a0,q0,p0=quantize(e0);a1,q1,p1=quantize(e1)
        palette=((64-WTS[None,:,None])*a0[:,None,:]+WTS[None,:,None]*a1[:,None,:]+32)//64
        err=np.sum((x[:,:,None,:]-palette[:,None,:,:])**2,axis=-1)
        idx=np.argmin(err,axis=2)
        sse=err[rows[:,None],np.arange(16)[None,:],idx].sum(axis=1)
        imp=sse<best_sse
        best_sse=np.where(imp,sse,best_sse)
        best_q0=np.where(imp[:,None],q0,best_q0);best_q1=np.where(imp[:,None],q1,best_q1)
        best_p0=np.where(imp,p0,best_p0);best_p1=np.where(imp,p1,best_p1)
        best_idx=np.where(imp[:,None],idx,best_idx)
        if iteration<3:
            t=WTS[idx]/64.;u=1-t
            aa=(u*u).sum(1);ab=(u*t).sum(1);bb=(t*t).sum(1);den=aa*bb-ab*ab
            xa=(x*u[:,:,None]).sum(1);xb=(x*t[:,:,None]).sum(1)
            good=den>1e-5
            e0[good]=np.clip((xa[good]*bb[good,None]-xb[good]*ab[good,None])/den[good,None],0,255)
            e1[good]=np.clip((xb[good]*aa[good,None]-xa[good]*ab[good,None])/den[good,None],0,255)
    q0,q1,p0,p1,idx=best_q0,best_q1,best_p0,best_p1,best_idx
    flip=idx[:,0]>=8
    q0,q1=np.where(flip[:,None],q1,q0),np.where(flip[:,None],q0,q1)
    p0,p1=np.where(flip,p1,p0),np.where(flip,p0,p1)
    idx=np.where(flip[:,None],15-idx,idx)
    lo=np.full(n,64,dtype=np.uint64);hi=np.zeros(n,dtype=np.uint64)
    bit=7
    for c in range(4):
        for q in (q0,q1):lo|=q[:,c].astype(np.uint64)<<np.uint64(bit);bit+=7
    assert bit==63
    lo|=p0.astype(np.uint64)<<np.uint64(63);hi|=p1.astype(np.uint64)
    bit=1
    for k in range(16):
        count=3 if k==0 else 4
        hi|=idx[:,k].astype(np.uint64)<<np.uint64(bit);bit+=count
    assert bit==64
    packed=np.stack((lo,hi),axis=1).astype('<u8').tobytes()
    assert len(packed)==((w+3)//4)*((h+3)//4)*16
    return packed

def decode_top(payload,w,h):
    bgra=texture2ddecoder.decode_bc7(payload,w,h)
    return np.frombuffer(bgra,np.uint8).reshape(h,w,4)[:,:,[2,1,0,3]].copy()

def write_dds(image:Image.Image,path:Path):
    im=image.convert('RGBA');w,h=im.size
    assert w&(w-1)==0 and h&(h-1)==0
    levels=int(math.log2(max(w,h)))+1;blocks=[];sizes=[];src=np.array(im)
    for k in range(levels):
        if k: im=image.resize((max(1,w>>k),max(1,h>>k)),Image.Resampling.LANCZOS).convert('RGBA')
        p=encode_blocks(np.array(im));blocks.append(p);sizes.append(len(p))
    header=struct.pack('<7I11I',124,0xA1007,h,w,sizes[0],0,levels,*([0]*11))
    pixel=struct.pack('<II4s5I',32,4,b'DX10',0,0,0,0,0)
    caps=struct.pack('<5I',0x401008,0,0,0,0)
    dx10=struct.pack('<5I',98,3,0,1,0)
    raw=b'DDS '+header+pixel+caps+dx10+b''.join(blocks)
    assert len(raw)==148+sum(sizes)
    path.write_bytes(raw)
    dec=decode_top(blocks[0],w,h);error=np.abs(dec.astype(float)-src)
    # Independently ask Pillow to parse the complete DDS header and its BC7 image.
    check=np.array(Image.open(path).convert('RGBA'))
    assert np.array_equal(check,dec),'independent DDS/BC7 decoders disagree'
    info={'path':str(path),'width':w,'height':h,'dxgi':98,'mipLevels':levels,'mipBytes':sizes,
          'bytes':len(raw),'codec':'BC7-mode6-task-local','independentDecoders':['Pillow','texture2ddecoder'],
          'meanAbsoluteRGBAError':error.mean(axis=(0,1)).tolist(),'maxAbsoluteError':int(error.max())}
    assert max(info['meanAbsoluteRGBAError'])<12,info
    return info

def selftest(out):
    out=Path(out);out.mkdir(parents=True,exist_ok=True)
    tests=[]
    for name,color in [('clear',(255,255,255,0)),('opaque',(255,255,255,255)),('normal',(128,128,255,255)),('black',(0,0,0,200))]:
        tests.append(write_dds(Image.new('RGBA',(8,8),color),out/f'{name}.dds'))
    a=np.full((32,32,4),255,np.uint8);a[:,:,3]=np.arange(32,dtype=np.uint8)[None,:]*8
    tests.append(write_dds(Image.fromarray(a),out/'alpha-gradient.dds'))
    (out/'selftest.json').write_text(json.dumps({'status':'PASS','cases':tests},indent=2),encoding='utf8')
    return tests
if __name__=='__main__':
    import sys
    print('PASS',len(selftest(sys.argv[1])),'BC7 independent decode cases')
