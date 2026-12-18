"""Wrap original Unity BC7 mip data, or losslessly expand RGB24 to RGBA8."""
import hashlib,struct
def wrap(payload,width,height,mips,format_,color_space):
    if format_ not in [25,3] or color_space not in [0,1] or not 0<width<=16384 or not 0<height<=16384 or not 0<mips<=15:raise ValueError('Bounded BC7/RGB24 source required')
    expected=0
    for level in range(mips):
        x,y=max(1,width>>level),max(1,height>>level)
        expected+=max(1,(x+3)//4)*max(1,(y+3)//4)*16 if format_==25 else x*y*3
    if len(payload)!=expected:raise ValueError('Original mip payload extent differs')
    if format_==25:data=payload;dxgi=99 if color_space else 98;tpf=112 if color_space else 102
    else:
        data=b''.join(payload[i:i+3]+b'\xff' for i in range(0,len(payload),3));dxgi=29 if color_space else 28;tpf=105
        if bytes(x for i,x in enumerate(data) if i%4!=3)!=payload:raise ValueError('RGB lossless expansion differs')
    flags=0x1007|(0x20000 if mips>1 else 0)|(0x80000 if format_==25 else 8)
    top=max(1,(width+3)//4)*max(1,(height+3)//4)*16 if format_==25 else width*4
    header=[124,flags,height,width,top,0,mips]+[0]*11+[32,4,0x30315844,0,0,0,0,0,0x1000|(0x400008 if mips>1 else 0),0,0,0,0]
    if len(header)!=31:raise ValueError('DDS header extent')
    dds=b'DDS '+struct.pack('<31I',*header)+struct.pack('<5I',dxgi,3,0,1,0)+data
    if format_==25 and dds[148:]!=payload:raise ValueError('BC7 mip data changed')
    return dds,dict(width=width,height=height,mips=mips,sourceFormat=format_,sourceColorSpace=color_space,dxgi=dxgi,tpfFormat=tpf,sourcePayloadSha256=hashlib.sha256(payload).hexdigest(),ddsSha256=hashlib.sha256(dds).hexdigest(),payloadPreserved=format_==25,rgbPixelsPreserved=True,sourceToDds='BC7 direct mip wrapping' if format_==25 else 'RGB24 lossless alpha=255 expansion')
