"""Append bounded material textures to the inspected native SMD6 contract.

Only texture count/table and their known absolute name pointers change. The
engine flags, native static descriptors and unknown header words are retained.
The inverse must recover every byte of the original metadata.
"""
import struct
def append_textures(raw,names,srgb=None,*,linear_record=None):
    if raw[:4]!=b'SMD\0' or struct.unpack_from('<I',raw,8)[0]!=6:raise ValueError('SMD6 required')
    count=struct.unpack_from('<I',raw,12)[0];dynamic=struct.unpack_from('<I',raw,40)[0];static_count=struct.unpack_from('<I',raw,44)[0]
    glow=count==4 and static_count==5 and linear_record is None
    sfx=count==1 and static_count==2 and isinstance(linear_record,bytes) and len(linear_record)==48
    if not (glow or sfx) or dynamic!=0 or not 1<=len(names)<=8 or len(set(names))!=len(names):raise ValueError('Only inspected native Glow or one-texture SFX SMD6 append supported')
    if sfx and (raw[0x98+11]!=1 or linear_record[11]!=4):raise ValueError('Actual native SFX albedo and reference linear descriptor required')
    at=0x98+count*48;delta=len(names)*48;out=bytearray(raw[:at]+bytes(delta)+raw[at:])
    def rebase(where):
        n=struct.unpack_from('<Q',out,where)[0]
        if not at<=n<len(raw):raise ValueError('Unknown texture metadata pointer')
        struct.pack_into('<Q',out,where,n+delta)
    for loc in [0x10,0x18,0x20]:rebase(loc)
    for index in range(count):
        for loc in [0,16,24]:rebase(0x98+index*48+loc)
    static=struct.unpack_from('<Q',raw,0x20)[0]
    for index in range(static_count):rebase(static+delta+index*80)
    before_strings=len(out);srgb=srgb if srgb is not None else [True]*len(names)
    if len(srgb)!=len(names):raise ValueError('Explicit color-space extent differs')
    for index,name in enumerate(names):
        if not name or len(name)>192 or not name.isascii():raise ValueError('Bounded ASCII sampler name required')
        template=0x98 if srgb[index] else 0x98+3*48
        record=bytearray(linear_record if sfx and not srgb[index] else out[template:template+48]);record[9]=count+index
        if sfx and not srgb[index]:
            # Reference descriptor supplies only its already reviewed linear
            # sampling kind. Its source-name/default pointers belong to the
            # reference library and must retain this carrier's rebased pointers.
            record[16:32]=out[0x98+16:0x98+32]
        pointer=len(out);out+=name.encode('utf-16le')+b'\0\0';struct.pack_into('<Q',record,0,pointer)
        out[at+index*48:at+(index+1)*48]=record
    struct.pack_into('<I',out,12,count+len(names))
    inverse=bytearray(out[:at]+out[at+delta:before_strings])
    struct.pack_into('<I',inverse,12,count)
    for loc in [0x10,0x18,0x20]:struct.pack_into('<Q',inverse,loc,struct.unpack_from('<Q',inverse,loc)[0]-delta)
    for index in range(count):
        for loc in [0,16,24]:
            pos=0x98+index*48+loc;struct.pack_into('<Q',inverse,pos,struct.unpack_from('<Q',inverse,pos)[0]-delta)
    for index in range(static_count):
        pos=static+index*80;struct.pack_into('<Q',inverse,pos,struct.unpack_from('<Q',inverse,pos)[0]-delta)
    if bytes(inverse)!=raw:raise ValueError('SMD byte inverse changed native metadata')
    return bytes(out),dict(nativeTextureCount=count,textureCount=count+len(names),addedNames=names,nativeMetadataInverseExact=True,runtimeResolution='PENDING_GAME_TEST')
