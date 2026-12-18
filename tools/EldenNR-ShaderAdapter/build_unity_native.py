from pathlib import Path
import argparse,copy,hashlib,json,re,subprocess
from build_burn_ir import Module,restore_body,disassemble_reflection,chunks,intval
from combined_pass import signature
from port_nr_buffers import material_body_contract
from unity_native_dxil import color_transport,append_pixel,verify_gbuffer_route,verify_appended_pixel_instructions,ambient_fill_strength,ambient_fill_color_reference,source_shaded_weight,material_response,native_diffuse_weight,source_radiance_transfer
from unity_smd import append_textures
from face_lighting_normal import verify_vector


def load(p):return json.loads(Path(p).read_text(encoding='utf-8-sig'))
def sha(p):return hashlib.sha256(Path(p).read_bytes()).hexdigest()
def save(p,v):p=Path(p);p.parent.mkdir(parents=True,exist_ok=True);p.write_text(json.dumps(v,ensure_ascii=False,indent=2)+'\n',encoding='utf8')
def pin(r):
    p=Path(r['path'])
    if sha(p)!=r['sha256']:raise ValueError('Stale shader/material input '+str(p))
    return p
def executable(path,dxc,root=True):
    text=subprocess.run([str(dxc),'-dumpbin',str(path)],capture_output=True,check=True).stdout.decode('utf8').replace('\r\n','\n')
    ref=disassemble_reflection(path,dxc,require_root_signature=root)
    return restore_body(ref,text)[0],text
def canonical(m):
    return '\n'.join(x.split(';',1)[0].strip() for x in material_body_contract(m).splitlines() if x.split(';',1)[0].strip())
def metadata_tree(m,atom,depth=0):
    if depth>50:raise ValueError('Metadata depth')
    return [metadata_tree(m,x,depth+1) for x in m.items(atom)] if re.fullmatch(r'!\d+',atom) else atom
def sig_rows(m,which):
    return {repr(k):[a[0],a[1],a[2],a[3],a[5],*a[6:10]] for k,a in signature(m,which).items()}

