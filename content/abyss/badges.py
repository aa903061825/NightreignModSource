"""图集压 BC7（一级，DX10 头，格式 98）。分条多线程，避免单线程编码器跑很久。"""
import struct,sys,time
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
import numpy as np, ispc_texcomp
from PIL import Image
if len(sys.argv)!=3:
    raise SystemExit('usage: badges.py <source.png> <output.dds>')
output=Path(sys.argv[2])
if output.exists(): raise FileExistsError(output)
im=Image.open(sys.argv[1]).convert('RGBA'); a=np.asarray(im); h,w=a.shape[:2]; assert (w,h)==(2048,2688)
enc=ispc_texcomp.BC7EncSettings.from_profile('alpha_basic'); t0=time.time()
def strip(y):
    s=np.ascontiguousarray(a[y:y+64]); return ispc_texcomp.compress_blocks_bc7(ispc_texcomp.RGBASurface(s.tobytes(),w,s.shape[0]),enc)
with ThreadPoolExecutor(8) as x: b=b''.join(x.map(strip,range(0,h,64)))
assert len(b)==w*h
head=[124,0x81007,h,w,len(b),0,1]+[0]*11+[32,4,0x30315844,0,0,0,0,0,0x1000,0,0,0,0]
(output).write_bytes(b'DDS '+struct.pack('<31I',*head)+struct.pack('<5I',98,3,0,1,0)+b)
r=Image.open(output).convert('RGBA'); d=np.abs(np.asarray(r).astype(int)-a.astype(int))
print('OK',round(time.time()-t0,1),'s 平均差',d.mean().round(3),'最大',d.max(),'字节',148+len(b))
