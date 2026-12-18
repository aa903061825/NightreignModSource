"""Authenticate the N01 6,932-carrier DLL through its exact prior write receipt.

This is not a hash allow-list. Its 6,923-carrier parent is independently
inverted to the accepted 6,901-carrier binary, and every retained N01 byte
must be accounted for by the typed 13-field write receipt. No executable
changes or unexplained PE changes can be admitted.
"""
from __future__ import annotations
from pathlib import Path
import struct

def profile(adapter, raw: bytes, prior_report: Path, prior_source: Path, parent_module: Path):
    a=adapter
    if any(x is None for x in (prior_report,prior_source,parent_module)):
        raise ValueError('N01 derived source requires prior report, prior source and accepted original parent')
    e=a.read(prior_report)
    source=prior_source.read_bytes()
    expected_parent=a.read(prior_report).get('sourceParentProof',{})
    if (e.get('schema')!='EldenNR.AffinityTableExtension.Report.v1'
            or e.get('status')!='PASS'
            or e.get('sourceSha256')!=a.sha(source)
            or e.get('outputSha256')!=a.sha(raw)
            or e['sourceSha256']!=a.UNION_6923_SHA256
            or e.get('originalHookAndPersistenceCodePreserved') is not True
            or e.get('allCompiledTableConsumersAccountedFor') is not True
            or e.get('retainedTableBytesPreserved') is not True
            or e.get('pureLookupRva')!=0x1150
            or expected_parent.get('parentSha256')!=a.sha(parent_module.read_bytes())
            or expected_parent.get('parentSha256')!=a.DERIVED_SHA256):
        raise ValueError('N01 prior report or source/accepted-parent identity differs')
    old_rows,old_ex,old_tables,refs,bounds=a.union_6923_profile(source,parent_module)
    if e.get('oldTables')!=old_tables: raise ValueError('N01 preceding union typed tables differ')
    rows=e['carrierRules']; exclusions=[tuple(x) for x in e['exclusionRules']]
    if (len(rows)!=6932 or len(exclusions)!=185
            or [r['id'] for r in rows]!=sorted({r['id'] for r in rows})
            or exclusions!=sorted(dict(exclusions).items())
            or any(type(x['profile']) is not int or not 0<=x['profile']<14 or x.get('special',False) for x in rows)):
        raise ValueError('N01 report typed rows invalid')
    changes=e.get('changes',[])
    addition=[x['after'] for x in changes if x['kind']=='carrier-add']
    exclusions_changes=[x for x in changes if x['kind']=='exclusion']
    if len(addition)!=9 or len(exclusions_changes)!=2 or len(changes)!=11:
        raise ValueError('N01 change set is not nine carriers and two exclusions')
    known_roots={21510000,21520000,21530000}
    expected_ids={root+off for root in known_roots for off in (0,60,70)}
    if ({x['id'] for x in addition}!=expected_ids or {x['weapon'] for x in addition}!=known_roots
            or {x['weapon'] for x in exclusions_changes}!={21520000,21530000}):
        raise ValueError('N01 additions are not the exact owned three-weapon scope')
    reconstructed={x['id']:dict(x) for x in old_rows}
    for row in addition:
        if row['id'] in reconstructed:raise ValueError('N01 report has occupied carrier')
        reconstructed[row['id']]=dict(row)
    if sorted(reconstructed.values(),key=lambda x:x['id'])!=rows:
        raise ValueError('N01 declared carriers differ from source plus typed additions')
    ex=dict(old_ex)
    for x in exclusions_changes:
        root=x['weapon']
        if x['before']!=ex.get(root,0):raise ValueError('N01 exclusion preimage differs')
        if x['after']:ex[root]=x['after']
        else:ex.pop(root,None)
    if sorted(ex.items())!=exclusions:raise ValueError('N01 exclusion table does not reconstruct')
    pe_old=a.pefile.PE(data=source);pe=a.pefile.PE(data=raw)
    if (pe.FILE_HEADER.Machine!=0x8664 or pe.OPTIONAL_HEADER.Magic!=0x20b
            or len(pe.sections)!=len(pe_old.sections)+1 or pe.FILE_HEADER.NumberOfSections!=pe_old.FILE_HEADER.NumberOfSections+1):
        raise ValueError('N01 PE section count, arch or ABI differs')
    last=pe.sections[-1]
    if (last.Name.rstrip(b'\0')!=b'.nrctab'
            or last.Characteristics!=0x40000040
            or any(x.Characteristics!=y.Characteristics or x.VirtualAddress!=y.VirtualAddress or x.SizeOfRawData!=y.SizeOfRawData for x,y in zip(pe.sections[:-1],pe_old.sections))):
        raise ValueError('N01 PE retained sections changed or appended section executable')
    if pe.OPTIONAL_HEADER.AddressOfEntryPoint!=pe_old.OPTIONAL_HEADER.AddressOfEntryPoint:
        raise ValueError('N01 entrypoint changed')
    if [(x.VirtualAddress,x.Size) for x in pe.OPTIONAL_HEADER.DATA_DIRECTORY]!=[(x.VirtualAddress,x.Size) for x in pe_old.OPTIONAL_HEADER.DATA_DIRECTORY]:
        raise ValueError('N01 loader directory changed')
    cb=a.carrier_bytes(rows);eb=a.exclusion_bytes(exclusions)
    crva=last.VirtualAddress
    erva=crva+a.align(len(cb),16)+16
    schema={'carrier':{'rva':crva,'bytes':len(cb),'count':len(rows)},
            'exclusion':{'rva':erva,'bytes':len(eb),'count':len(exclusions)}}
    if e.get('newTables')!=schema or last.Misc_VirtualSize!=erva-crva+len(eb):
        raise ValueError('N01 typed table RVA and extent differ')
    if (pe.get_data(crva,len(cb))!=cb or pe.get_data(erva,len(eb))!=eb
            or any(pe.get_data(crva+len(cb),erva-crva-len(cb)))):
        raise ValueError('N01 serialized rows or alignment padding differ')
    if (last.PointerToRawData<len(source)
            or len(raw)!=last.PointerToRawData+last.SizeOfRawData
            or any(raw[len(source):last.PointerToRawData])
            or any(raw[last.PointerToRawData+last.Misc_VirtualSize:])):
        raise ValueError('N01 appended-section raw extent/padding differs')
    md=a.capstone.Cs(a.capstone.CS_ARCH_X86,a.capstone.CS_MODE_64)
    md.detail=True
    fields={
        'PE/new-readonly-data-section':(pe_old.sections[-1].get_file_offset()+40,40),
        'PE/NumberOfSections':(pe_old.FILE_HEADER.get_field_absolute_offset('NumberOfSections'),2),
        'PE/SizeOfImage':(pe_old.OPTIONAL_HEADER.get_field_absolute_offset('SizeOfImage'),4),
        'PE/SizeOfInitializedData':(pe_old.OPTIONAL_HEADER.get_field_absolute_offset('SizeOfInitializedData'),4),
        'PE/CheckSum':(pe_old.OPTIONAL_HEADER.get_field_absolute_offset('CheckSum'),4)
    }
    curr_refs=[];curr_bounds=[]
    for label,rva,old_hex,key,edge in refs:
        old_off=pe_old.get_offset_from_rva(rva)
        ins=next(md.disasm(source[old_off:old_off+15],rva))
        fields[label]=(old_off+ins.disp_offset,4)
        new_off=pe.get_offset_from_rva(rva)
        now=next(md.disasm(raw[new_off:new_off+15],rva))
        if ins.size!=now.size or ins.disp_size!=4 or now.mnemonic!='lea':
            raise ValueError('N01 table consumer opcode changed')
        mod=bytearray(now.bytes)
        mod[now.disp_offset:now.disp_offset+4]=ins.bytes[ins.disp_offset:ins.disp_offset+4]
        if mod!=ins.bytes:
            raise ValueError('N01 retained consumer changed outside table address')
        expect=schema[key]['rva']+(schema[key]['bytes'] if edge=='end' else 0)
        if rva+now.size+now.disp!=expect:raise ValueError('N01 effective table consumer points outside new table')
        curr_refs.append((label,rva,now.bytes.hex(),key,edge))
    for label,rva,old_hex,key in bounds:
        old_off=pe_old.get_offset_from_rva(rva)
        ins=next(md.disasm(source[old_off:old_off+15],rva))
        fields[label]=(old_off+ins.imm_offset,4)
        new_off=pe.get_offset_from_rva(rva)
        now=next(md.disasm(raw[new_off:new_off+15],rva))
        if now.size!=ins.size or now.imm_size!=4:
            raise ValueError('N01 table bound instruction changed')
        mod=bytearray(now.bytes)
        mod[now.imm_offset:now.imm_offset+4]=ins.bytes[ins.imm_offset:ins.imm_offset+4]
        if mod!=ins.bytes or now.operands[-1].imm!=schema[key]['count']:
            raise ValueError('N01 effective table count differs or instruction changed')
        curr_bounds.append((label,rva,now.bytes.hex(),key))
    edits=e['exactByteEdits']
    if len(edits)!=len(fields) or {x['owner'] for x in edits}!=set(fields):
        raise ValueError('N01 write receipt must own exactly the allowed operands and PE metadata')
    reverse=bytearray(raw[:len(source)])
    visited=set()
    for patch in edits:
        name=patch['owner'];off,size=fields[name]
        before=bytes.fromhex(patch['before']);after=bytes.fromhex(patch['after'])
        if (patch['offset']!=off or patch['bytes']!=size
                or len(before)!=size or len(after)!=size
                or any(j in visited for j in range(off,off+size))
                or source[off:off+size]!=before or reverse[off:off+size]!=after):
            raise ValueError('N01 receipt modifies a forbidden field or preimage differs: '+name)
        visited.update(range(off,off+size))
        reverse[off:off+size]=before
    if reverse!=source:raise ValueError('N01 report fails byte-for-byte inversion to its original union source')
    # Original executable code, startup digest/logging, table clients and all
    # loader metadata are now independently accounted for.
    a.verify_boundary_objects(pe,raw)
    scan=a.scan_references(pe,raw,schema)
    if scan['absoluteReferences']: raise ValueError('N01 introduced an absolute table reference')
    for key in schema:
        actual={(x['rva'],x['relativeOffset']) for x in scan['ripReferences'][key]}
        expected={(rva,0 if edge=='begin' else schema[key]['bytes']) for _,rva,_,kind,edge in curr_refs if kind==key}
        if actual!=expected:raise ValueError('N01 live compiled reference set differs')
    stale=a.scan_references(pe,raw,old_tables)
    if stale['absoluteReferences'] or any(stale['ripReferences'].values()):
        raise ValueError('N01 retained an executable reference to dormant old tables')
    return rows,exclusions,schema,curr_refs,curr_bounds
