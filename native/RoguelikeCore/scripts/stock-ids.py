"""Generate the native collision guard from the same pre-merge base the package targets."""
import struct, hashlib, sys
from pathlib import Path
w=Path(__file__).resolve().parents[1]
if len(sys.argv)!=2:
    raise SystemExit("usage: stock-ids.py <directory with unpacked PARAM files>")
base=Path(sys.argv[1])
def rows(name):
    data=(base/(name+'.param')).read_bytes()
    n=struct.unpack_from('<H',data,10)[0]
    assert n and len(data)>64+n*24
    ids=set()
    for index in range(n):
        ident,offset=struct.unpack_from('<i4xQ',data,64+index*24)
        assert 64+n*24<=offset<len(data)
        if name=='ItemTableParam':
            ids.update(struct.unpack_from('<I',data,offset+field)[0] for field in (16,28))
        else:ids.add(ident)
    print(name,n,hashlib.sha256(data).hexdigest())
    return {x for x in ids if 0<x<2**31}
def encode(name,ids):
    spans=[]
    for x in sorted(ids):
        if spans and x==spans[-1][1]+1:spans[-1][1]=x
        else:spans.append([x,x])
    print(name,len(ids),'ranges',len(spans))
    lines=['inline constexpr Span '+name+'[]={']
    for i in range(0,len(spans),6):
        lines.append(' '+''.join('{%du,%du},'%tuple(row) for row in spans[i:i+6]))
    return '\n'.join(lines)+'\n};\n'
out='''#pragma once
// Unmodified base only. Regenerate with scripts/stock-ids.py when changing game data.
namespace pack_v1::stock {
struct Span { U32 first,last; };
template<size_t N> bool Has(const Span (&ranges)[N],U32 id) noexcept {
    auto it=std::lower_bound(ranges,ranges+N,id,[](const Span& r,U32 n){return r.last<n;});
    return it!=ranges+N && it->first<=id;
}
'''
out+=encode('Ids',rows('EquipParamGoods')|rows('SpEffectParam'))
out+=encode('Flags',rows('ItemTableParam'))
out+='}\n'
(w/'source/PackStock.generated.h').write_bytes(out.encode('ascii'))
