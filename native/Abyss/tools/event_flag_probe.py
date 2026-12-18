"""Conservative EMEVD/typed PARAM EventFlag occupancy for explicit effective roots."""
import base64,json,struct,subprocess
from pathlib import Path

TYPES={0:('B',1),1:('H',2),2:('I',4),3:('b',1),4:('h',2),5:('i',4),6:('f',4)}

def decode_args(instruction, raw):
    result=[];offset=0
    for arg in instruction['args']:
        fmt,size=TYPES[arg['type']];offset=(offset+size-1)//size*size
        if offset+size>len(raw):raise ValueError('EMEDF argument payload too short')
        result.append((arg['name'],struct.unpack_from('<'+fmt,raw,offset)[0],offset,size))
        offset+=size
    return result

def flag_intervals(args):
    """Names and adjacent bit-count fields come from the exact NR EMEDF."""
    flags=[(i,n,int(v)) for i,(n,v,_,_) in enumerate(args) if v is not None and ('Event Flag ID' in n or n=='ObjAct Event Flag')]
    if len(flags)==2 and any(token in flags[0][1] for token in ('Starting',' Start',' Min')) and any(token in flags[1][1] for token in ('Ending',' End',' Max')):
        if flags[0][2]>flags[1][2]:raise ValueError('Descending typed EventFlag range')
        return [(flags[0][2],flags[1][2],'FLAG_RANGE')]
    intervals=[]
    for i,name,value in flags:
        if 'Base Event Flag ID' in name:
            if i+1>=len(args) or 'Bits' not in args[i+1][0]:raise ValueError('EventValue bit count metadata missing')
            if args[i+1][1] is None:
                intervals.append((value,value+31,'PARAMETERIZED_EVENT_VALUE_MAX_WIDTH'));continue
            count=int(args[i+1][1])
            if count==0:continue # Unused operand / parameterized template.
            if not 1<=count<=32:raise ValueError('EventValue bit count outside supported storage width')
            intervals.append((value,value+count-1,'EVENT_VALUE_BITS'))
        else:intervals.append((value,value,'FLAG_ARGUMENT'))
    return intervals

def analyze(document, emedf, start, end):
    defs={(c['index'],i['index']):i for c in emedf['main_classes'] for i in c['instrs']}
    occupied=[];unknown=[];calls=[];index={};counts={'instructions':0,'typedFlagInstructions':0,'initializerArgumentWords':0,'instantiatedEvents':0}
    def record(a,b,kind,location):
        if a<=end and b>=start:
            occupied.extend({'id':i,'kind':kind,**location} for i in range(max(a,start),min(b,end)+1))
    for file in document['files']:
        for event in file['events']:index.setdefault(event['id'],[]).append((file['path'],event))
    def event_scan(path,event,parameters=None):
        if parameters is not None:counts['instantiatedEvents']+=1
        record(event['id'],event['id'],'EVENT_COMPLETION_FLAG',{'file':path,'event':event['id']})
        for no,ins in enumerate(event['instructions']):
            raw=bytearray(base64.b64decode(ins['argData']))
            if parameters is not None:
                for parameter in event['parameters']:
                    if parameter['instruction']!=no:continue
                    a=parameter['source'];b=a+parameter['count'];t=parameter['target']
                    if b>len(parameters) or t+parameter['count']>len(raw):
                        unknown.append({'file':path,'event':event['id'],'instruction':no,'reason':'INITIALIZER_PARAMETER_LENGTH'});continue
                    raw[t:t+parameter['count']]=parameters[a:b]
            key=(ins['bank'],ins['id']);spec=defs.get(key);counts['instructions']+=1
            if spec is None:
                # Retain unknown instructions and conservatively inspect every
                # 32-bit payload alignment; these are potential uses, not IDs
                # inferred as definitions from arbitrary bytes.
                unknown.append({'file':path,'event':event['id'],'instruction':no,'opcode':key,'reason':'NO_EMEDF_SPEC_CONSERVATIVE_LITERAL_SCAN'})
                for offset in range(max(0,len(raw)-3)):
                    v=struct.unpack_from('<I',raw,offset)[0];record(v,v+31,'UNKNOWN_OPCODE_POTENTIAL_FLAG',{'file':path,'event':event['id'],'instruction':no,'offset':offset})
                continue
            location={'file':path,'event':event['id'],'instruction':no,'opcode':list(key)}
            args=decode_args(spec,raw)
            if parameters is None:
                # Only substituted bytes are unknown. A dynamic condition/state
                # argument must not hide an unrelated constant flag argument.
                substitutions=[p for p in event['parameters'] if p['instruction']==no]
                args=[(name,None if any(p['target']<offset+size and offset<p['target']+p['count'] for p in substitutions) else value,offset,size)
                      for name,value,offset,size in args]
            intervals=flag_intervals(args)
            if intervals:counts['typedFlagInstructions']+=1
            for a,b,kind in intervals:record(a,b,kind,location)
            if key in ((2000,0),(2000,6)):
                callee=struct.unpack_from('<I',raw,4)[0];payload=bytes(raw[8:])
                for offset in range(0,len(payload)-3,4):
                    v=struct.unpack_from('<I',payload,offset)[0];counts['initializerArgumentWords']+=1
                    record(v,v+31,'INITIALIZER_POTENTIAL_FLAG_OR_EVENT_VALUE',dict(location,argumentOffset=offset))
                calls.append((path,callee,payload,key[1]==6))
    for file in document['files']:
        for event in file['events']:event_scan(file['path'],event)
    visited=set();pos=0
    while pos<len(calls):
        path,callee,payload,common=calls[pos];pos+=1
        matches=index.get(callee,[])
        local=[m for m in matches if m[0]==path]
        selected=matches if common else local or matches
        for target,event in selected:
            key=(target,callee,payload)
            if key in visited:continue
            visited.add(key)
            if len(visited)>200000:raise ValueError('Initializer expansion limit exceeded')
            event_scan(target,event,payload)
    for field in document['paramFlagFields']:record(field['id'],field['id'],'PARAM_FLAG_FIELD',field)
    return {'status':'CHECKED','occupied':occupied,'scope':'EFFECTIVE_EMEVD_AND_PARAM_FLAGS','counts':counts,
            'paramTablesChecked':document['paramTablesChecked'],'unresolvedInstructionDiagnostics':unknown,
            'limitations':['Not a proof of all possible engine-generated/runtime flags.','Unknown opcodes and initializer argument literals conservatively occupy their value plus the maximum 32-bit EventValue storage width.']}

